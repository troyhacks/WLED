#!/usr/bin/env python3
"""Catch the task list while the board is in the collapsed state.

Opening COM4 resets the P4 (the USB CDC resets it when the port is opened),
so the port is opened ONCE and held open: the board boots, and when it
collapses - the LED fps falls, the sync rate falls with it - the task list
is asked for on the port that is already open.

    python tools/console_collapse_tasklist.py [port] [host]
"""
import json
import sys
import time
import urllib.request

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM4"
HOST = sys.argv[2] if len(sys.argv) > 2 else "192.168.6.249"


def state():
    try:
        with urllib.request.urlopen(f"http://{HOST}/json/info", timeout=6) as r:
            d = json.loads(r.read().decode("utf-8", "replace"), strict=False)
        return d["leds"].get("fps"), d.get("uptime")
    except Exception:
        return None, None


ser = serial.Serial(PORT, 115200, timeout=0.2, dsrdtr=False, rtscts=False)
print("port open - the board reboots now", flush=True)

# Wait for the board to come back and to collapse.
collapsed = False
t0 = time.time()
last = None
while time.time() - t0 < 600:
    time.sleep(5)
    fps, uptime = state()
    if fps is None:
        print(f"t={time.time()-t0:5.0f}  no answer yet", flush=True)
        continue
    if fps != last:
        print(f"t={time.time()-t0:5.0f}  uptime={uptime} fps={fps}", flush=True)
        last = fps
    if fps is not None and fps <= 9 and uptime and uptime > 120:
        collapsed = True
        break

if not collapsed:
    print("the board never collapsed in the window", flush=True)
else:
    print("collapsed - asking for the task list", flush=True)
    time.sleep(1)
    ser.write(b"C")
    end = time.time() + 5.0
    buf = b""
    while time.time() < end:
        try:
            chunk = ser.read(4096)
        except Exception as e:
            print("read error:", e)
            break
        if chunk:
            buf += chunk
    text = buf.decode("utf-8", "replace")
    keep = False
    for line in text.splitlines():
        if "Found" in line and "tasks" in line:
            keep = True
        if keep:
            print(line, flush=True)
        if "USB MSC" in line or "sdio" in line:
            break
ser.close()
