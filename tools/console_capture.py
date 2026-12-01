#!/usr/bin/env python3
"""Read a P4's console for a while and print what it says.

The port is opened with dsrdtr=False, so DTR is never asserted and the
P4's USB-serial-jagged reset path never sees a falling edge (see
tools/console_log.py).  The port is opened ONCE and held open: opening and
closing it in a loop resets the board.

    python tools/console_capture.py [port] [seconds]
"""
import sys
import time

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM4"
SECS = float(sys.argv[2]) if len(sys.argv) > 2 else 60.0

ser = serial.Serial(PORT, 115200, timeout=0.2, dsrdtr=False, rtscts=False)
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
        lines = buf.split(b"\n")
        buf = lines.pop()
        for ln in lines:
            print(ln.decode("utf-8", "replace"), flush=True)
if buf:
    print(buf.decode("utf-8", "replace"))
ser.close()
