import random

import pytest

from tools.bench import tcu as T
from tools.bench import vehicle as V


def key(seed):
    k = seed ^ 0x54435544
    for _ in range(8):
        k = (((k << 5) | (k >> 27)) + 0x9E3779B9) & 0xFFFFFFFF
    return k


def unlock(b):
    assert b.uds("1003")[0] == 0x50
    s = int.from_bytes(b.uds("2701")[2:], "big")
    return b.uds(b"\x27\x02" + key(s).to_bytes(4, "big"))


@pytest.mark.dvp("DIA-01")
def test_read_identifiers(bench, measure):
    """Identification and live data by service 0x22, including a multi-frame response."""
    bench.online()
    bench.run(3)
    t0 = bench.t
    assert bench.uds("22F190") == b"\x62\xF1\x90TCUDEM00000000001"
    measure("response time multi-frame", bench.t - t0, "ms", hi=50)
    assert bench.uds("22F195") == b"\x62\xF1\x951.2.0"
    assert int.from_bytes(bench.uds("22D001")[3:], "big") == 12600
    r = bench.uds("22D002")
    assert r[3] == 1 and abs(int.from_bytes(r[4:8], "big", signed=True) - bench.car.lat * 1e7) < 20
    assert bench.uds("22F195D001")[3:8] == b"1.2.0"


@pytest.mark.dvp("DIA-01")
def test_negative_responses(bench):
    """Wrong service, length, range and session give the NRCs of ISO 14229."""
    bench.run(1)
    for req, nrc in {"85": 0x11, "1055": 0x12, "22F1": 0x13, "221234": 0x31, "14000000": 0x31,
                     "2701": 0x7F, "1101": 0x7F, "2EF19000": 0x7F, "1905": 0x12}.items():
        r = bench.uds(req)
        assert r == bytes([0x7F, int(req[:2], 16), nrc]), req
    assert bench.uds("85", functional=True, timeout_s=0.2) is None
    assert bench.uds("3E80", timeout_s=0.2) is None
    assert bench.uds("3E00") == b"\x7E\x00"


