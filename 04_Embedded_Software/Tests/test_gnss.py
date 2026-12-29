import math

import pytest


def metres(m, car):
    return math.hypot((m["lat"] - car.lat) * 111_320, (m["lon"] - car.lon) * 111_320 * math.cos(math.radians(car.lat)))


@pytest.mark.dvp("GNS-01")
def test_position(bench, measure):
    """The reported position equals the receiver position (software error only)."""
    bench.online()
    bench.run(11)
    measure("conversion error", metres(bench.messages("telemetry")[-1], bench.car), "m", hi=0.05)


@pytest.mark.dvp("GNS-01")
@pytest.mark.parametrize("lat,lon", [(-33.8688, 151.2093), (40.7128, -74.006), (-0.0001, -0.0001), (0.5, 179.9999)])
def test_hemispheres(bench, lat, lon):
    """Signs are correct in all hemispheres and near the equator, meridian and date line."""
    bench.car.lat, bench.car.lon = lat, lon
    bench.online()
    bench.run(6)
    m = bench.messages("telemetry")[-1]
    assert abs(m["lat"] - lat) < 2e-6 and abs(m["lon"] - lon) < 2e-6


@pytest.mark.dvp("GNS-02")
def test_no_fix_means_no_position(bench, measure):
    """In a tunnel the position is left out, never frozen; after 2 min without fix B1A02 is set."""
    bench.online()
    bench.run(10)
    bench.car.gnss_fix = False
    t0 = bench.t
    bench.run(60)
    late = bench.messages("telemetry", t0 + 9000)
    assert late and all("lat" not in m for m in late)
    assert "B1A02-13" not in bench.dtcs()
    measure("B1A02 reported after loss of fix", 60 + bench.until(lambda: bench.dtcs().get("B1A02-13", 0) & 1, 90), "s", lo=115, hi=130)
    bench.car.gnss_fix = True
    measure("position back after", bench.until(lambda: "lat" in bench.messages("telemetry")[-1], 20), "s", hi=8)


@pytest.mark.dvp("GNS-03")
def test_receiver_silent(bench, measure):
    """A dead receiver or a broken UART line sets B1A01."""
    bench.online()
    bench.run(2)
    bench.car.gnss_on = False
    measure("B1A01 reported after", bench.until(lambda: bench.dtcs().get("B1A01-87", 0) & 1, 10), "s", hi=6.5)


@pytest.mark.dvp("GNS-02")
def test_poor_hdop_rejected(bench):
    """A fix with HDOP above 10 is not used."""
    bench.car.gnss_hdop = 25.0
    bench.online()
    bench.run(8)
    assert all("lat" not in m for m in bench.messages("telemetry"))
