#!/usr/bin/env python3
"""Ask the board for its task list over the serial console.

The command is 'C' (wled_serial.cpp: task_list()). The port is opened with
dsrdtr=False, so DTR is never asserted and the P4's USB-serial-jagged reset
path never sees a falling edge. The uptime is read before and after, so a
reset cannot pass unnoticed.

    python tools/console_tasklist.py [port]
"""
import json
import sys
import time
import urllib.request

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM4"
HOST = sys.argv[2] if len(sys.argv) > 2 else "192.168.6.249"


def uptime():
    try:
        with urllib.request.urlopen(f"http://{HOST}/json/info", timeout=6) as r:
            return json.loads(r.read().decode("utf-8", "replace"), strict=False).get("uptime")
    except Exception as e:
        return f"no answer ({type(e).__name__})"


before = uptime()
print("uptime before:", before)

ser = serial.Serial(PORT, 115200, timeout=0.2, dsrdtr=False, rtscts=False)
time.sleep(0.4)
ser.write(b"C")
end = time.time() + 4.0
buf = b""
while time.time() < end:
    try:
        chunk = ser.read(4096)
    except Exception as e:
        print("read error:", e)
        break
    if chunk:
        buf += chunk
ser.close()
print(buf.decode("utf-8", "replace"))
time.sleep(1.0)
print("uptime after:", uptime())
