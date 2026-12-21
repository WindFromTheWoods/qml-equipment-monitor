"""Publish Equipment Monitor v1 telemetry over MQTT 3.1.1."""

import argparse
import json
import math
import os
import random
import signal
import sys
import time
from datetime import datetime, timezone
from threading import Event
from uuid import UUID

DEFAULT_ID = "25bbd3a6-17a0-4c65-9709-635ea0541df8"
SCENARIOS = ("normal", "overheat", "spikes", "disconnect", "invalid", "high-rate")


def arguments(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scenario", choices=SCENARIOS, default="normal")
    parser.add_argument("--device-id", type=UUID, default=os.getenv("DEVICE_ID", DEFAULT_ID))
    parser.add_argument("--host", default=os.getenv("EQUIPMENT_MQTT_HOST", "127.0.0.1"))
    parser.add_argument("--port", type=int, default=os.getenv("EQUIPMENT_MQTT_PORT", "1883"))
    parser.add_argument("--rate", type=float, help="frames/s (default 1, high-rate 100)")
    parser.add_argument("--count", type=int, default=0, help="total frames, 0 runs until stopped")
    parser.add_argument("--seed", type=int, help="repeat the random values")
    parser.add_argument("--disconnect-after", type=int, default=5, help="frames per connected period")
    parser.add_argument("--offline-seconds", type=float, default=12)
    parser.add_argument("--silent", action="store_true",
                        help="pause telemetry instead of disconnecting (disconnect scenario)")
    parser.add_argument("--dry-run", action="store_true", help="print topic and payload without MQTT or delays")
    args = parser.parse_args(argv)
    if args.rate is None:
        args.rate = 100 if args.scenario == "high-rate" else 1
    if not args.device_id.int or not args.host.strip() or not 1 <= args.port <= 65535:
        parser.error("provide a nonzero UUID, a broker host and a port in 1..65535")
    if not 0.01 <= args.rate <= 1000 or args.count < 0:
        parser.error("rate must be 0.01..1000 Hz and count must be nonnegative")
    if args.disconnect_after < 1 or not 0 < args.offline_seconds <= 86400:
        parser.error("provide a positive frame interval and a pause of up to 86400 seconds")
    if args.silent and args.scenario != "disconnect":
        parser.error("--silent requires --scenario disconnect")
    if args.dry_run and not args.count:
        args.count = 12
    return args


def encode(data):
    return json.dumps(data, separators=(",", ":"), allow_nan=False)


class Sensor:
    def __init__(self, args):
        self.device = args.device_id
        self.scenario = args.scenario
        self.rng = random.Random(args.seed)
        self.sequence = 0
        self.last_valid = None

    def frame(self, index):
        # Microseconds fit in a JSON-safe integer and avoid reusing counters on restart.
        self.sequence = max(self.sequence + 1, time.time_ns() // 1000)
        temperature = 70 + 2 * math.sin(index / 6) + self.rng.uniform(-0.4, 0.4)
        if self.scenario == "overheat":
            temperature = min(98, 70 + 0.5 * index)
        elif self.scenario == "spikes" and self.rng.random() < 0.15:
            temperature = self.rng.uniform(88, 110)
        data = {
            "device_id": str(self.device),
            "timestamp": datetime.now(timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z"),
            "sequence": self.sequence,
            "metrics": {
                "temperature": round(temperature, 2),
                "humidity": round(self.rng.uniform(33, 37), 2),
                "voltage": round(self.rng.uniform(11.9, 12.2), 2),
            },
        }
        if self.scenario == "invalid":
            # One valid baseline, seven rejected frames, then a fresh baseline.
            case = index % 8
            if case == 0:
                self.last_valid = data
            elif case == 1:
                return '{"metrics":'
            elif case == 2:
                data["device_id"] = str(UUID(int=self.device.int ^ 1))
            elif case == 3:
                data["timestamp"] = "not-a-date"
            elif case == 4:
                data["metrics"]["temperature"] = "hot"
            elif case == 5:
                data["metrics"]["humidity"] = 150
            elif case == 6:
                return encode(self.last_valid)
            else:
                data["sequence"] = self.last_valid["sequence"] - 1
        return encode(data)


class Publisher:
    def __init__(self, args):
        self.args = args
        self.root = f"equipment/v1/devices/{args.device_id}"
        self.client = None
        self.offline = self.status("offline")

    def status(self, value):
        return encode({"device_id": str(self.args.device_id), "status": value})

    def connect(self):
        if not self.args.dry_run:
            import paho.mqtt.client as mqtt

            ready = Event()
            result = []

            def connected(client, userdata, flags, reason, properties):
                result.append(reason)
                ready.set()

            client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, protocol=mqtt.MQTTv311,
                                 reconnect_on_failure=False)
            client.on_connect = connected
            client.connect_timeout = 5
            client.will_set(self.root + "/status", self.offline, qos=1, retain=True)
            client.connect(self.args.host, self.args.port, keepalive=20)
            self.client = client
            client.loop_start()
            if not ready.wait(6):
                raise TimeoutError("no MQTT connection acknowledgement")
            if result[0].is_failure:
                raise ConnectionError(f"broker rejected connection: {result[0]}")
        self.send("status", self.status("online"))

    def send(self, channel, payload):
        topic = self.root + "/" + channel
        if self.args.dry_run:
            print(topic, payload, sep="\t")
            return
        retained = channel == "status"
        qos = 0 if self.args.scenario == "high-rate" and not retained else 1
        info = self.client.publish(topic, payload, qos=qos, retain=retained)
        info.wait_for_publish(timeout=5)
        if not info.is_published():
            raise TimeoutError(f"publish timed out on {topic}")

    def close(self):
        if self.args.dry_run:
            self.send("status", self.offline)
        elif self.client is not None:
            try:
                if self.client.is_connected():
                    self.send("status", self.offline)
            finally:
                self.client.disconnect()
                self.client.loop_stop()
                self.client = None


def run(args, publisher, stop):
    sensor = Sensor(args)
    sent = 0
    try:
        publisher.connect()
        deadline = time.monotonic()
        while not stop.is_set():
            publisher.send("telemetry", sensor.frame(sent))
            sent += 1
            if sent == args.count:
                break
            if args.scenario == "disconnect" and sent % args.disconnect_after == 0:
                if not args.silent:
                    publisher.close()
                if not args.dry_run and stop.wait(args.offline_seconds):
                    break
                if not args.silent:
                    publisher.connect()
                deadline = time.monotonic()
            elif not args.dry_run:
                # Do not burst to make up for a slow broker.
                now = time.monotonic()
                deadline = max(deadline + 1 / args.rate, now)
                stop.wait(deadline - now)
    finally:
        publisher.close()
    return sent


def main():
    args = arguments()
    stop = Event()
    for sig in (signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, lambda *_: stop.set())
    publisher = Publisher(args)
    if not args.dry_run:
        print(f"{args.scenario}: {publisher.root} at {args.rate:g} Hz", file=sys.stderr)
    try:
        sent = run(args, publisher, stop)
    except (OSError, RuntimeError, ValueError, ImportError) as error:
        print(f"Simulator error: {error}", file=sys.stderr)
        return 1
    print(f"{sent} telemetry frames", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
