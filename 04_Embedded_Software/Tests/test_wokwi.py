"""The Wokwi project, executed on the host: generated firmware + original chip sources."""
import json
import pathlib
import re
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
W, H = ROOT / "simulation/wokwi", ROOT / "tools/wokwi_host"
GENERATED = ("tcu_core.c", "tcu_core.h", "sketch.ino")
SLIDERS = [("set 0 fault 1", "U0100-87"), ("set 0 fault 2", "U0121-87"), ("set 0 fault 3", "U0401-81"),
           ("set 0 fault 4", "U0073-88"), ("set 1 signal 0", "B1A01-87"), ("vbat 8000", "P0562-16"),
           ("vbat 17000", "P0563-17"), ("set 2 network 0", "U1A13-87")]


@pytest.fixture(scope="module")
def program(tmp_path_factory):
    d = tmp_path_factory.mktemp("wokwi")
    cc = ["gcc", "-std=gnu11", "-g", "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
          "-D__timer_t_defined", "-I", str(W), "-I", str(W / "chips"), "-w"]
    objs = []
    for src, name in (("mcp2515-car", "mcp"), ("gnss", "gnss"), ("sim7600", "lte")):
        objs.append(str(d / f"{name}.o"))
        subprocess.run(cc + [f"-Dchip_init={name}_chip_init", "-c", str(W / f"chips/{src}.chip.c"), "-o", objs[-1]], check=True)
    subprocess.run(cc + [str(W / "tcu_core.c"), str(H / "harness.c"), *objs, "-o", str(d / "sim")], check=True)
    return d / "sim"


def run(program, script):
    r = subprocess.run([program], input=script, capture_output=True, text=True, timeout=60, env={"ASAN_OPTIONS": "detect_leaks=0"})
    assert r.returncode == 0, r.stderr[-1500:]
    return r.stdout


def cloud(out, leaf):
    return [json.loads(m) for m in re.findall(rf"^\[cloud\] tcu/\w+/{leaf} (.*)$", out, re.M)]


@pytest.mark.dvp("SIM-01")
def test_generated_core_is_current():
    """simulation/wokwi/tcu_core.* matches the firmware sources."""
    before = [(W / n).read_text() for n in GENERATED]
    subprocess.run([sys.executable, str(ROOT / "tools/make_wokwi.py")], check=True, capture_output=True)
    assert before == [(W / n).read_text() for n in GENERATED]


@pytest.mark.dvp("SIM-01")
def test_normal_drive(program):
    """MCP2515, GNSS and SIM7600 chips work with the driver code; telemetry is complete."""
    out = run(program, "run 30\nstatus\nuds 22F190\ndtc\n")
    t = cloud(out, "telemetry")[-1]
    assert (t["spd"], t["rpm"], t["clt"], t["fuel"], t["ign"], t["dtc"], t["csq"]) == (50, 2000, 85, 75, 2, 0, 21)
    assert abs(t["lat"] - 48.13715) < 0.01 and t["lon"] > 11.57612
    assert "ONLINE" in out and "62F190" + b"TCUDEM00000000001".hex().upper() in out and "no trouble codes" in out
    assert "overruns=0" in out


@pytest.mark.dvp("SIM-01")
@pytest.mark.parametrize("script,code", SLIDERS)
def test_every_slider(program, script, code):
    """Each fault slider leads to the expected trouble code, and the TCU recovers."""
    out = run(program, f"run 15\n{script}\nrun 15\ndtc\nset 0 fault 0\nset 1 signal 2\nset 2 network 1\nvbat 12600\nrun 47\nstatus\n")
    assert f"{code}  " in out
    last = out.splitlines()[-2]
    assert "RUN | link ONLINE" in last and last.endswith("DTC 0 | queue 0"), last


@pytest.mark.dvp("SIM-01")
def test_cloud_commands_and_sleep(program):
    """The command slider triggers remote diagnostics; ignition 0 leads to sleep, 2 wakes up."""
    out = run(program, "run 15\nset 2 command 1\nrun 3\nset 2 command 4\nrun 3\nset 0 rpm 0\nset 0 ignition 0\n"
                       "run 135\nset 0 ignition 2\nrun 20\nstatus\n")
    r = cloud(out, "resp")
    assert r[0]["uds"].startswith("62F190") and r[1]["up"] > 0
    assert "[BSP] sleep" in out and "[BSP] wake" in out and "ONLINE" in out.splitlines()[-2]


@pytest.mark.dvp("SIM-01")
def test_diagram_is_consistent():
    """Every wire ends at an existing part and, for custom chips, at an existing pin."""
    d = json.loads((W / "diagram.json").read_text())
    parts = {p["id"]: p for p in d["parts"]}
    pins = {f"chip-{f.name[:-10]}": json.loads(f.read_text())["pins"] for f in (W / "chips").glob("*.chip.json")}
    assert len(pins) == 3
    for a, b, *_ in d["connections"]:
        for end in (a, b):
            part, pin = end.split(":")
            if part.startswith("$"):
                continue
            assert part in parts, end
            if parts[part]["type"] in pins:
                assert pin in pins[parts[part]["type"]], end
    for t in pins:
        assert (W / "chips" / f"{t[5:]}.chip.wasm").stat().st_size > 1000
