#!/usr/bin/env python3
"""End-to-end demo: simulated car -> firmware -> modem emulator -> MQTT broker -> backend -> dashboard.

The firmware is the same C code as on the target, built as a host library. The broker, the
backend, the database and the dashboard are the real ones.

  python tools/live_demo.py [--port 8000] [--speed 1] [--no-faults] [--seconds N]
"""
import argparse
import asyncio
import collections
import json
import logging
import math
import pathlib
import socket
import sys
import tempfile
import threading
import time
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / "05_Cloud_Platform/Backend")]
import paho.mqtt.client as mqtt                         # noqa: E402
import uvicorn                                          # noqa: E402

from app.main import create_app                         # noqa: E402
from tools.bench import tcu as T                        # noqa: E402
from tools.bench.bench import Bench                     # noqa: E402
from tools.bench.vehicle import ENGINE_1, Vehicle       # noqa: E402


class BrokerCloud:
    """The network side of the modem emulator, connected to a real broker."""

    def __init__(self, port):
        self.port, self.up, self.c = port, True, None
        self.inbox = collections.deque()

    def connect(self, client_id, _uri, will):
        self.disconnect()
        if not self.up:
            return False
        c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=client_id)
        if will and will[0]:
            c.will_set(will[0], will[1], 1, True)
        c.on_message = lambda _c, _u, m: self.inbox.append((m.topic, m.payload.decode()))
        c.connect("127.0.0.1", self.port, 60)
        c.loop_start()
        self.c = c
        return True

    def alive(self):
        return self.up and self.c is not None

    def disconnect(self):
        if self.c:
            self.c.disconnect()
            self.c.loop_stop()
            self.c = None

    def cut(self):
        """Radio loss: the socket dies without a goodbye, so the broker publishes the last will."""
        self.up = False
        if self.c:
            self.c.loop_stop()
            s = self.c.socket()
            if s:
                s.shutdown(socket.SHUT_RDWR)
                s.close()
            self.c = None

    def publish(self, _t, topic, payload, retain):
        return self.alive() and self.c.publish(topic, payload, qos=1, retain=retain).rc == 0

    def subscribe(self, topic):
        self.c.subscribe(topic, 1)
        return True

    def poll(self):
        return self.inbox.popleft() if self.inbox and self.alive() else None

    @staticmethod
    def http_get(url):
        try:
            return urllib.request.urlopen(url, timeout=5).read()
        except OSError:
            return None


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def start_broker(port):
    from amqtt.broker import Broker
    ready = threading.Event()

    def run():
        async def main():
            b = Broker({"listeners": {"default": {"type": "tcp", "bind": f"127.0.0.1:{port}"}},
                        "plugins": {"amqtt.plugins.authentication.AnonymousAuthPlugin": {"allow_anonymous": True}}})
            await b.start()
            ready.set()
            await asyncio.Event().wait()
        asyncio.run(main())
    threading.Thread(target=run, daemon=True).start()
    if not ready.wait(10):
        raise SystemExit("the MQTT broker did not start")


def drive(car, t):
    """City trip: stops, 50 km/h and a faster section, along a winding route."""
    k = t % 180
    target = 0 if k < 8 else 50 if k < 50 else 12 if k < 60 else 82 if k < 120 else 35 if k < 160 else 0
    dv = max(-3.0, min(2.2, target - car.speed)) * 0.1
    car.speed = max(0.0, car.speed + dv)
    car.brake = dv < -0.1
    car.throttle = max(0.0, min(100.0, dv * 300 + car.speed * 0.25))
    car.rpm = 800 + (car.speed % 32) * 62
    car.coolant = min(90.0, car.coolant + 0.02)
    car.fuel = max(5.0, car.fuel - 0.0005)
    car.heading = (90 + 70 * math.sin(t / 23) + 50 * math.sin(t / 61)) % 360


def reconnect(_car, cloud):
    cloud.up = True


# (second, text, action)
SCRIPT = [
    (0, "ignition on, driving", lambda car, cloud: None),
    (60, "engine control module stops sending (expect U0100-87)", lambda car, cloud: car.mute.add(ENGINE_1)),
    (90, "engine control module is back", lambda car, cloud: car.mute.clear()),
    (120, "mobile network lost, the TCU buffers its telemetry", lambda car, cloud: cloud.cut()),
    (160, "mobile network back, buffered telemetry is sent", reconnect),
    (200, "GNSS receiver disconnected (expect B1A01-87)", lambda car, cloud: setattr(car, "gnss_on", False)),
    (240, "GNSS receiver back", lambda car, cloud: setattr(car, "gnss_on", True)),
]


def say(t, text):
    print(f"[{t / 1000:7.1f} s] {text}", flush=True)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--port", type=int, default=8000)
    a.add_argument("--speed", type=float, default=1.0, help="simulation speed, 1 = real time")
    a.add_argument("--no-faults", action="store_true")
    a.add_argument("--seconds", type=float, default=0, help="stop after this simulated time")
    a = a.parse_args()
    logging.basicConfig(level=logging.ERROR)
    mport = free_port()
    start_broker(mport)
    db = pathlib.Path(tempfile.mkdtemp(prefix="tcu-demo-")) / "demo.db"
    url = f"http://127.0.0.1:{a.port}"
    app = create_app(env={"TCU_DB": str(db), "TCU_MQTT_URL": f"mqtt://127.0.0.1:{mport}", "TCU_PUBLIC_URL": url})
    srv = uvicorn.Server(uvicorn.Config(app, host="127.0.0.1", port=a.port, log_level="error"))
    threading.Thread(target=srv.run, daemon=True).start()
    deadline = time.time() + 15
    while not (srv.started and app.state.broker.connected):
        if time.time() > deadline:
            raise SystemExit(f"the backend did not start (is port {a.port} in use?)")
        time.sleep(0.1)
    image = bytes(range(256)) * 80
    app.state.store.add_firmware(10300, "demo-1.3.0.bin", image)
    print(f"Dashboard: {url}   (Ctrl+C to stop)\n", flush=True)

    cloud = BrokerCloud(mport)
    bench = Bench(cloud)
    car = bench.car = Vehicle(epoch=int(time.time()))
    script = collections.deque(SCRIPT if not a.no_faults else SCRIPT[:1])
    start, link = time.time(), None
    try:
        while not a.seconds or bench.t < a.seconds * 1000:
            while script and bench.t >= script[0][0] * 1000:
                _, text, action = script.popleft()
                say(bench.t, text)
                action(car, cloud)
            if bench.t % 100 == 0:
                drive(car, bench.t / 1000)
                bench.tcu.supply(int(13900 + 250 * math.sin(bench.t / 9000) - car.throttle * 4), int(280 + min(120, bench.t / 5000)))
            if bench.t and not script and not a.no_faults and bench.t % 300000 == 0:
                script.extend((bench.t / 1000 + s, x, f) for s, x, f in SCRIPT[1:])
            bench.tick()
            now = bench.tcu.get(T.LED_LINK)
            if now != link and now in (0, 1):
                link = now
                say(bench.t, "TCU is online" if now else "TCU is offline")
            if bench.t % 20 == 0:
                ahead = bench.t / 1000 / a.speed - (time.time() - start)
                if ahead > 0:
                    time.sleep(ahead)
    except KeyboardInterrupt:
        pass
    rows = app.state.store.one("SELECT count(*) AS n, sum(buffered) AS b FROM telemetry")
    print(f"\n{rows['n']} telemetry messages stored, {rows['b'] or 0} of them buffered during the network loss")
    srv.should_exit = True


if __name__ == "__main__":
    main()
