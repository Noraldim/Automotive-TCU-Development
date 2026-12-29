"""SIM7600 emulator: AT parser, MQTT and HTTP command sets, fault injection.

The network behind it is a `Cloud` object. `MemoryCloud` keeps everything in
the process (tests); `live.py` provides one that talks to a real broker.
"""
import collections
import re

BOOT_MS = 9000


class MemoryCloud:
    def __init__(self):
        self.up = True
        self.accept = True
        self.published = []         # (time, topic, payload, retain)
        self.subs = set()
        self.files = {}
        self.inbox = collections.deque()
        self.will = None
        self.connected = False

    def connect(self, client_id, uri, will):
        self.connected = self.up and self.accept
        self.will = will
        return self.connected

    def alive(self):
        return self.up and self.connected

    def disconnect(self):
        self.connected = False

    def publish(self, t, topic, payload, retain):
        if not self.up:
            return False
        self.published.append((t, topic, payload, retain))
        return True

    def subscribe(self, topic):
        self.subs.add(topic)
        return True

    def send(self, topic, payload):         # cloud -> vehicle
        self.inbox.append((topic, payload))

    def poll(self):
        return self.inbox.popleft() if self.inbox and self.alive() else None

    def http_get(self, url):
        return self.files.get(url)


class Sim7600:
    def __init__(self, cloud):
        self.cloud = cloud
        self.out = []               # (due time, bytes)
        self.t = 0
        # fault injection
        self.dead = False           # does not answer at all
        self.sim_ok = True
        self.reg = 1                # CEREG <stat>
        self.csq = 21
        self.latency = 15
        self.http_corrupt = False
        self.http_fail_reads = 0
        self.power_cycles = 0
        self.commands = []
        self.off()

    def off(self):
        self.running = False
        self.ready_at = None
        self.rail = self.key = False
        self.buf = b""
        self.want = None            # (length, callback) while in data mode
        self.echo = True
        self.mq = 0                 # 0 stopped, 1 started, 2 acquired, 3 connected
        self.out.clear()
        self.http = None
        self.body = None
        self.topic = self.payload = b""
        self.wt = self.wm = b""

    def say(self, text, delay=None):
        data = text if isinstance(text, bytes) else b"\r\n" + text.encode() + b"\r\n"
        due = self.t + (self.latency if delay is None else delay)
        if self.out:
            due = max(due, self.out[-1][0])
        self.out.append((due, data))

    def pins(self, rail, key):
        if self.rail and not rail:
            self.cloud.disconnect()
            self.off()
        if rail and not self.rail:
            self.rail = True
        if self.rail and self.key and not key and not self.running and self.ready_at is None:
            self.ready_at = self.t + BOOT_MS
            self.power_cycles += 1
        self.key = key

    def feed(self, data):
        if not self.running or self.dead:
            return
        self.buf += data
        while self.buf:
            if self.want:
                n, cb = self.want
                if len(self.buf) < n:
                    return
                d, self.buf = self.buf[:n], self.buf[n:]
                self.want = None
                cb(d)
                continue
            if b"\r" not in self.buf:
                return
            line, self.buf = self.buf.split(b"\r", 1)
            line = line.strip().decode("ascii", "replace")
            if line:
                self.commands.append(line)
                if self.echo:
                    self.say(line.encode() + b"\r\n")
                self.execute(line)

    def data_mode(self, n, cb):
        self.want = (int(n), cb)
        self.say(b"\r\n>")

    def execute(self, c):
        ok = lambda: self.say("OK")
        err = lambda: self.say("ERROR")
        m = lambda p: re.fullmatch(p, c)
        if c == "AT":
            ok()
        elif c == "ATE0":
            self.echo = False
            ok()
        elif c == "AT+CGSN":
            self.say("861234567890123"); ok()
        elif c == "AT+CPIN?":
            if self.sim_ok:
                self.say("+CPIN: READY"); ok()
            else:
                self.say("+CME ERROR: SIM not inserted")
        elif c.startswith("AT+CGDCONT="):
            ok()
        elif c == "AT+CEREG?":
            self.say(f"+CEREG: 0,{self.reg}"); ok()
        elif c == "AT+CSQ":
            self.say(f"+CSQ: {self.csq},99"); ok()
        elif c == "AT+CMQTTSTART":
            if self.mq:
                err()
            else:
                self.mq = 1
                ok(); self.say("+CMQTTSTART: 0", 100)
        elif x := m(r'AT\+CMQTTACCQ=0,"([^"]+)",([01])'):
            if self.mq == 1:
                self.mq = 2; self.cid = x[1]; ok()
            else:
                err()
        elif x := m(r"AT\+CMQTTWILLTOPIC=0,(\d+)"):
            def f(d): self.wt = d; ok()
            self.data_mode(x[1], f)
        elif x := m(r"AT\+CMQTTWILLMSG=0,(\d+),[012]"):
            def f(d): self.wm = d; ok()
            self.data_mode(x[1], f)
        elif x := m(r'AT\+CMQTTCONNECT=0,"([^"]+)",(\d+),1(,"[^"]*","[^"]*")?'):
            if self.mq != 2:
                err(); return
            ok()
            if self.cloud.connect(self.cid, x[1], (self.wt.decode(), self.wm.decode())):
                self.mq = 3
                self.say("+CMQTTCONNECT: 0,0", 300)
            else:
                self.say("+CMQTTCONNECT: 0,3", 1000)
        elif x := m(r"AT\+CMQTTSUB=0,(\d+),1"):
            def f(d):
                ok()
                self.cloud.subscribe(d.decode())
                self.say("+CMQTTSUB: 0,0", 100)
            self.data_mode(x[1], f)
        elif x := m(r"AT\+CMQTTTOPIC=0,(\d+)"):
            def f(d): self.topic = d; ok()
            self.data_mode(x[1], f)
        elif x := m(r"AT\+CMQTTPAYLOAD=0,(\d+)"):
            def f(d): self.payload = d; ok()
            self.data_mode(x[1], f)
        elif x := m(r"AT\+CMQTTPUB=0,1,60(,1)?"):
            if self.mq != 3:
                err(); return
            ok()
            good = self.cloud.publish(self.t, self.topic.decode(), self.payload.decode(), bool(x[1]))
            self.say("+CMQTTPUB: 0,0" if good else "+CMQTTPUB: 0,11", 60)
        elif m(r"AT\+CMQTTDISC=0,\d+"):
            if self.mq == 3:
                self.cloud.disconnect(); self.mq = 2; ok(); self.say("+CMQTTDISC: 0,0", 50)
            else:
                err()
        elif c == "AT+CMQTTREL=0":
            if self.mq == 2:
                self.mq = 1; ok()
            else:
                err()
        elif c == "AT+CMQTTSTOP":
            if self.mq == 1:
                self.mq = 0; ok(); self.say("+CMQTTSTOP: 0", 50)
            else:
                err()
        elif c == "AT+HTTPINIT":
            if self.http is None:
                self.http = ""; ok()
            else:
                err()
        elif x := m(r'AT\+HTTPPARA="URL","([^"]+)"'):
            self.http = x[1]; ok()
        elif c == "AT+HTTPACTION=0":
            ok()
            self.body = self.cloud.http_get(self.http)
            if self.body is None:
                self.say("+HTTPACTION: 0,404,0", 200)
            else:
                self.say(f"+HTTPACTION: 0,200,{len(self.body)}", 500)
        elif x := m(r"AT\+HTTPREAD=(\d+),(\d+)"):
            if self.body is None or self.http_fail_reads > 0:
                self.http_fail_reads -= 1
                err(); return
            d = bytearray(self.body[int(x[1]):int(x[1]) + int(x[2])])
            if self.http_corrupt and d:
                d[0] ^= 1
            ok()
            self.say(f"\r\n+HTTPREAD: {len(d)}\r\n".encode() + bytes(d) + b"\r\n+HTTPREAD: 0\r\n")
        elif c == "AT+HTTPTERM":
            if self.http is None:
                err()
            else:
                self.http = self.body = None; ok()
        else:
            err()

    def tick(self, t):
        """Advances to time t and returns bytes for the TCU."""
        self.t = t
        if self.ready_at is not None and t >= self.ready_at and not self.running:
            self.running, self.ready_at = True, None
            if not self.dead:
                self.say("RDY", 0)
        if not self.running or self.dead:
            self.out.clear()
            return b""
        if self.mq == 3 and self.want is None:
            if not self.cloud.alive():
                self.mq = 2
                self.say("+CMQTTCONNLOST: 0,1")
            elif msg := self.cloud.poll():
                tp, pl = (v if isinstance(v, bytes) else v.encode() for v in msg)
                parts = [f"\r\n+CMQTTRXSTART: 0,{len(tp)},{len(pl)}\r\n".encode(),
                         f"+CMQTTRXTOPIC: 0,{len(tp)}\r\n".encode() + tp + b"\r\n"]
                for i in range(0, len(pl), 256):        # the modem splits long payloads
                    k = pl[i:i + 256]
                    parts.append(f"+CMQTTRXPAYLOAD: 0,{len(k)}\r\n".encode() + k + b"\r\n")
                self.say(b"".join(parts) + b"+CMQTTRXEND: 0\r\n")
        r = b""
        while self.out and self.out[0][0] <= t:
            r += self.out.pop(0)[1]
        return r
