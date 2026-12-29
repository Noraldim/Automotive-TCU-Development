"""Vehicle model: produces the CAN matrix of CAN/vehicle.dbc and NMEA sentences."""
import math
import time

ENGINE_1, SPEED_1, BODY_1, ODO_1 = 0x0C0, 0x0D0, 0x1A0, 0x2F0
CYCLE = {ENGINE_1: 20, SPEED_1: 20, BODY_1: 100, ODO_1: 100}


def crc8(data):
    crc = 0xFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1D) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc ^ 0xFF


def nmea(body):
    c = 0
    for ch in body.encode():
        c ^= ch
    return f"${body}*{c:02X}\r\n".encode()


class Vehicle:
    def __init__(self, epoch=1_790_000_000, lat=48.137154, lon=11.576124):
        self.speed = 0.0            # km/h
        self.rpm = 800.0
        self.coolant = 20.0
        self.throttle = 0.0
        self.fuel = 75.0
        self.ignition = 2
        self.doors = 0
        self.locked = False
        self.brake = False
        self.odo = 12345.6
        self.lat, self.lon, self.alt, self.heading = lat, lon, 519.0, 90.0
        self.epoch0 = epoch
        # fault injection
        self.mute = set()           # CAN identifiers that are not sent
        self.corrupt = set()        # wrong CRC
        self.freeze = set()         # alive counter stuck
        self.bus_silent = False
        self.gnss_on = True
        self.gnss_fix = True
        self.gnss_hdop = 0.9
        self._cnt = dict.fromkeys(CYCLE, 0)

    def payload(self, i):
        d = bytearray(8)
        if i == ENGINE_1:
            d[0:2] = int(self.rpm * 4).to_bytes(2, "little")
            d[2] = int(self.coolant + 40) & 0xFF
            d[3] = int(self.throttle * 2.5 + 0.5)
        elif i == SPEED_1:
            d[0:2] = int(round(self.speed * 100)).to_bytes(2, "little")
            d[2] = int(self.brake)
        elif i == BODY_1:
            d[0] = self.ignition | (self.doors << 2) | (int(self.locked) << 7)
            d[1] = int(self.fuel * 2)
        elif i == ODO_1:
            d[0:4] = int(self.odo * 10).to_bytes(4, "little")
        d[6] = self._cnt[i]
        if i not in self.freeze:
            self._cnt[i] = (self._cnt[i] + 1) & 0x0F
        d[7] = crc8(bytes([i & 0xFF]) + bytes(d[:7]))
        if i in self.corrupt:
            d[7] ^= 0x5A
        return bytes(d)

    def frames(self, t):
        """Frames due at millisecond t."""
        if self.bus_silent:
            return []
        return [(i, self.payload(i)) for i, c in CYCLE.items()
                if t % c == 0 and i not in self.mute]

    def move(self, dt):
        dist = self.speed / 3.6 * dt
        self.odo += dist / 1000
        h = math.radians(self.heading)
        self.lat += dist * math.cos(h) / 111_320
        self.lon += dist * math.sin(h) / (111_320 * math.cos(math.radians(self.lat)))

    def sentences(self, t):
        """GGA and RMC once per second."""
        if not self.gnss_on:
            return b""
        tm = time.gmtime(self.epoch0 + t // 1000)
        hms, dmy = time.strftime("%H%M%S.00", tm), time.strftime("%d%m%y", tm)

        def co(v, w):
            a = abs(v)
            return f"{int(a):0{w}d}{(a - int(a)) * 60:08.5f}"
        la, lo = co(self.lat, 2), co(self.lon, 3)
        ns, ew = "N" if self.lat >= 0 else "S", "E" if self.lon >= 0 else "W"
        if self.gnss_fix:
            return (nmea(f"GNGGA,{hms},{la},{ns},{lo},{ew},1,09,{self.gnss_hdop:.2f},{self.alt:.1f},M,47.0,M,,")
                    + nmea(f"GNRMC,{hms},A,{la},{ns},{lo},{ew},{self.speed / 1.852:.3f},{self.heading:.1f},{dmy},,,A,V"))
        return nmea(f"GNGGA,{hms},,,,,0,02,99.99,,M,,M,,") + nmea(f"GNRMC,{hms},V,,,,,,,{dmy},,,N,V")
