"""Library level tests against published reference vectors."""
import ctypes as C
import hashlib
import hmac
import random
import time

import pytest

from tools.bench.tcu import Tcu
from tools.bench.vehicle import crc8, nmea


@pytest.fixture(scope="module")
def lib():
    return Tcu().l


@pytest.mark.dvp("SW-01")
def test_crc_vectors(lib):
    """CRC-8 SAE J1850 and CRC-32 check values for '123456789'."""
    lib.crc8_j1850.restype = C.c_uint8
    lib.crc32_ieee.restype = C.c_uint32
    assert lib.crc8_j1850(b"123456789", 9) == 0x4B == crc8(b"123456789")
    assert lib.crc32_ieee(b"123456789", 9) == 0xCBF43926


@pytest.mark.dvp("SW-01")
def test_sha256_and_hmac_match_hashlib(lib):
    """SHA-256 and HMAC equal hashlib for all lengths around the block borders."""
    out = C.create_string_buffer(32)
    rnd = random.Random(1)
    for n in list(range(0, 130)) + [1000, 4096]:
        msg, key = rnd.randbytes(n), rnd.randbytes(1 + n % 80)
        ctx = C.create_string_buffer(256)
        lib.sha256_init(ctx)
        cut = rnd.randint(0, n)
        lib.sha256_update(ctx, msg[:cut], cut)
        lib.sha256_update(ctx, msg[cut:], n - cut)
        lib.sha256_final(ctx, out)
        assert out.raw == hashlib.sha256(msg).digest()
        lib.hmac_sha256(key, len(key), msg, n, out)
        assert out.raw == hmac.new(key, msg, hashlib.sha256).digest()


class Data(C.Structure):
    _fields_ = [("rmc_valid", C.c_bool), ("epoch", C.c_uint32), ("lat", C.c_int32), ("lon", C.c_int32),
                ("speed", C.c_uint16), ("course", C.c_uint16), ("quality", C.c_uint8), ("sats", C.c_uint8),
                ("hdop", C.c_uint16), ("alt", C.c_int32)]


class Nmea(C.Structure):
    _fields_ = [("line", C.c_char * 96), ("len", C.c_uint8), ("active", C.c_bool), ("d", Data)]


def feed(lib, n, data):
    ev = [lib.nmea_feed(C.byref(n), C.c_char(bytes([b]))) for b in data]
    return [e for e in ev if e]


@pytest.mark.dvp("SW-02")
def test_nmea_reference_sentences(lib):
    """Known sentences give the right position, time, speed, in all four hemispheres."""
    n = Nmea()
    lib.nmea_init(C.byref(n))
    assert feed(lib, n, b"$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230326,003.1,W*63\r\n") == [2]
    assert abs(n.d.lat - 481173000) <= 1 and abs(n.d.lon - 115166667) <= 1
    assert n.d.epoch == 1774269319          # 2026-03-23 12:35:19 UTC
    assert n.d.speed == 4148 and n.d.course == 844
    assert feed(lib, n, nmea("GNRMC,000000,A,3351.35900,S,15112.55800,W,0.0,,290228,,,A")) == [2]
    assert abs(n.d.lat + 338559833) <= 1 and abs(n.d.lon + 1512093000) <= 1
    assert n.d.epoch == 1835395200          # leap day 2028-02-29


@pytest.mark.dvp("SW-02")
def test_nmea_epoch_against_libc(lib):
    """Date conversion equals the C library for random dates from 2000 to 2099."""
    lib.nmea_epoch.restype = C.c_uint32
    rnd = random.Random(2)
    for _ in range(5000):
        t = rnd.randrange(946684800, 4102444800)
        g = time.gmtime(t)
        assert lib.nmea_epoch(g.tm_year, g.tm_mon, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec) == t


@pytest.mark.dvp("SW-02")
def test_nmea_rejects_damage(lib):
    """Bad checksum, over-long line, bad coordinates and random bytes are rejected."""
    n = Nmea()
    lib.nmea_init(C.byref(n))
    good = nmea("GNRMC,120000,A,4807.03800,N,01131.00000,E,0.0,0.0,230326,,,A")
    bad = bytearray(good)
    bad[20] ^= 1
    assert feed(lib, n, bad) == [4] and not n.d.rmc_valid
    assert feed(lib, n, b"$" + b"A" * 200 + b"\r\n") == [4]
    assert feed(lib, n, nmea("GNRMC,120000,A,9107.03800,N,01131.00000,E,0.0,0.0,230326,,,A")) == [4]
    assert feed(lib, n, nmea("GNRMC,120000,A,4899.03800,N,01131.00000,E,0.0,0.0,230326,,,A")) == [4]
    rnd = random.Random(3)
    feed(lib, n, rnd.randbytes(200_000))
    feed(lib, n, bytes(rnd.choice(b"$,.*0123456789GNRMCA\r\n-") for _ in range(200_000)))
    feed(lib, n, b"\r\n")
    assert feed(lib, n, good) == [2]
