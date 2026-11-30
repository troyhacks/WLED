"""Dump the encoded frame's words at the places that matter: the first group,
the last group and the frame's end.

    python tools/hub75_dump.py [lead] [offset]
"""
import sys

sys.path.insert(0, "tools")
from hub75_timing_check import Geometry, encode, addr_of  # noqa: E402

OE = 1 << 14
LAT = 1 << 13

lead = True if len(sys.argv) < 2 or sys.argv[1] != "lag" else False
offset = int(sys.argv[2]) if len(sys.argv) > 2 else 0

geo = Geometry(64, 64, 32, 6, lead=lead, offset=offset, blank=4)
words, lit = encode(geo)

print("geometry: %dx%d 1/%d, %d bit, %s address, offset %d, blank %d"
      % (geo.width, geo.height, geo.scan, geo.depth,
         "leading" if lead else "lagging", offset, geo.blank))
print("frame: %d words" % len(words))


def show(title, start, count):
    print("\n%s (words %d..%d)" % (title, start, start + count - 1))
    for i in range(start, min(start + count, len(words))):
        w = words[i]
        marks = []
        if w & OE:
            marks.append("LIT")
        if w & LAT:
            marks.append("LATCH")
        print("  %6d  addr %2d  %-11s %s" % (i, addr_of(w), ",".join(marks) or "-",
                                            "0x%04X" % w))


group = geo.row_words + (geo.pass_words if lead else 0)
# The frame's last latch is the black group's, and the spare words follow it.
latch = max(i for i, w in enumerate(words) if w & LAT)
show("the first group (plane 0, row 0)", 0, 8)
show("the first group's tail", geo.row_words, 8)
show("the last group's tail", len(words) - geo.row_words - 12, 12)
show("the frame's end (the black group)", latch - 4, 8)
show("the spare words after the last latch", latch + 1, 4)

# The lit windows: which rows are lit, and for how long.
print("\nthe lit windows in the first frame:")
row = None
count = 0
for i, w in enumerate(words):
    if w & OE:
        if lit[i] != row:
            if row is not None:
                print("   row %2d lit for %d words" % (row, count))
            row = lit[i]
            count = 1
        else:
            count += 1
    else:
        if row is not None:
            print("   row %2d lit for %d words" % (row, count))
            row = None
            count = 0
if row is not None:
    print("   row %2d lit for %d words" % (row, count))
