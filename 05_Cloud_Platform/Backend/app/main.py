"""REST API, live stream and dashboard.

Environment: TCU_DB (file), TCU_MQTT_URL (mqtt://user:pass@host:1883 or mqtts://), TCU_API_TOKEN,
TCU_DEVICE_TOKEN (HTTPS ingest), TCU_PUBLIC_URL (base of firmware links), TCU_OTA_KEY.
"""
import asyncio
import contextlib
import hmac
import json
import logging
import os
import pathlib
import re
import time
import uuid

from fastapi import Depends, FastAPI, Header, HTTPException, Query, Request
from fastapi.responses import FileResponse, Response, StreamingResponse
from pydantic import BaseModel, Field

from . import catalog
from .broker import Broker
from .store import BadMessage, Store

DASHBOARD = pathlib.Path(__file__).resolve().parents[2] / "Dashboard"
UDS_ALLOWED = {0x14, 0x19, 0x22, 0x3E}          # the TCU enforces the same list
COMMAND_TIMEOUT = 15
log = logging.getLogger("tcu.api")


class UdsRequest(BaseModel):
    request: str = Field(pattern=r"^([0-9A-Fa-f]{2}\s?){1,32}$", examples=["22F190"])


class OtaRequest(BaseModel):
    version: int = Field(gt=0)


