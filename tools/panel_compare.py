#!/usr/bin/env python3
"""Compare the three pictures of the panel, one pixel at a time.

    the live view      the bus's picture - what the renderer drew
    the panel's input  the picture the output driver was given (after the LED map)
    the panel's output the frame the peripheral is scanning, decoded back

Any difference between them is in the driver, and where it is, says which
part: the map (live view against the input), the encoder (the input against
the output), or the scan (the output against what the panel shows).

    python tools/panel_compare.py [host] [fx]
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


def post(obj):
    req = urllib.request.Request(
        f"http://{HOST}/json/state",
        data=json.dumps(obj).encode(),
        headers={"Content-Type": "application/json"},
    )
    urllib.request.urlopen(req, timeout=8).read()


def shot(src):
    raw = urllib.request.urlopen(
        f"http://{HOST}/screenshot.jpg?src={src}", timeout=30
    ).read()
    return Image.open(io.BytesIO(raw)).convert("RGB")


async def liveview(fx, wait=2.0):
    post({"seg": [{"id": 0, "fx": fx}]})
    await asyncio.sleep(wait)
    best = None
    async with websockets.connect(
        f"ws://{HOST}/ws", open_timeout=6, max_size=8 * 1024 * 1024
    ) as ws:
        await ws.send(json.dumps({"lv": True}))
        for _ in range(8):
            try:
                m = await asyncio.wait_for(ws.recv(), timeout=1.5)
            except asyncio.TimeoutError:
                break
            if isinstance(m, (bytes, bytearray)):
                b = bytes(m)
                if len(b) >= 4 and b[0:1] == b"L":
                    if best is None or len(b) > len(best):
                        best = b
    return best


def cmp(a, b, an, bn):
    """The difference between two pictures: where it is and how big."""
    pa, pb = list(a.getdata()), list(b.getdata())
    n = min(len(pa), len(pb))
    w = a.width
    diffs = [(i, max(abs(x - y) for x, y in zip(pa[i], pb[i]))) for i in range(n)]
    bad = [(i, d) for i, d in diffs if d > 24]
    worst = max(diffs, key=lambda t: t[1]) if diffs else (0, 0)
    print(f"  {an} against {bn}: {len(bad)} of {n} pixels differ by more than 24 "
          f"({100.0 * len(bad) / max(1, n):.1f} %), worst {worst[1]} at "
          f"({worst[0] % w}, {worst[0] // w})")
    if bad:
        rows = sorted({i // w for i, _ in bad})
        cols = sorted({i % w for i, _ in bad})
        print(f"    rows {rows[:6]}{'...' if len(rows) > 6 else ''}  "
              f"cols {cols[:6]}{'...' if len(cols) > 6 else ''}")
    return bad


def main():
    frame = asyncio.run(liveview(FX))
    if not frame:
        print("no live view frames")
        return
    w, h = frame[2], frame[3]
    live = Image.frombytes("RGB", (w, h), bytes(frame[4:4 + w * h * 3]))
    print(f"live view {w}x{h}")
    pin = shot("panel")
    pout = shot("panelout")
    print(f"panel input {pin.size}, panel output {pout.size}")
    cmp(live, pin, "the live view", "the panel's input")
    cmp(pin, pout, "the panel's input", "the panel's output")
    cmp(live, pout, "the live view", "the panel's output")


if __name__ == "__main__":
    main()