@pytest.mark.dvp("DIA-02")
def test_dtc_lifecycle_and_freeze_frame(bench):
    """Status bits, snapshot data, healing and clearing of a DTC."""
    bench.online()
    bench.car.speed, bench.car.rpm = 80, 2500
    bench.run(5)
    assert bench.uds("19010F")[4:] == b"\x00\x00"
    bench.tcu.supply(8500)
    bench.run(3)
    assert bench.uds("190201")[3:] == bytes.fromhex("0562162F")
    s = bench.uds("190405621601")
    assert s[:5] == bytes.fromhex("5904056216") and s[6:8] == b"\x01\x03"
    assert int.from_bytes(s[10:12], "big") == 8500 and int.from_bytes(s[14:16], "big") == 8000
    assert int.from_bytes(s[16:18], "big") == 2500
    assert abs(int.from_bytes(s[20:24], "big") - (bench.car.epoch0 + bench.t // 1000)) < 5
    bench.tcu.supply(12600)
    bench.run(4)
    assert bench.uds("190208")[6] == 0x2E
    assert bench.uds("14FFFFFF") == b"\x54"
    assert bench.uds("190208")[3:] == b""


@pytest.mark.dvp("DIA-03")
def test_dtc_survives_power_loss(bench):
    """Stored DTCs are still there after a power cut; a damaged slot falls back to the other one."""
    bench.online()
    bench.tcu.supply(8500)
    bench.run(15)
    bench.tcu.supply(12600)
    bench.reset(T.RST_POWER)
    bench.run(1)
    assert bytes.fromhex("056216") in bench.uds("190208")
    bench.run(15)                               # both slots are used by now
    nvm = [bench.tcu.l.sil_nvm(i) for i in (0, 1)]
    seq = [int.from_bytes(bytes(n[4:8]), "little") for n in nvm]
    nvm[seq.index(max(seq))][40] ^= 0xFF
    bench.reset(T.RST_POWER)
    bench.run(1)
    r = bench.uds("190208")
    assert bytes.fromhex("056216") in r and bytes.fromhex("9A2146") in r


@pytest.mark.dvp("DIA-04")
def test_security_access_and_vin(bench):
    """The VIN can only be written after a correct seed/key exchange; three errors lock out."""
    bench.run(1)
    new = b"TCUDEM00000000042"
    bench.uds("1003")
    assert bench.uds(b"\x2E\xF1\x90" + new) == b"\x7F\x2E\x33"
    for nrc in (0x35, 0x35, 0x36):
        bench.uds("2701")
        assert bench.uds("270200000000") == bytes([0x7F, 0x27, nrc])
    assert bench.uds("2701") == b"\x7F\x27\x37"
    for _ in range(5):                          # stay in the session during the 10 s lock-out
        bench.run(2.1)
        bench.uds("3E00")
    assert unlock(bench) == b"\x67\x02"
    assert bench.uds(b"\x2E\xF1\x90" + b"TCUDEMO0000000042") == b"\x7F\x2E\x31"       # letter O
    assert bench.uds(b"\x2E\xF1\x90" + new) == b"\x6E\xF1\x90"
    assert bench.uds("1101") == b"\x51\x01"
    bench.run(1)
    assert bench.resets == 1 and bench.uds("22F190")[3:] == new


@pytest.mark.dvp("DIA-05")
def test_remote_diagnostics(bench, measure):
    """DTCs are read and cleared from the cloud; write and reset services are refused."""
    bench.online()
    bench.tcu.supply(17000)
    bench.run(3)
    t0 = bench.t
    r = bench.command(dict(cmd="uds", id="r1", req="190209"))
    measure("remote request to response", (bench.t - t0) / 1000, "s", hi=2)
    assert "056317" in r["uds"]
    bench.tcu.supply(12600)
    bench.run(4)
    assert bench.command(dict(cmd="uds", id="r2", req="14FFFFFF"))["uds"] == "54"
    assert bench.until(lambda: bench.dtcs() == {}, 5) is not None
    for bad in ("1101", "1003", "2701", "2EF19000"):
        assert bench.command(dict(cmd="uds", id="x" + bad, req=bad))["uds"] == "7F" + bad[:2] + "22"


@pytest.mark.dvp("DIA-06")
def test_malformed_input(bench):
    """Random diagnostic frames and cloud commands do not crash or block the TCU."""
    rnd = random.Random(5)
    bench.online()
    for _ in range(3000):
        n = rnd.randint(0, 8)
        bench.tcu.can_in(rnd.choice((0x754, 0x7DF)), rnd.randbytes(n))
        bench.tick()
    for s in ("", "{", '{"cmd":"uds"}', '{"cmd":"uds","id":"a b"}', '{"cmd":"uds","id":"1","req":"0G"}',
              '{"cmd":"' + "A" * 700 + '"}', '{"cmd":"ota","id":"2"}', "\x00\xff" * 50):
        bench.cloud.send("t", s)
        bench.run(0.5)
    bench.run(6)
    assert bench.uds("22F190")[3:6] == b"TCU"
    assert bench.command(dict(cmd="ping", id="p"))["up"] > 0


@pytest.mark.dvp("PWR-01")
@pytest.mark.parametrize("mv,code,limit", [(8500, "P0562-16", 3.0), (17000, "P0563-17", 1.5)])
def test_supply_supervision(bench, measure, mv, code, limit):
    """Under- and overvoltage are reported; hysteresis prevents toggling."""
    bench.online()
    bench.run(2)
    bench.tcu.supply(mv)
    measure(f"{code} after", bench.until(lambda: bench.dtcs().get(code, 0) & 1, 6), "s", hi=limit)
    bench.tcu.supply(9200 if mv < 9000 else 15800)          # inside the hysteresis band
    bench.run(5)
    assert bench.dtcs()[code] & 1
    bench.tcu.supply(12600)
    bench.run(4)
    assert not bench.dtcs()[code] & 1


@pytest.mark.dvp("PWR-01")
def test_cranking_is_not_a_fault(bench):
    """A 6.5 V dip while the starter runs does not set P0562."""
    bench.online()
    bench.car.ignition = 3
    bench.run(0.3)
    bench.tcu.supply(6500)
    bench.run(5)
    bench.tcu.supply(13800)
    bench.car.ignition = 2
    bench.run(5)
    assert "P0562-16" not in bench.dtcs()


@pytest.mark.dvp("PWR-02")
def test_sleep_and_wake(bench, measure):
    """Ignition off: farewell message, modem off, silent on CAN. Ignition on: back online."""
    bench.online()
    bench.run(5)
    bench.car.ignition, bench.car.rpm = 0, 0
    t = measure("sleep entered after ignition off", bench.until(lambda: bench.tcu.get(T.ASLEEP), 200), "s", lo=119, hi=135)
    assert t and bench.tcu.get(T.RAIL) == 0
    assert bench.messages("status")[-1]["state"] == "sleep"
    bench.car.bus_silent = True
    mark = len(bench.tx)
    bench.run(60)
    assert len(bench.tx) == mark, "TCU must not keep the bus awake"
    assert not [c for c, s in bench.dtcs().items() if s & 1]
    bench.car.bus_silent = False                # traffic alone, for example a door
    bench.run(5)
    assert bench.tcu.get(T.ASLEEP)
    bench.car.ignition = 2
    measure("awake after", bench.until(lambda: not bench.tcu.get(T.ASLEEP), 5), "s", hi=0.5)
    measure("online after wake-up", bench.until(lambda: bench.tcu.get(T.LED_LINK), 60), "s", hi=30)
    assert not [c for c, s in bench.dtcs().items() if s & 1]


@pytest.mark.dvp("PWR-02")
def test_no_sleep_with_running_engine(bench):
    """A lost BODY_1 while the engine runs must not send the TCU to sleep."""
    bench.online()
    bench.run(3)
    bench.car.mute.add(0x1A0)
    bench.run(180)
    assert not bench.tcu.get(T.ASLEEP) and bench.tcu.get(T.LED_LINK)


@pytest.mark.dvp("SYS-01")
def test_watchdog_reset_reported(bench):
    """A watchdog reset leaves a trace (B1A23) and the TCU returns to service."""
    bench.online()
    bench.reset(T.RST_WATCHDOG)
    bench.online()
    assert bench.until(lambda: bench.dtcs().get("B1A23-47", 0) & 1, 3) is not None


@pytest.mark.dvp("SYS-01")
def test_overtemperature(bench):
    """Board temperature above 105 degC sets B1A22."""
    bench.online()
    bench.tcu.supply(12600, 1100)
    assert bench.until(lambda: bench.dtcs().get("B1A22-4B", 0) & 1, 5) is not None


@pytest.mark.dvp("SYS-02")
def test_millis_wraparound(bench, measure):
    """The 32-bit millisecond counter overflows after 49.7 days without any effect."""
    bench.online()
    bench.run(3)
    bench.tcu.l.sil_set_time(0xFFFFFFFF - 15_000)
    bench.run(2)
    before = bench.uds("190208")[3:]
    t0 = bench.t
    bench.run(40)
    assert bench.tcu.now < 60_000
    measure("telemetry messages across overflow", len(bench.messages("telemetry", t0)), "", lo=7)
    assert bench.uds("190208")[3:] == before
    assert bench.tcu.get(T.LED_LINK) == 1