def create_app(store=None, broker=None, env=os.environ):
    store = store or Store(env.get("TCU_DB", "tcu.db"), env.get("TCU_OTA_KEY", "demo-ota-key-change-me").encode())
    broker = broker or Broker(env.get("TCU_MQTT_URL", "mqtt://127.0.0.1:1883"), store)
    token, device_token = env.get("TCU_API_TOKEN", ""), env.get("TCU_DEVICE_TOKEN", "")
    public = env.get("TCU_PUBLIC_URL", "http://127.0.0.1:8000").rstrip("/")
    streams = set()

    @contextlib.asynccontextmanager
    async def lifespan(_app):
        loop = asyncio.get_running_loop()

        def notify(vin, leaf):                  # called from the MQTT thread
            def put():
                for q in streams:
                    if not q.full():
                        q.put_nowait({"vin": vin, "kind": leaf})
            with contextlib.suppress(RuntimeError):
                loop.call_soon_threadsafe(put)
        store.listeners.append(notify)
        if not token:
            log.warning("TCU_API_TOKEN is not set: the API is open. Use this only on your own computer.")
        broker.start()
        yield
        broker.stop()
        store.listeners.remove(notify)

    app = FastAPI(title="Automotive TCU cloud", version="1.0", lifespan=lifespan)

    def user(authorization: str = Header(""), key: str = Query("", include_in_schema=False)):
        given = authorization.removeprefix("Bearer ") or key    # EventSource cannot send headers
        if token and not hmac.compare_digest(given.encode(), token.encode()):
            raise HTTPException(401, "invalid token")

    def vehicle(vin: str):
        v = store.one("SELECT * FROM vehicle WHERE vin=?", vin)
        if not v:
            raise HTTPException(404, "unknown vehicle")
        return v

    api = [Depends(user)]

    @app.get("/api/health")
    def health():
        return {"ok": True, "broker": broker.connected}

    @app.get("/api/vehicles", dependencies=api)
    def vehicles():
        return store.rows("SELECT v.*, (SELECT count(*) FROM dtc d WHERE d.vin=v.vin AND d.status & 1) AS active_dtcs FROM vehicle v ORDER BY vin")

    @app.get("/api/vehicles/{vin}", dependencies=api)
    def detail(v=Depends(vehicle)):
        v["latest"] = store.one("SELECT * FROM telemetry WHERE vin=? ORDER BY ts DESC, id DESC LIMIT 1", v["vin"])
        return v

    @app.get("/api/vehicles/{vin}/telemetry", dependencies=api)
    def telemetry(v=Depends(vehicle), minutes: int = Query(15, ge=1, le=10080), limit: int = Query(2000, ge=1, le=20000)):
        last = store.one("SELECT max(ts) AS t FROM telemetry WHERE vin=?", v["vin"])["t"] or 0
        return store.rows("SELECT * FROM (SELECT * FROM telemetry WHERE vin=? AND ts>=? ORDER BY ts DESC LIMIT ?) ORDER BY ts, seq",
                          v["vin"], last - minutes * 60, limit)

    @app.get("/api/vehicles/{vin}/dtcs", dependencies=api)
    def dtcs(v=Depends(vehicle)):
        return [{**d, "active": bool(d["status"] & 1), "confirmed": bool(d["status"] & 8), "text": catalog.DTC.get(d["code"], "Unknown fault")}
                for d in store.rows("SELECT * FROM dtc WHERE vin=? ORDER BY status & 1 DESC, last_seen DESC", v["vin"])]

    @app.get("/api/vehicles/{vin}/events", dependencies=api)
    def events(v=Depends(vehicle), limit: int = Query(50, ge=1, le=500)):
        return store.rows("SELECT * FROM event WHERE vin=? ORDER BY id DESC LIMIT ?", v["vin"], limit)

    def send(vin, kind, body):
        if kind != "ota" and store.open_command(vin, COMMAND_TIMEOUT):
            raise HTTPException(409, "another command is still running")    # the TCU handles one at a time
        if not broker.connected:
            raise HTTPException(503, "no connection to the broker")
        store.add_command(vin, kind, body)
        if not broker.send(vin, body):
            raise HTTPException(503, "message could not be sent")
        return {"id": body["id"]}

    @app.post("/api/vehicles/{vin}/uds", dependencies=api, status_code=202)
    def uds(r: UdsRequest, v=Depends(vehicle)):
        req = bytes.fromhex(r.request)
        if req[0] not in UDS_ALLOWED:
            raise HTTPException(422, "this service is not allowed remotely (allowed: 14, 19, 22, 3E)")
        return send(v["vin"], "uds", {"cmd": "uds", "id": uuid.uuid4().hex[:12], "req": req.hex().upper()})

    @app.post("/api/vehicles/{vin}/ping", dependencies=api, status_code=202)
    def ping(v=Depends(vehicle)):
        return send(v["vin"], "ping", {"cmd": "ping", "id": uuid.uuid4().hex[:12]})

    @app.get("/api/vehicles/{vin}/commands/{cid}", dependencies=api)
    def command(cid: str, v=Depends(vehicle)):
        c = store.one("SELECT * FROM command WHERE id=? AND vin=?", cid, v["vin"])
        if not c:
            raise HTTPException(404, "unknown command")
        c["request"] = json.loads(c["request"])
        c["response"] = json.loads(c["response"]) if c["response"] else None
        c["state"] = "answered" if c["answered"] else "timeout" if time.time() - c["created"] > COMMAND_TIMEOUT else "waiting"
        if c["response"] and "uds" in c["response"]:
            c["text"] = catalog.explain(str(c["response"]["uds"]))
        return c

    @app.get("/api/firmware", dependencies=api)
    def firmware():
        return store.rows("SELECT version, name, size, sha256, uploaded FROM firmware ORDER BY version DESC")

    @app.put("/api/firmware/{version}", dependencies=api, status_code=201)
    async def upload(version: int, request: Request, name: str = Query("tcu.bin", pattern=r"^[\w.-]{1,64}$")):
        if store.one("SELECT 1 AS x FROM firmware WHERE version=?", version):
            raise HTTPException(409, "this version already exists")
        image = b""
        async for part in request.stream():
            image += part
            if len(image) > 104 * 1024:         # size of the application area in the TCU
                raise HTTPException(413, "image is larger than the application area (104 KB)")
        if not image:
            raise HTTPException(422, "empty image")
        return store.add_firmware(version, name, image)

    @app.post("/api/vehicles/{vin}/ota", dependencies=api, status_code=202)
    def ota(r: OtaRequest, v=Depends(vehicle)):
        f = store.one("SELECT version, size, sha256, signature FROM firmware WHERE version=?", r.version)
        if not f:
            raise HTTPException(404, "unknown firmware version")
        return send(v["vin"], "ota", {"cmd": "ota", "id": uuid.uuid4().hex[:12], "ver": f["version"], "size": f["size"],
                                      "url": f"{public}/ota/{f['sha256']}.bin", "sha": f["sha256"], "sig": f["signature"]})

    # -- used by the vehicles ----------------------------------------------------
    @app.get("/ota/{sha}.bin")
    def image(sha: str):
        """Integrity comes from the signed manifest; the unguessable name keeps the image private."""
        f = store.one("SELECT image FROM firmware WHERE sha256=?", sha)
        if not f:
            raise HTTPException(404)
        return Response(f["image"], media_type="application/octet-stream")

    @app.post("/ingest/{vin}/{leaf}", status_code=204)
    async def ingest(vin: str, leaf: str, request: Request, authorization: str = Header("")):
        """HTTPS as an alternative to MQTT for vehicle -> cloud messages."""
        if not device_token:
            raise HTTPException(404, "HTTPS ingest is off (TCU_DEVICE_TOKEN is not set)")
        if not hmac.compare_digest(authorization.encode(), f"Bearer {device_token}".encode()):
            raise HTTPException(401, "invalid token")
        try:
            store.ingest(vin, leaf, await request.body())
        except BadMessage as e:
            raise HTTPException(422, str(e)) from e

    # -- live stream and dashboard -------------------------------------------------
    @app.get("/api/stream", dependencies=api)
    async def stream(request: Request):
        q = asyncio.Queue(100)
        streams.add(q)

        async def gen():
            try:
                yield ": connected\n\n"
                while not await request.is_disconnected():
                    try:
                        yield f"data: {json.dumps(await asyncio.wait_for(q.get(), 5))}\n\n"
                    except asyncio.TimeoutError:
                        yield ": alive\n\n"
            finally:
                streams.discard(q)
        return StreamingResponse(gen(), media_type="text/event-stream", headers={"Cache-Control": "no-cache"})

    @app.get("/", include_in_schema=False)
    def index():
        return FileResponse(DASHBOARD / "index.html")

    @app.get("/{name}", include_in_schema=False)
    def asset(name: str):
        if not re.fullmatch(r"(app\.js|style\.css)", name):
            raise HTTPException(404)
        return FileResponse(DASHBOARD / name)

    app.state.store, app.state.broker = store, broker
    return app
