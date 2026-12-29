"""Backend tests without a network: the broker is replaced by a recorder."""
import json
import sys
import pathlib

import pytest
from fastapi.testclient import TestClient

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
from app import catalog                             # noqa: E402
from app.main import create_app                     # noqa: E402
from app.store import BadMessage, Store             # noqa: E402

VIN = "TCUDEM00000000001"


class FakeBroker:
    connected = True

    def __init__(self):
        self.sent = []

    def start(self): pass
    def stop(self): pass

    def send(self, vin, body):
        self.sent.append((vin, body))
        return True


@pytest.fixture
def env():
    store, broker = Store(), FakeBroker()
    app = create_app(store, broker, {"TCU_API_TOKEN": "t0ken", "TCU_DEVICE_TOKEN": "dev"})
    with TestClient(app, headers={"Authorization": "Bearer t0ken"}) as c:
        c.store, c.broker = store, broker
        yield c


def tele(seq, ts=1_760_000_000, **k):
    return json.dumps({"v": 1, "seq": seq, "ts": ts + seq, "sats": 9, "vbat": 13.8, "tmp": 31.0, "csq": 20, "dtc": 0, **k})


@pytest.mark.dvp("CLD-01")
def test_telemetry_is_stored_once_and_missing_signals_stay_empty(env):
    for s in (1, 2, 2):                             # QoS 1 duplicate
        env.store.ingest(VIN, "telemetry", tele(s, spd=50.0 if s == 1 else None) if s == 1 else tele(s))
    r = env.get(f"/api/vehicles/{VIN}/telemetry").json()
    assert [x["seq"] for x in r] == [1, 2]
    assert r[0]["speed"] == 50.0 and r[1]["speed"] is None


@pytest.mark.dvp("CLD-01")
@pytest.mark.parametrize("leaf,payload", [
    ("telemetry", "{"), ("telemetry", "[]"), ("telemetry", "{}"), ("telemetry", tele(1, spd=9999)), ("telemetry", tele(1, lat="x")),
    ("status", '{"state":"hacked"}'), ("dtc", '{"dtc":[{"c":"<script>"}]}'), ("dtc", '{"dtc":5}'), ("other", "{}"),
    ("resp", '{"id":"never-sent"}'), ("telemetry", '{"seq":1,"x":"' + "a" * 5000 + '"}')])
def test_bad_messages_are_rejected_and_leave_nothing(env, leaf, payload):
    with pytest.raises(BadMessage):
        env.store.ingest(VIN, leaf, payload)
    assert env.store.rows("SELECT * FROM vehicle") == []


@pytest.mark.dvp("CLD-02")
def test_faults_create_events_and_disappear_when_cleared(env):
    env.store.ingest(VIN, "dtc", '{"dtc":[{"c":"U0100-87","s":47,"n":1,"t":0}]}')
    d = env.get(f"/api/vehicles/{VIN}/dtcs").json()
    assert d[0]["active"] and "engine" in d[0]["text"]
    env.store.ingest(VIN, "dtc", '{"dtc":[{"c":"U0100-87","s":46,"n":1,"t":0}]}')
    assert not env.get(f"/api/vehicles/{VIN}/dtcs").json()[0]["active"]
    env.store.ingest(VIN, "dtc", '{"dtc":[]}')
    assert env.get(f"/api/vehicles/{VIN}/dtcs").json() == []
    assert [e["text"][:8] for e in env.get(f"/api/vehicles/{VIN}/events").json()] == ["Cleared:", "U0100-87", "U0100-87"]


@pytest.mark.dvp("CLD-02")
def test_last_will_marks_vehicle_offline_without_changing_last_seen(env):
    env.store.ingest(VIN, "status", '{"state":"online","sw":"1.2.0"}', now=100)
    env.store.ingest(VIN, "status", '{"state":"offline"}', now=500)
    v = env.get(f"/api/vehicles/{VIN}").json()
    assert (v["state"], v["last_seen"], v["sw"]) == ("offline", 100, "1.2.0")


@pytest.mark.dvp("CLD-03")
def test_remote_uds_round_trip(env):
    env.store.ingest(VIN, "status", '{"state":"online"}')
    cid = env.post(f"/api/vehicles/{VIN}/uds", json={"request": "22 F1 95"}).json()["id"]
    assert env.broker.sent == [(VIN, {"cmd": "uds", "id": cid, "req": "22F195"})]
    assert env.post(f"/api/vehicles/{VIN}/uds", json={"request": "3E00"}).status_code == 409    # one at a time
    env.store.ingest(VIN, "resp", json.dumps({"id": cid, "uds": "62F195" + b"1.2.0".hex()}))
    r = env.get(f"/api/vehicles/{VIN}/commands/{cid}").json()
    assert (r["state"], r["text"]) == ("answered", "Software version: 1.2.0")


@pytest.mark.dvp("CLD-03")
@pytest.mark.parametrize("req,code", [("1101", 422), ("2EF190", 422), ("zz", 422), ("", 422)])
def test_forbidden_or_malformed_uds_is_not_sent(env, req, code):
    env.store.ingest(VIN, "status", '{"state":"online"}')
    assert env.post(f"/api/vehicles/{VIN}/uds", json={"request": req}).status_code == code
    assert env.broker.sent == []


@pytest.mark.dvp("CLD-04")
def test_ota_manifest_is_signed_like_the_firmware_expects(env):
    from tools.bench.bench import manifest
    env.store.ingest(VIN, "status", '{"state":"online"}')
    img = bytes(range(256)) * 20
    assert env.put("/api/firmware/10300", content=img).status_code == 201
    assert env.put("/api/firmware/10300", content=img).status_code == 409
    assert env.put("/api/firmware/10400", content=b"x" * (104 * 1024 + 1)).status_code == 413
    assert env.post(f"/api/vehicles/{VIN}/ota", json={"version": 10300}).status_code == 202
    m, ref = env.broker.sent[0][1], json.loads(manifest(img, 10300))
    assert (m["sig"], m["sha"], m["size"]) == (ref["sig"], ref["sha"], ref["size"])
    assert env.get("/ota/" + m["sha"] + ".bin", headers={"Authorization": ""}).content == img


@pytest.mark.dvp("CLD-05")
def test_access_needs_a_token(env):
    bad = {"Authorization": "Bearer wrong"}
    for path in ("/api/vehicles", "/api/firmware", "/api/stream"):
        assert env.get(path, headers=bad).status_code == 401
    assert env.post(f"/ingest/{VIN}/telemetry", content=tele(1), headers=bad).status_code == 401
    assert env.post(f"/ingest/{VIN}/telemetry", content=tele(1), headers={"Authorization": "Bearer dev"}).status_code == 204
    assert env.post(f"/ingest/{VIN}/telemetry", content="{", headers={"Authorization": "Bearer dev"}).status_code == 422
    assert len(env.get("/api/vehicles").json()) == 1
    assert env.get("/../Database/schema.sql").status_code == 404


def test_uds_answers_are_explained():
    assert catalog.dtc_code(bytes.fromhex("C10087")) == "U0100-87"
    assert catalog.dtc_code(bytes.fromhex("9A224B")) == "B1A22-4B"
    assert catalog.explain("5902FFC100872F056216 2E".replace(" ", "")) == "Fault codes: U0100-87, P0562-16"
    assert catalog.explain("7F2231") == "Rejected: request out of range"
    assert catalog.explain("59027F") == "Fault codes: none"
    assert catalog.explain("62D0013476") == "Supply voltage: 13.43 V"
    assert catalog.explain("62D006014F") == "Board temperature: 33.5 \u00b0C"
