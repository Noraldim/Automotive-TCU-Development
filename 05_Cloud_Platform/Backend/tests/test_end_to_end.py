"""Firmware, modem emulator, MQTT broker and backend together, with real network connections."""
import json
import pathlib
import subprocess
import sys
import time
import urllib.request

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[3]
VIN = "TCUDEM00000000001"


@pytest.mark.dvp("CLD-06")
def test_live_chain():
    sys.path.insert(0, str(ROOT))
    from tools.live_demo import free_port
    port = free_port()
    p = subprocess.Popen([sys.executable, str(ROOT / "tools/live_demo.py"), "--port", str(port), "--speed", "8", "--no-faults"],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    base = f"http://127.0.0.1:{port}/api/vehicles/{VIN}"

    def call(path="", body=None):
        r = urllib.request.Request(base + path, data=None if body is None else json.dumps(body).encode(), headers={"Content-Type": "application/json"})
        return json.load(urllib.request.urlopen(r, timeout=5))

    def wait(cond, seconds=15):
        end = time.time() + seconds
        while time.time() < end:
            try:
                v = cond()
                if v:
                    return v
            except OSError:
                pass
            time.sleep(0.1)
        p.kill()
        raise AssertionError("timeout\n" + p.stdout.read())
    try:
        wait(lambda: call()["state"] == "online" and call()["latest"])
        cid = call("/uds", {"request": "22F195"})["id"]
        r = wait(lambda: (c := call("/commands/" + cid))["state"] == "answered" and c)
        assert r["text"] == "Software version: 1.2.0"
        call("/ota", {"version": 10300})
        wait(lambda: call()["ota_state"] == "ready")    # downloaded over HTTP, hash and signature verified
        assert len(call("/telemetry")) >= 3
    finally:
        p.kill()
