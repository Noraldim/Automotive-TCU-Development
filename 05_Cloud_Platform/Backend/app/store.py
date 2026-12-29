"""Database access and processing of vehicle messages."""
import hashlib
import hmac
import json
import pathlib
import re
import sqlite3
import threading
import time

from . import catalog

SCHEMA = pathlib.Path(__file__).resolve().parents[2] / "Database/schema.sql"
VIN = re.compile(r"[A-HJ-NPR-Z0-9]{17}|TCUDEM\d{11}")       # ISO 3779, plus the demo VINs
LEAVES = ("telemetry", "status", "dtc", "resp")

# JSON key, column, allowed range
FIELDS = [
    ("lat", "lat", -90, 90), ("lon", "lon", -180, 180), ("alt", "alt", -500, 9000), ("hdg", "heading", 0, 360), ("sats", "sats", 0, 99),
    ("spd", "speed", 0, 400), ("brk", "brake", 0, 1), ("rpm", "rpm", 0, 20000), ("clt", "coolant", -60, 250), ("thr", "throttle", 0, 100),
    ("ign", "ignition", 0, 3), ("fuel", "fuel", 0, 100), ("door", "doors", 0, 255), ("lock", "locked", 0, 1), ("odo", "odometer", 0, 5e6),
    ("vbat", "vbat", 0, 60), ("tmp", "temp", -60, 200), ("csq", "csq", 0, 99), ("dtc", "dtc_count", 0, 255),
]
ONLINE, ACTIVE = "online", 0x01


class BadMessage(ValueError):
    pass


