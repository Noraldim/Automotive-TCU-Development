"""Wires the firmware, the vehicle and the modem together, one millisecond at a time."""
import hashlib
import hmac
import itertools
import json

from . import tcu as T
from .modem import MemoryCloud, Sim7600
from .vehicle import Vehicle

VIN = "TCUDEM00000000001"
OTA_KEY = b"demo-ota-key-change-me"
DIAG_REQ, DIAG_RESP, DIAG_FUNC, TCU_STATUS = 0x754, 0x75C, 0x7DF, 0x5C0


def manifest(image, ver=10300, url="http://ota/fw.bin", mid="ota1", key=OTA_KEY, **over):
    sha = hashlib.sha256(image).hexdigest()
    m = dict(cmd="ota", id=mid, ver=ver, size=len(image), url=url, sha=sha)
    m["sig"] = hmac.new(key, f"{ver}|{len(image)}|{sha}".encode(), hashlib.sha256).hexdigest()
    m.update(over)
    return json.dumps(m, separators=(",", ":"))


class Bench:
    def __init__(self, cloud=None, boot=True):
        self.tcu = T.Tcu()
        self.car = Vehicle()
        self.cloud = cloud or MemoryCloud()
        self.modem = Sim7600(self.cloud)
        self.t = 0                  # bench time, continues over ECU resets
        self.tx = []                # CAN frames sent by the TCU: (t, id, data)
        self.auto_reset = True
        self.resets = 0
        self._id = itertools.count(1)
        if boot:
            self.tcu.boot()

    # -- simulation ---------------------------------------------------------
    def tick(self):
        tcu, t = self.tcu, self.t
        for i, d in self.car.frames(t):
            tcu.can_in(i, d)
        if t % 1000 == 0:
            self.car.move(1.0)
            s = self.car.sentences(t)
            if s:
                tcu.uart_in(T.UART_GNSS, s)
        self.modem.pins(bool(tcu.get(T.RAIL)), bool(tcu.get(T.PWRKEY)))
        self.modem.feed(tcu.uart_out(T.UART_LTE))
        d = self.modem.tick(t)
        if d:
            tcu.uart_in(T.UART_LTE, d)
        tcu.step(1)
        self.tx += [(t, i, d) for i, d in tcu.can_out()]
        self.t += 1
        if tcu.get(T.RESET_REQ) and self.auto_reset:
            self.reset()

    def reset(self, reason=T.RST_SOFTWARE):
        self.resets += 1
        self.tcu.l.boot_run()
        self.tcu.boot(reason)

    def run(self, seconds):
        for _ in range(int(seconds * 1000)):
            self.tick()

    def until(self, cond, timeout_s):
        """Runs until cond() is true; returns the elapsed seconds, or None."""
        t0 = self.t
        while self.t - t0 < timeout_s * 1000:
            if cond():
                return (self.t - t0) / 1000
            self.tick()
        return (self.t - t0) / 1000 if cond() else None

    def online(self, timeout_s=60):
        r = self.until(lambda: self.tcu.get(T.LED_LINK) == 1, timeout_s)
        assert r is not None, "TCU did not get online:\n" + self.tcu.log()
        return r

    # -- cloud view ---------------------------------------------------------
    def messages(self, leaf, since=0):
        return [json.loads(p) for t, tp, p, _ in self.cloud.published
                if tp == f"tcu/{VIN}/{leaf}" and t >= since]

    def dtcs(self):
        """Last DTC report as {code: status}."""
        m = self.messages("dtc")
        return {d["c"]: d["s"] for d in m[-1]["dtc"]} if m else {}

    def command(self, obj, timeout_s=10):
        text = obj if isinstance(obj, str) else json.dumps(obj, separators=(",", ":"))
        mid = json.loads(text)["id"]
        self.cloud.send(f"tcu/{VIN}/cmd", text)
        self.until(lambda: any(m["id"] == mid for m in self.messages("resp")), timeout_s)
        return next((m for m in self.messages("resp") if m["id"] == mid), None)

    # -- diagnostic tester on CAN --------------------------------------------
    def uds(self, request, functional=False, timeout_s=1.5, fc=True):
        """Sends a UDS request with ISO-TP and returns the response bytes or None."""
        req = bytes.fromhex(request) if isinstance(request, str) else request
        mark = len(self.tx)
        rid = DIAG_FUNC if functional else DIAG_REQ
        pick = lambda: [d for _, i, d in self.tx[mark:] if i == DIAG_RESP]
        if len(req) <= 7:
            self.tcu.can_in(rid, (bytes([len(req)]) + req).ljust(8, b"\xAA"))
        else:
            self.tcu.can_in(rid, bytes([0x10 | len(req) >> 8, len(req) & 0xFF]) + req[:6])
            assert self.until(lambda: pick() and pick()[0][0] >> 4 == 3, 0.5) is not None, "no flow control"
            mark = len(self.tx)
            for n, i in enumerate(range(6, len(req), 7), 1):
                self.run(0.003)
                self.tcu.can_in(rid, (bytes([0x20 | n & 15]) + req[i:i + 7]).ljust(8, b"\xAA"))
        if self.until(lambda: bool(pick()), timeout_s) is None:
            return None
        f = pick()[0]
        if f[0] >> 4 == 0:
            return f[1:1 + f[0]]
        total = (f[0] & 15) << 8 | f[1]
        if fc:
            self.tcu.can_in(DIAG_REQ, bytes([0x30, 0, 0, 0, 0, 0, 0, 0]))
        need = 1 + -(-(total - 6) // 7)
        if self.until(lambda: len(pick()) >= need, timeout_s) is None:
            return None
        fr = pick()
        for n, c in enumerate(fr[1:need], 1):
            assert c[0] == 0x20 | n & 15, "consecutive frame out of order"
        return (f[2:] + b"".join(c[1:] for c in fr[1:need]))[:total]
