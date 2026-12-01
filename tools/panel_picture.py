#!/usr/bin/env python3
"""Compare the picture the board holds with the picture the panel is given.

The live view is the bus's picture - what the renderer drew.  The screenshot
with src=panel is the picture the output driver is given: the bus's picture
after the LED map and the colour order.  When the two differ, the fault is
between them - the copy, the map, or what the CPU can see of a picture the
accelerator wrote.

    python tools/panel_picture.py [host] [fx]
"""

import asyncio
import io
import json
import sys
import urllib.request

import websockets
from PIL import Image

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.6.220"
FX = int(sys.argv[2]) if len(sys.argv) > 2 else 242


def post(path, obj):
    req = urllib.request.Request(
        f"http://{HOST}{path}",
        data=json.dumps(obj).encode(),
        headers={"Content-Type": "application/json"},
    )
    urllib.request.urlopen(req, timeout=8).read()


async def liveview(fx, wait=1.5):
    post("/json/state", {"seg": [{"id": 0, "fx": fx}]})
    await asyncio.sleep(wait)
    best = None
    async with websockets.connect(
        f"ws://{HOST}/ws", open_timeout=6, max_size=8 * 1024 * 1024
    ) as ws:
        await ws.send(json.dumps({"lv": True}))
        for _ in range(6):
            try:
                msg = await asyncio.wait_for(ws.recv(), timeout=1.5)
            except asyncio.TimeoutError:
                break
            if isinstance(msg, (bytes, bytearray)):
                b = bytes(msg)
                if len(b) >= 4 and b[0:1] == b"L":
                    if best is None or len(b) > len(best):
                        best = b
    return best


def panel_picture():
    """The picture the output driver is given, as a JPEG."""
    raw = urllib.request.urlopen(
        f"http://{HOST}/screenshot.jpg?src=panel", timeout=25
    ).read()
    return Image.open(io.BytesIO(raw)).convert("RGB")


def main():
    frame = asyncio.run(liveview(FX))
    if not frame:
        print("no live view frames")
        return
    w, h = frame[2], frame[3]
    bus = frame[4:4 + w * h * 3]
    buspx = [tuple(bus[i:i + 3]) for i in range(0, len(bus), 3)]

    pan = panel_picture()
    if pan.size != (w, h):
        print(f"panel picture is {pan.size}, the live view is {w}x{h}")
    panpx = list(pan.getdata())
    n = min(len(buspx), len(panpx))

    # The panel picture is the bus's picture after the map and the colour
    # order, so the two are compared in order: a difference shows as a shifted
    # or a permuted picture.
    worst = 0
    worst_at = -1
    diff = 0
    for i in range(n):
        d = max(abs(a - b) for a, b in zip(buspx[i], panpx[i]))
        if d > worst:
            worst, worst_at = d, i
        if d > 24:
            diff += 1
    print(f"live view {w}x{h}, panel picture {pan.size}")
    print(f"pixels compared: {n}")
    print(f"pixels differing by more than 24: {diff} ({100.0 * diff / n:.1f} %)")
    print(f"worst difference: {worst} at ({worst_at % w}, {worst_at // w})")
    for y in (0, h // 3, 2 * h // 3, h - 1):
        i = y * w + w // 2
        print(f"  row {y:3} middle: live {buspx[i]}   panel {panpx[i]}")


if __name__ == "__main__":
    main()