class Store:
    """All access goes through one connection and one lock: simple and fast enough for a test fleet."""

    def __init__(self, path=":memory:", ota_key=b"demo-ota-key-change-me"):
        self.db = sqlite3.connect(path, check_same_thread=False)
        self.db.row_factory = sqlite3.Row
        self.lock = threading.RLock()
        self.key = ota_key
        self.listeners = []                 # called with (vin, leaf) after every change
        with self.lock:
            self.db.executescript(SCHEMA.read_text())

    # -- helpers --------------------------------------------------------------
    def rows(self, sql, *a):
        with self.lock:
            return [dict(r) for r in self.db.execute(sql, a)]

    def one(self, sql, *a):
        r = self.rows(sql, *a)
        return r[0] if r else None

    def _event(self, vin, kind, text, now):
        self.db.execute("INSERT INTO event (vin, ts, kind, text) VALUES (?,?,?,?)", (vin, now, kind, text))

    def _touch(self, vin, now):
        self.db.execute("INSERT INTO vehicle (vin, first_seen, last_seen) VALUES (?,?,?) "
                        "ON CONFLICT (vin) DO UPDATE SET last_seen = excluded.last_seen", (vin, now, now))

    # -- vehicle -> cloud -------------------------------------------------------
    def ingest(self, vin, leaf, payload, now=None):
        """Validates and stores one message. Raises BadMessage; nothing is stored in that case."""
        now = time.time() if now is None else now
        if not VIN.fullmatch(vin) or leaf not in LEAVES:
            raise BadMessage("unknown topic")
        if len(payload) > 4096:
            raise BadMessage("message too long")
        try:
            m = json.loads(payload)
        except (ValueError, RecursionError) as e:
            raise BadMessage("not valid JSON") from e
        if not isinstance(m, dict):
            raise BadMessage("not a JSON object")
        with self.lock, self.db:            # one transaction
            known = self.db.execute("SELECT * FROM vehicle WHERE vin = ?", (vin,)).fetchone()
            if not (leaf == "status" and m.get("state") == "offline" and known):
                self._touch(vin, now)       # a last will does not come from the vehicle
            getattr(self, "_" + leaf)(vin, m, now)
        for f in self.listeners:
            f(vin, leaf)

    @staticmethod
    def _num(m, key, lo, hi, default=None):
        v = m.get(key, default)
        if v is None:
            return None
        if not isinstance(v, (int, float)) or not lo <= v <= hi:
            raise BadMessage(f"field {key} out of range")
        return v

    def _telemetry(self, vin, m, now):
        seq = self._num(m, "seq", 0, 2 ** 32)
        if seq is None:
            raise BadMessage("field seq missing")
        ts = self._num(m, "ts", 0, 2 ** 32) or now      # 0: the TCU has no time yet
        cols = {c: self._num(m, k, lo, hi) for k, c, lo, hi in FIELDS}
        cols.update(vin=vin, seq=seq, ts=ts, received=now, buffered=int(bool(m.get("buf"))))
        self.db.execute(f"INSERT OR IGNORE INTO telemetry ({','.join(cols)}) VALUES ({','.join('?' * len(cols))})", tuple(cols.values()))

    def _status(self, vin, m, now):
        state = m.get("state")
        if state not in (ONLINE, "sleep", "offline"):
            raise BadMessage("unknown state")
        old = self.db.execute("SELECT * FROM vehicle WHERE vin = ?", (vin,)).fetchone()
        text = {k: str(m[k])[:64] for k in ("sw", "hw", "sn", "imei", "ota") if k in m}
        self.db.execute("UPDATE vehicle SET state=?, sw=coalesce(?,sw), hw=coalesce(?,hw), serial=coalesce(?,serial), imei=coalesce(?,imei), "
                        "ota_state=coalesce(?,ota_state), ota_error=coalesce(?,ota_error), dropped=coalesce(?,dropped) WHERE vin=?",
                        (state, text.get("sw"), text.get("hw"), text.get("sn"), text.get("imei"), text.get("ota"),
                         self._num(m, "ota_err", 0, 255), self._num(m, "drop", 0, 2 ** 32), vin))
        if old["state"] != state:
            self._event(vin, "connection", {"online": "Online", "sleep": "Sleep, vehicle parked", "offline": "Connection lost"}[state], now)
        if old["sw"] and text.get("sw") and old["sw"] != text["sw"]:
            self._event(vin, "update", f"Software changed from {old['sw']} to {text['sw']}", now)
        elif text.get("ota") and text["ota"] != (old["ota_state"] or "idle"):
            self._event(vin, "update", f"Update state: {text['ota']}", now)

    def _dtc(self, vin, m, now):
        items = m.get("dtc")
        if not isinstance(items, list) or len(items) > 64:
            raise BadMessage("field dtc missing")
        new = {}
        for d in items:
            if not isinstance(d, dict) or not re.fullmatch(r"[PCBU][0-3][0-9A-F]{3}-[0-9A-F]{2}", str(d.get("c"))):
                raise BadMessage("bad fault code")
            new[d["c"]] = (int(self._num(d, "s", 0, 255, 0)), int(self._num(d, "n", 0, 255, 0)))
        old = {r["code"]: r["status"] for r in self.db.execute("SELECT code, status FROM dtc WHERE vin=?", (vin,))}
        for c, (s, n) in new.items():
            self.db.execute("INSERT INTO dtc VALUES (?,?,?,?,?,?) ON CONFLICT (vin, code) DO UPDATE SET status=excluded.status, "
                            "count=excluded.count, last_seen=excluded.last_seen", (vin, c, s, n, now, now))
            was, is_ = bool(old.get(c, 0) & ACTIVE), bool(s & ACTIVE)
            if is_ and not was:
                self._event(vin, "fault", f"{c} active: {catalog.DTC.get(c, 'unknown fault')}", now)
            elif was and not is_:
                self._event(vin, "fault", f"{c} no longer active", now)
        gone = set(old) - set(new)
        for c in gone:
            self.db.execute("DELETE FROM dtc WHERE vin=? AND code=?", (vin, c))
        if gone:
            self._event(vin, "fault", "Cleared: " + ", ".join(sorted(gone)), now)

    def _resp(self, vin, m, now):
        cur = self.db.execute("UPDATE command SET answered=?, response=? WHERE id=? AND vin=? AND answered IS NULL",
                              (now, json.dumps(m), str(m.get("id")), vin))
        if not cur.rowcount:
            raise BadMessage("answer without request")

    # -- cloud -> vehicle -------------------------------------------------------
    def add_command(self, vin, kind, body):
        with self.lock, self.db:
            self.db.execute("INSERT INTO command (id, vin, kind, request, created) VALUES (?,?,?,?,?)",
                            (body["id"], vin, kind, json.dumps(body), time.time()))

    def open_command(self, vin, max_age):
        return self.one("SELECT id FROM command WHERE vin=? AND answered IS NULL AND kind != 'ota' AND created > ?", vin, time.time() - max_age)

    # -- firmware -----------------------------------------------------------------
    def add_firmware(self, version, name, image):
        sha = hashlib.sha256(image).hexdigest()
        sig = hmac.new(self.key, f"{version}|{len(image)}|{sha}".encode(), hashlib.sha256).hexdigest()
        with self.lock, self.db:
            self.db.execute("INSERT INTO firmware VALUES (?,?,?,?,?,?,?)", (version, name, len(image), sha, sig, time.time(), image))
        return {"version": version, "size": len(image), "sha256": sha}
