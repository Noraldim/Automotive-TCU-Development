import json

import pytest

from tools.bench import tcu as T
from tools.bench.bench import VIN


@pytest.mark.dvp("LTE-01")
def test_time_to_online(bench, measure):
    """Power-on to MQTT session (modem boot 9 s, network and broker available)."""
    measure("time to online", bench.online(), "s", hi=30)
    bench.run(1)
    assert bench.messages("status")[0]["state"] == "online"


@pytest.mark.dvp("LTE-02")
def test_last_will(bench):
    """The broker holds a last will, so the cloud notices a sudden power loss."""
    bench.online()
    topic, text = bench.cloud.will
    assert topic == f"tcu/{VIN}/status" and json.loads(text) == {"state": "offline"}


@pytest.mark.dvp("LTE-03")
def test_network_loss_and_buffering(bench, measure):
    """Ten minutes without network: no sample is lost, all are uploaded afterwards."""
    bench.online()
    bench.run(20)
    bench.cloud.up = False
    bench.run(590)
    measure("stored samples", bench.tcu.get(T.BACKLOG), "", lo=115)
    bench.cloud.up = True
    measure("online again after", bench.until(lambda: bench.tcu.get(T.LED_LINK), 200), "s", hi=90)
    measure("backlog uploaded after", bench.until(lambda: bench.tcu.get(T.BACKLOG) == 0, 200), "s", hi=60)
    seq = [m["seq"] for m in bench.messages("telemetry")]
    measure("missing samples", (max(seq) - min(seq) + 1) - len(set(seq)), "", hi=0)
    assert seq == sorted(seq)
    assert any(m.get("buf") for m in bench.messages("telemetry"))
    assert bench.dtcs()["U1A13-87"] & 8


@pytest.mark.dvp("LTE-04")
def test_buffer_overflow_keeps_newest(bench, measure):
    """After 15 minutes offline the newest 120 samples are kept and losses are counted."""
    bench.online()
    bench.run(10)
    bench.cloud.up = False
    bench.run(900)
    assert bench.tcu.get(T.BACKLOG) == 120
    t0 = bench.t
    bench.cloud.up = True
    assert bench.until(lambda: bench.messages("status", t0), 120) is not None
    measure("lost samples reported", bench.messages("status", t0)[0]["drop"], "", lo=50, hi=80)


@pytest.mark.dvp("LTE-05")
def test_dead_modem(bench, measure):
    """A hung modem is power-cycled until it answers again. The CAN side is not affected."""
    bench.online()
    bench.modem.dead = True
    n = bench.modem.power_cycles
    measure("rail switched off after", bench.until(lambda: bench.tcu.get(T.RAIL) == 0, 40), "s", hi=30)
    bench.run(80)
    measure("power cycles while dead", bench.modem.power_cycles - n, "", lo=2)
    dtc = bench.uds("190209")
    assert bytes.fromhex("9A1087") in dtc
    bench.modem.dead = False
    measure("recovered after", bench.until(lambda: bench.tcu.get(T.LED_LINK), 90), "s", hi=60)


@pytest.mark.dvp("LTE-06")
def test_sim_missing(bench, measure):
    """No SIM: B1A11 readable on CAN; the TCU recovers when the SIM is back."""
    bench.modem.sim_ok = False
    assert bench.until(lambda: (r := bench.uds("190209")) and bytes.fromhex("9A1131") in r, 40) is not None
    bench.modem.sim_ok = True
    measure("online after SIM insertion", bench.until(lambda: bench.tcu.get(T.LED_LINK), 120), "s", hi=90)


@pytest.mark.dvp("LTE-07")
def test_registration_denied(bench):
    """Registration denied for 90 s sets U1A12; roaming (stat 5) is accepted."""
    bench.modem.reg = 3
    bench.run(110)
    assert bytes.fromhex("DA1287") in bench.uds("190209")
    bench.modem.reg = 5
    assert bench.until(lambda: bench.tcu.get(T.LED_LINK), 120) is not None


@pytest.mark.dvp("LTE-08")
def test_backoff_grows(bench, measure):
    """With a refusing broker the retry distance grows, so the network is not flooded."""
    bench.cloud.accept = False
    bench.run(400)
    n = sum(c.startswith("AT+CMQTTCONNECT") for c in bench.modem.commands)
    measure("connection attempts in 400 s", n, "", lo=4, hi=20)


@pytest.mark.dvp("LTE-09")
def test_telemetry_interval(bench, measure):
    """Sampling period while driving is 5 s, measured with the GNSS time stamps."""
    bench.online()
    bench.run(120)
    ts = [m["ts"] for m in bench.messages("telemetry")]
    gaps = [b - a for a, b in zip(ts, ts[1:])]
    measure("shortest interval", min(gaps), "s", lo=4)
    measure("longest interval", max(gaps), "s", hi=6)


@pytest.mark.dvp("LTE-05")
def test_garbage_on_modem_uart(bench):
    """Random bytes on the UART do not stop the link manager."""
    import random
    rnd = random.Random(4)
    bench.online()
    for _ in range(300):
        bench.tcu.uart_in(T.UART_LTE, rnd.randbytes(40))
        bench.run(0.05)
    t0 = bench.t
    assert bench.until(lambda: len(bench.messages("telemetry", t0)) > 3, 200) is not None
