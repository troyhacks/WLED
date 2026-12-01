#!/usr/bin/env python3
"""Read the P4's console for a while and print what it says.

    python tools/read_console.py [port] [seconds]
"""

import sys
import time

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM14"
SECS = float(sys.argv[2]) if len(sys.argv) > 2 else 12.0

ser = serial.Serial(PORT, 115200, timeout=0.2)
end = time.time() + SECS
buf = b""
while time.time() < end:
    try:
        chunk = ser.read(4096)
    except Exception as e:
        print("read error:", e)
        break
    if chunk:
        buf += chunk
        # keep only what is new
        lines = buf.split(b"\n")
        buf = lines.pop()
        for ln in lines:
            print(ln.decode("utf-8", "replace"))
if buf:
    print(buf.decode("utf-8", "replace"))
ser.close()
