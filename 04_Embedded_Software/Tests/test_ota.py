import random

import pytest

from tools.bench import tcu as T
from tools.bench.bench import Bench, manifest

URL = "http://ota/fw.bin"
STATE = dict(EMPTY=0, STAGED=1, BACKED_UP=2, TRIAL=3, CONFIRMED=4, ROLLBACK=5, ROLLED_BACK=6)
APP = 0x1A000


def image(n=20_000, seed=7):
    return random.Random(seed).randbytes(n)


def app(b, n):
    return bytes(b.tcu.l.sil_app()[0:n])


def boot_state(b):
    """Newest valid metadata copy: state field."""
    x = b.tcu.l.sil_xflash()
    c = [bytes(x[a:a + 28]) for a in (0, 0x1000)]
    c = [m for m in c if m[:4] == (0x424D5431).to_bytes(4, "little")]
    return int.from_bytes(max(c, key=lambda m: int.from_bytes(m[4:8], "little"))[8:12], "little")


def install_old(b, seed=1):
    old = image(APP, seed)
    p = b.tcu.l.sil_app()
    for i, v in enumerate(old):
        p[i] = v
    return old


@pytest.mark.dvp("OTA-01")
def test_update_end_to_end(bench, measure):
    """Download while driving, install only when parked, confirm after the first connection."""
    img = image(60_000)
    bench.cloud.files[URL] = img
    install_old(bench)
    bench.car.speed = 50
    bench.online()
    assert bench.command(manifest(img))["ota"] == "accepted"
    measure("60 kB downloaded and verified in", bench.until(lambda: "ready" in [m["ota"] for m in bench.messages("status")], 200), "s", hi=120)
    bench.run(20)
    assert bench.resets == 0, "no reset while driving"
    bench.car.speed, bench.car.ignition = 0, 0
    bench.run(2)
    assert bench.resets == 1 and app(bench, len(img)) == img and boot_state(bench) == STATE["TRIAL"]
    bench.car.ignition = 2
    bench.online()
    bench.run(1)
    assert boot_state(bench) == STATE["CONFIRMED"]


@pytest.mark.dvp("OTA-02")
def test_manifest_checks(bench):
    """Wrong signature, old version, oversize and altered fields are refused before any download."""
    img = image()
    bench.cloud.files[URL] = img
    bench.online()
    cases = [(manifest(img, mid="a", key=b"wrong"), 2), (manifest(img, mid="b", ver=10200), 3),
             (manifest(bytes(APP + 1), mid="c"), 4), (manifest(img, mid="d", ver=10300, size=19_999), 2),
             (manifest(img, mid="e", sha="00"), 1)]
    for m, code in cases:
        r = bench.command(m)
        assert (r["ota"], r["code"]) == ("rejected", code)
    assert not any("HTTP" in c for c in bench.modem.commands)
    assert bench.until(lambda: bench.dtcs().get("B1A20-51", 0) & 1, 3) is not None


@pytest.mark.dvp("OTA-03")
def test_corrupted_download(bench):
    """An image damaged on the way is detected by its hash and never installed."""
    img = image()
    bench.cloud.files[URL] = img
    bench.modem.http_corrupt = True
    bench.online()
    bench.command(manifest(img))
    assert bench.until(lambda: any(m["ota_err"] == 6 for m in bench.messages("status")), 120) is not None
    bench.car.ignition = 0
    bench.run(5)
    assert bench.resets == 0


@pytest.mark.dvp("OTA-03")
def test_download_resumes(bench):
    """Read errors and a network loss in the middle of the download are survived."""
    img = image(40_000)
    bench.cloud.files[URL] = img
    bench.online()
    bench.command(manifest(img))
    bench.run(3)
    bench.modem.http_fail_reads = 2
    bench.run(15)
    bench.cloud.up = False
    bench.run(10)
    bench.cloud.up = True
    assert bench.until(lambda: "ready" in [m["ota"] for m in bench.messages("status")], 300) is not None


def staged(img):
    """A TCU with a verified image in the staging area, right before the reset."""
    b = Bench()
    b.auto_reset = False
    old = install_old(b)
    b.cloud.files[URL] = img
    b.online()
    b.command(manifest(img))
    b.car.ignition = 0
    assert b.until(lambda: b.tcu.get(T.RESET_REQ), 100) is not None
    return b, old


@pytest.mark.dvp("OTA-04")
def test_power_loss_at_any_point(measure):
    """Power is cut at points across the whole installation. The next start always completes it."""
    img = image(12_000)
    b, old = staged(img)
    x = b.tcu.l.sil_xflash()
    snap = bytes(x[0:0x80000])
    import ctypes as C
    b.tcu.l.sil_set_power_budget(1_000_000)
    b.tcu.l.boot_run()
    total = 1_000_000 - b.tcu.get(12)
    points = sorted(set(range(1, total + 1, 5)) | set(range(max(1, total - 60), total + 1)))
    for cut in points:
        C.memmove(x, snap, len(snap))
        C.memmove(b.tcu.l.sil_app(), old, APP)
        b.tcu.l.sil_set_power_budget(cut)
        b.tcu.l.boot_run()                      # dies somewhere in here
        b.tcu.l.sil_set_power_budget(-1)
        assert b.tcu.l.boot_run() & 1, f"not bootable after a cut at operation {cut}"
        a = app(b, APP)
        assert a[:len(img)] == img or a == old, f"mixed image after a cut at operation {cut}"
    measure("flash operations of one installation", total)
    measure("cut points tested", len(points), "", lo=100)
    measure("unbootable results", 0, "", hi=0)


@pytest.mark.dvp("OTA-05")
def test_rollback(measure):
    """An image that never gets online is replaced by the previous one after three trials."""
    img = image(12_000)
    b, old = staged(img)
    b.cloud.up = False
    n = 0
    while boot_state(b) != STATE["ROLLED_BACK"]:
        n += 1
        assert n < 10
        b.reset()
        if boot_state(b) == STATE["TRIAL"]:
            assert app(b, len(img)) == img
    measure("starts until rollback", n, "", hi=4)
    assert app(b, APP) == old
    b.cloud.up = True
    b.car.ignition = 2
    b.online()
    assert b.until(lambda: any(m["ota_err"] == 9 for m in b.messages("status")), 5) is not None


@pytest.mark.dvp("OTA-05")
def test_trial_timeout_resets(bench):
    """A trial image without cloud contact for 10 minutes requests a reset by itself."""
    img = image(12_000)
    b, _ = staged(img)
    b.cloud.up = False
    b.car.ignition = 2
    b.reset()
    assert b.until(lambda: b.tcu.get(T.RESET_REQ), 610) is not None
