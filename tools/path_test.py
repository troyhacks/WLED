#!/usr/bin/env python3
"""Measure the Path Test effect (FX_MODE_PATHTEST).

The effect draws one pattern in three horizontal bands, each band drawn by a
different writer into the bus's picture:

    top third      the bus's write path (the pixel path's writer)
    middle third   computed and written straight into the picture (the PPA's)
    bottom third   the colours asked of WLED, written straight in (the PS's)

This reads the picture the board holds - the live view is the picture, scaled
- and prints each band's colours, so the picture the panel is given can be
compared with the panel itself.

    python tools/path_test.py [host] [fx]
"""

import asyncio
import collections
import json
import sys
import urllib.request

import websockets

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.6.220"
FX = int(sys.argv[2]) if len(sys.argv) > 2 else 242
PATHTEST = 242


def post(path, obj):
    req = urllib.request.Request(
        f"http://{HOST}{path}",
        data=json.dumps(obj).encode(),
        headers={"Content-Type": "application/json"},
    )
    urllib.request.urlopen(req, timeout=8).read()


async def grab(fx, wait=1.5, frames=6):
    """The live view: the picture, scaled, as the panel's picture holds it."""
    post("/json/state", {"seg": [{"id": 0, "fx": fx}]})
    await asyncio.sleep(wait)
    best = None
    async with websockets.connect(
        f"ws://{HOST}/ws", open_timeout=6, max_size=8 * 1024 * 1024
    ) as ws:
        await ws.send(json.dumps({"lv": True}))
        for _ in range(frames):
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


def band_report(w, h, px, label):
    """Each third of the picture: the colours it holds."""
    rows = h // 3
    for band in range(3):
        y0, y1 = band * rows, (band + 1) * rows if band < 2 else h
        cols = collections.Counter()
        for y in range(y0, y1):
            for x in range(w):
                i = (y * w + x) * 3
                cols[(px[i], px[i + 1], px[i + 2])] += 1
        name = ["top (bus write path)", "middle (raw write)", "bottom (WLED's colours)"][band]
        mean = [0, 0, 0]
        for col, n in cols.items():
            for c in range(3):
                mean[c] += col[c] * n
        n = sum(cols.values())
        mean = [round(m / n, 1) if n else 0 for m in mean]
        top = ", ".join(f"{c} x{k}" for c, k in cols.most_common(3))
        print(f"  {name:26} mean RGB {mean}  distinct {len(cols):4}  top: {top}")


def main():
    frame = asyncio.run(grab(FX))
    if not frame:
        print("no live view frames")
        return
    w, h = frame[2], frame[3]
    px = frame[4:4 + w * h * 3]
    print(f"live view {w}x{h} from {HOST}, effect {FX}")
    band_report(w, h, px, "bands")


if __name__ == "__main__":
    main()
