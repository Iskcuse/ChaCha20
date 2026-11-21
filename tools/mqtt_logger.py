#!/usr/bin/env python3
"""
Record result rows that the ESP32 publishes to bench/<device>/results.

Needed for the ENERGY phase: then the board is powered through the INA219
from an external supply and the USB cable is unplugged, so there is no serial
output - the firmware sends every result row over MQTT instead.

    python tools/mqtt_logger.py                    # broker on this computer
    python tools/mqtt_logger.py --host 192.168.1.100

Stops when the firmware publishes "DONE" (or press Ctrl+C).
"""
import argparse
import datetime as dt
import os
import sys

try:
    import paho.mqtt.client as mqtt
except ImportError:
    sys.exit("paho-mqtt is missing:  pip install -r tools/requirements.txt")

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))


def make_client():
    # paho-mqtt 2.x needs the callback API version, 1.x does not know it.
    try:
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    except AttributeError:
        return mqtt.Client()


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="localhost")
    ap.add_argument("--port", type=int, default=1883)
    ap.add_argument("--topic", default="bench/+/results")
    ap.add_argument("--out", help="output file (default: results/raw/mqtt_<time>.csv)")
    args = ap.parse_args()

    stamp = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
    out = args.out or os.path.join(ROOT, "results", "raw", f"mqtt_{stamp}.csv")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    fh = open(out, "w", encoding="utf-8")

    client = make_client()

    def on_connect(c, userdata, flags, reason_code, properties=None):
        print(f"Connected to {args.host}:{args.port}, listening on {args.topic}")
        c.subscribe(args.topic, qos=0)

    def on_message(c, userdata, msg):
        line = msg.payload.decode("utf-8", errors="replace").strip()
        print(line)
        fh.write(line + "\n")
        fh.flush()
        if line == "DONE":
            c.disconnect()

    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(args.host, args.port, keepalive=60)
    print(f"Writing to {os.path.relpath(out, ROOT)}  (Ctrl+C to stop)")
    try:
        client.loop_forever()
    except KeyboardInterrupt:
        pass
    finally:
        fh.close()
    print(f"Saved {os.path.relpath(out, ROOT)}")


if __name__ == "__main__":
    main()
