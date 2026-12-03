"""USB-cable dashboard: reads the ESP32 over USB and serves the same live dashboard.

    python usb_bridge.py              finds the ESP32's port by itself
    python usb_bridge.py --port COM5  or name it

Then open http://127.0.0.1:8080 (opened automatically). Needs: pip install pyserial
The page is dashboard.h's HTML, and /data answers in the ESP32's own format.
"""
import argparse
import itertools
import json
import re
import sys
import threading
import time
import webbrowser
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

import serial
from serial.tools import list_ports

HERE = Path(__file__).resolve().parent
HTML = re.search(r'R"rawliteral\((.*)\)rawliteral"', (HERE / "dashboard.h").read_text(encoding="utf-8"), re.S)
HTML = HTML.group(1).encode("utf-8")

HZ = 100
MAX_SEND = 250        # samples per /data response, same as the ESP32
STALE_AFTER = 3.0     # seconds without data before the page shows "Disconnected"

lock = threading.Lock()
samples = deque(maxlen=6000)  # (seq, [ms, ax, ay, az, gx, gy, gz]), ~60 s
next_seq = 0                  # running sample number, kept across ESP32 restarts
status = None                 # latest status from the ESP32
last_rx = 0.0
usb_dropped = 0


def find_port():
    for p in list_ports.comports():
        desc = p.description or ""
        if p.vid in (0x10C4, 0x1A86, 0x0403) or "CP210" in desc or "CH340" in desc:
            return p.device
    return None


def handle_line(line, state):
    global next_seq, status, last_rx, usb_dropped
    if line.startswith("D,"):
        parts = line[2:].split(",")
        if len(parts) != 8:
            return
        try:
            esp_seq, values = int(parts[0]), [int(x) for x in parts[1:]]
        except ValueError:
            return
        with lock:
            prev = state.get("esp_seq")
            if prev is not None and esp_seq > prev + 1:
                usb_dropped += esp_seq - prev - 1
            state["esp_seq"] = esp_seq
            samples.append((next_seq, values))
            next_seq += 1
            last_rx = time.time()
    elif line.startswith("J,"):
        try:
            d = json.loads(line[2:])
        except ValueError:
            return
        with lock:
            status = d
            last_rx = time.time()
    elif line and "in_view=" not in line:  # skip the 1 s status line, even partial ones
        print("ESP32:", line)


def reader(port_arg):
    waiting_shown = False
    while True:
        port = port_arg or find_port()
        if not port:
            if not waiting_shown:
                print("Waiting for the ESP32... plug in its USB cable.")
                waiting_shown = True
            time.sleep(2)
            continue
        waiting_shown = False
        ser = serial.Serial()
        ser.port, ser.baudrate, ser.timeout = port, 115200, 0.1
        ser.dtr = ser.rts = False  # opening the port must not reset the board
        try:
            ser.open()
        except serial.SerialException as e:
            print(f"Can't open {port}: {e}\n  Close the Arduino Serial Monitor if it is open.")
            time.sleep(2)
            continue
        ser.reset_input_buffer()  # drop stale bytes the USB chip kept from before
        print(f"Connected to the ESP32 on {port}.")
        state, buf, last_keepalive = {}, b"", 0.0
        try:
            while True:
                if time.time() - last_keepalive >= 1:
                    ser.write(b"S")
                    last_keepalive = time.time()
                buf += ser.read(ser.in_waiting or 1)
                *lines, buf = buf.split(b"\n")
                for raw in lines:
                    handle_line(raw.decode("utf-8", "replace").strip(), state)
        except (serial.SerialException, OSError) as e:
            print(f"Lost the ESP32 ({e}). Reconnecting...")
            try:
                ser.close()
            except Exception:
                pass
            time.sleep(1)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, code, body, ctype):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        url = urlparse(self.path)
        if url.path == "/":
            return self.send(200, HTML, "text/html; charset=utf-8")
        if url.path != "/data":
            return self.send(404, b"Not found", "text/plain")
        try:
            since = int(parse_qs(url.query).get("since", ["-1"])[0])
        except ValueError:
            since = -1
        with lock:
            if status is None or time.time() - last_rx > STALE_AFTER:
                return self.send(503, b'{"error":"no data from the ESP32"}', "application/json")
            count = next_seq
            oldest = samples[0][0] if samples else count
            first = max(0, count - HZ) if since < 0 else since + 1
            if first > count:
                first = max(0, count - HZ)
            gap = since >= 0 and first < oldest
            first = max(first, oldest)
            n = min(count - first, MAX_SEND)
            batch = [v for _, v in itertools.islice(samples, first - oldest, first - oldest + n)]
            d = dict(status, link="usb", usbDropped=usb_dropped, gap=gap, s0=first, s=batch)
        self.send(200, json.dumps(d, separators=(",", ":")).encode(), "application/json")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port, e.g. COM5 (default: find it)")
    ap.add_argument("--http-port", type=int, default=8080)
    ap.add_argument("--no-browser", action="store_true", help="don't open the browser")
    args = ap.parse_args()
    # garbled serial bytes after a reconnect must not crash the reader on a cp1252 console
    sys.stdout.reconfigure(errors="replace")

    threading.Thread(target=reader, args=(args.port,), daemon=True).start()
    try:
        server = ThreadingHTTPServer(("127.0.0.1", args.http_port), Handler)
    except OSError:
        raise SystemExit(f"Port {args.http_port} is busy. Try: python usb_bridge.py --http-port 8081")
    url = f"http://127.0.0.1:{args.http_port}"
    print(f"Dashboard: {url}   (press Ctrl+C to stop)")
    if not args.no_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("Stopped.")


if __name__ == "__main__":
    main()
