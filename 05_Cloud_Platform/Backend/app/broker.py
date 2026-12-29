"""MQTT connection of the backend."""
import json
import logging
import ssl
from urllib.parse import urlparse

import paho.mqtt.client as mqtt

from .store import BadMessage

log = logging.getLogger("tcu.mqtt")


class Broker:
    def __init__(self, url, store, client_id="tcu-backend"):
        self.store, u = store, urlparse(url)
        self.host, self.port, tls = u.hostname, u.port or (8883 if u.scheme == "mqtts" else 1883), u.scheme == "mqtts"
        self.rejected = 0
        self.c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=client_id, clean_session=True)
        if u.username:
            self.c.username_pw_set(u.username, u.password)
        if tls:
            self.c.tls_set(cert_reqs=ssl.CERT_REQUIRED)
        self.c.on_connect = self._connected
        self.c.on_message = self._message

    def start(self):
        self.c.connect_async(self.host, self.port, 30)
        self.c.loop_start()

    def stop(self):
        self.c.disconnect()
        self.c.loop_stop()

    @property
    def connected(self):
        return self.c.is_connected()

    def _connected(self, c, _u, _f, rc, _p):
        log.info("broker: %s", rc)
        if not rc.is_failure:
            c.subscribe([(f"tcu/+/{leaf}", 1) for leaf in ("telemetry", "status", "dtc", "resp")])

    def _message(self, _c, _u, msg):
        try:
            _, vin, leaf = msg.topic.split("/")
            self.store.ingest(vin, leaf, msg.payload)
        except BadMessage as e:
            self.rejected += 1
            log.warning("rejected %s: %s", msg.topic, e)
        except Exception:                               # one bad message must not stop the client thread
            self.rejected += 1
            log.exception("message on %s failed", msg.topic)

    def send(self, vin, body):
        """QoS 1, not retained: an old command must never run after a reconnect."""
        info = self.c.publish(f"tcu/{vin}/cmd", json.dumps(body, separators=(",", ":")), qos=1)
        return info.rc == mqtt.MQTT_ERR_SUCCESS
