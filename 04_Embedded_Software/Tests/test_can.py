import pytest

from tools.bench import tcu as T
from tools.bench import vehicle as V
from tools.bench.bench import TCU_STATUS


@pytest.mark.dvp("CAN-01")
def test_signal_decoding(bench, measure):
    """Every vehicle signal reaches the cloud with the value that was sent on CAN."""
    c = bench.car
    c.speed, c.rpm, c.coolant, c.throttle, c.fuel, c.doors, c.locked, c.brake = 123.45, 3250, -12, 42, 37, 0b10001, True, True
    bench.online()
    bench.run(11)
    m = bench.messages("telemetry")[-1]
    measure("speed error", abs(m["spd"] - 123.45), "km/h", hi=0.01)
    measure("engine speed error", abs(m["rpm"] - 3250), "rpm", hi=1)
    assert (m["clt"], m["thr"], m["fuel"], m["door"], m["lock"], m["brk"], m["ign"]) == (-12, 42, 37, 17, True, True, 2)
    measure("odometer error", abs(m["odo"] - c.odo), "km", hi=0.3)


@pytest.mark.dvp("CAN-02")
@pytest.mark.parametrize("msg,code,limit", [(V.ENGINE_1, "U0100-87", 1.5), (V.SPEED_1, "U0121-87", 1.5),
                                            (V.BODY_1, "U0140-87", 2.0), (V.ODO_1, "U0155-87", 2.0)])
def test_message_timeout(bench, measure, msg, code, limit):
    """A missing message sets its own DTC in time, its signals disappear, and the DTC heals."""
    bench.online()
    bench.run(3)
    t0 = bench.t
    bench.car.mute.add(msg)
    measure(f"{code} reported in cloud after", bench.until(lambda: bench.dtcs().get(code, 0) & 1, 5), "s", hi=limit)
    bench.run(11)
    assert [c for c, s in bench.dtcs().items() if s & 1] == [code]
    last = bench.messages("telemetry", t0 + 6000)[-1]
    gone = {V.ENGINE_1: "rpm", V.SPEED_1: "spd", V.BODY_1: "ign", V.ODO_1: "odo"}[msg]
    assert gone not in last
    bench.car.mute.clear()
    assert bench.until(lambda: bench.dtcs()[code] & 1 == 0, 5) is not None
    assert bench.dtcs()[code] & 0x08, "a healed fault stays stored as confirmed"


@pytest.mark.dvp("CAN-03")
@pytest.mark.parametrize("kind", ["corrupt", "freeze"])
def test_e2e_protection(bench, measure, kind):
    """Frames with a wrong CRC or a stuck counter are not used and set U0401."""
    bench.car.speed = 10
    bench.online()
    bench.run(3)
    getattr(bench.car, kind).add(V.ENGINE_1)
    bench.car.rpm = 6000
    measure("U0401 reported after", bench.until(lambda: bench.dtcs().get("U0401-81", 0) & 1, 5), "s", hi=1.5)
    t0 = bench.t
    bench.run(11)
    assert all("rpm" not in m for m in bench.messages("telemetry", t0 + 5000))


@pytest.mark.dvp("CAN-04")
def test_bus_off_recovery(bench, measure):
    """Bus-off is detected, recovery is attempted with back-off, and communication returns."""
    bench.online()
    bench.run(2)
    bench.tcu.bus(T.BUS_OFF, stuck=True)
    measure("U0073 reported after", bench.until(lambda: bench.dtcs().get("U0073-88", 0) & 1, 5), "s", hi=1.0)
    bench.run(20)
    n = bench.tcu.get(T.CAN_RESTARTS)
    measure("restart attempts in 20 s bus-off", n, "", lo=15, hi=30)
    bench.tcu.bus(T.BUS_OFF, stuck=False)       # short circuit removed
    mark = bench.t
    measure("first frame sent after", bench.until(lambda: any(t > mark and i == TCU_STATUS for t, i, _ in bench.tx), 5), "s", hi=2.0)
    assert bench.until(lambda: not bench.dtcs().get("U0073-88", 1) & 1, 6) is not None
    others = {c for c, s in bench.dtcs().items() if s & 8} - {"U0073-88"}
    assert not others, f"bus-off must not cause follow-up faults, got {others}"


@pytest.mark.dvp("CAN-05")
def test_status_frame(bench, measure):
    """TCU_STATUS: 500 ms cycle, correct CRC and running counter."""
    bench.run(30)
    f = [(t, d) for t, i, d in bench.tx if i == TCU_STATUS]
    gaps = [b[0] - a[0] for a, b in zip(f, f[1:])]
    measure("shortest period", min(gaps), "ms", lo=450)
    measure("longest period", max(gaps), "ms", hi=550)
    for (_, a), (_, b) in zip(f, f[1:]):
        assert b[7] == V.crc8(bytes([TCU_STATUS & 0xFF]) + b[:7])
        assert b[6] == (a[6] + 1) & 15
    assert f[-1][1][0] == 6 and f[-1][1][1] == 1        # online, fix


@pytest.mark.dvp("CAN-06")
def test_bus_overload(bench, measure):
    """100 % load with foreign identifiers does not disturb reception."""
    bench.online()
    for _ in range(10_000):
        for k in range(4):                              # about 4 frames/ms at 500 kbit/s
            bench.tcu.can_in(0x100 + k, bytes(8))
        bench.tick()
    measure("active DTCs under overload", sum(s & 1 for s in bench.dtcs().values()), "", hi=0)
