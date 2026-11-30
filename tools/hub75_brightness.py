"""How much of the time each row is lit, in each order.

The brightness of a panel is the fraction of the time the row is lit.  The
row's planes are lit once per plane, so the fraction depends on how far
apart the planes are: spread over the frame (the plane-major order) the
row is lit for a small part of every plane's pass, and gathered (the
row-major order, the old driver's) it is lit in one burst per plane.

    python tools/hub75_brightness.py
"""
import sys

sys.path.insert(0, "tools")
from hub75_timing_check import Geometry, encode  # noqa: E402


def report(name, geo):
    words, lit = encode(geo)
    per_row = {}
    for w, r in zip(words, lit):
        if r is not None:
            per_row[r] = per_row.get(r, 0) + 1
    frame = len(words)
    # The row's slot: the time between two of its latches.  With the planes
    # gathered (the row-major order) that is the row's own groups; with them
    # spread out (the plane-major order) it is the whole frame.
    slot = geo.depth * geo.group_words
    rows = sorted(per_row)
    lo = min(per_row[r] for r in rows)
    hi = max(per_row[r] for r in rows)
    print("%-34s frame %6d words, a row lit %3d..%3d words of its %5d word slot = %5.1f%%..%5.1f%%"
          % (name, frame, lo, hi, slot, 100.0 * lo / slot, 100.0 * hi / slot))


geo_lead = Geometry(64, 64, 32, 6, lead=True)
geo_lag = Geometry(64, 64, 32, 6, lead=False)

report("leading, row-major (new)", geo_lead)
report("lagging, plane-major", geo_lag)
print()
print("the old driver's model: the lit planes are lit for the whole row's")
print("words, so a row at full brightness is lit ~100% of the time.")
