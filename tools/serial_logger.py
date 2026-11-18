#!/usr/bin/env python3
"""
Record the benchmark output from the ESP32 serial port into results/raw/.

    python tools/serial_logger.py --port COM5            (Windows)
    python tools/serial_logger.py --port /dev/ttyUSB0    (Linux)
    python tools/serial_logger.py --port /dev/cu.usbserial-0001   (macOS)

Everything is also echoed to the console. The logger stops automatically when
the firmware prints "DONE", or press Ctrl+C. Tip: press the EN/RST button on
the board right after starting the logger to capture a run from the beginning.
"""
import argparse
import datetime as dt
import os
import sys

try:
    import serial  # pyserial
except ImportError:
    sys.exit("pyserial is missing:  pip install -r tools/requirements.txt")

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True, help="serial port of the ESP32")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", help="output file (default: results/raw/serial_<time>.csv)")
    ap.add_argument("--keep-going", action="store_true", help="do not stop at DONE")
    args = ap.parse_args()

    stamp = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
    out = args.out or os.path.join(ROOT, "results", "raw", f"serial_{stamp}.csv")
    os.makedirs(os.path.dirname(out), exist_ok=True)

    with serial.Serial(args.port, args.baud, timeout=1) as port, \
            open(out, "w", encoding="utf-8") as fh:
        print(f"Logging {args.port} -> {os.path.relpath(out, ROOT)}  (Ctrl+C to stop)")
        lines = 0
        try:
            while True:
                raw = port.readline()
                if not raw:
                    continue
                line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                print(line)
                fh.write(line + "\n")
                fh.flush()
                lines += 1
                if line.strip() == "DONE" and not args.keep_going:
                    break
        except KeyboardInterrupt:
            pass
    print(f"\nSaved {lines} lines to {os.path.relpath(out, ROOT)}")


if __name__ == "__main__":
    main()
