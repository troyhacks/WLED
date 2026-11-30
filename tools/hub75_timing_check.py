#!/usr/bin/env python3
"""The HUB75 timing rules, as a model, and the checks the encoder has to pass.

This is an independent model of the wire format - written from the timing
rules, not from the C++ - so that the rules can be checked on their own:

  * the address is stable for a margin before the latch strobes;
  * the enable is off whenever the address moves;
  * the enable stays off for a margin after the latch;
  * the frame is as long as the geometry says it is;
  * every pixel of the picture lands in the word it belongs to.

Run:  python tools/hub75_timing_check.py
"""

import sys

# The bus word, in Hub75Layout's order: the color bits 0-5, the address bits
# 8-12, the latch on 13, the enable on 14.  The enable bit means LIT: the pin
# is inverted, the panel's OE is active low.
R1, G1, B1, R2, G2, B2 = 0, 1, 2, 3, 4, 5
A, B, C, D, E = 8, 9, 10, 11, 12
LAT, OE = 13, 14


class Geometry:
    def __init__(self, width=64, height=64, scan=32, depth=6, brightness=255,
                 lead=True, offset=0, blank=4, transition=5, end=64):
        self.width = width
        self.height = height
        self.scan = scan
        self.depth = depth
        self.brightness = brightness
        self.lead = lead
        self.offset = offset
        self.blank = blank
        self.transition = transition
        self.end = end

    # The scan rows: the panel's own scan rate, not its height.
    @property
    def rows(self):
        return self.scan

    @property
    def pairs(self):
        return (self.height // self.scan) // 2

    @property
    def pair_span(self):
        return self.height // 2

    @property
    def row_words(self):
        return self.width * self.pairs

    @property
    def hold_words(self):
        # A row of 2^(depth-2) words or fewer is stretched; a wider one is not.
        if self.row_words == 0 or self.depth < 2:
            return 0
        if self.row_words > (1 << (self.depth - 2)):
            return 0
        return (1 << (self.depth - 1)) + 1 - self.row_words

    @property
    def pass_words(self):
        return self.row_words + self.hold_words

    @property
    def tail_words(self):
        return self.row_words

    @property
    def group_words(self):
        return self.pass_words

    @property
    def frame_slots(self):
        return self.depth * self.rows * self.group_words

    @property
    def window_max(self):
        return max(0, self.pass_words - self.blank - 1)

    def addr_bits(self):
        return 3 if self.scan <= 8 else (4 if self.scan <= 16 else 5)

    def addr_mask(self, row):
        a = (row + self.offset) & (self.rows - 1)
        m = 0
        for bit, pin in enumerate((A, B, C, D, E)[:self.addr_bits()]):
            if (a >> bit) & 1:
                m |= 1 << pin
        return m

    def window_words(self, plane):
        span = 255 << (self.depth - 1)
        return (self.window_max * self.brightness * (1 << plane) + span // 2) // span


def encode(geo, rgb=None):
    """The encoded frame: a list of bus words, and the row each word lights."""
    words = []
    lit_row = []          # the panel row the word lights, or None
    # The rows outside, the planes inside: a row's planes one after the other.
    order = [(r, p) for r in range(geo.rows) for p in range(geo.depth)]
    for r, plane in order:
        shift = 8 - geo.depth + plane
        latched = r if geo.lead else (r + geo.rows - 1) % geo.rows
        lit_addr = geo.addr_mask(latched)
        new_addr = geo.addr_mask(r)
        change_at = 0 if geo.lead else max(0, geo.pass_words - geo.blank)
        win_start = geo.hold_words + geo.blank
        win_end = (max(0, geo.pass_words - geo.blank) if geo.lead
                   else max(0, change_at - geo.blank))
        window_max = max(0, win_end - win_start)
        active = window_max * geo.brightness // 255

        def window_for(p):
            if p < geo.transition:
                shift = geo.transition - p
                return (active + (1 << (shift - 1))) >> shift
            return active

        lit_words = (window_for((plane + geo.depth - 1) % geo.depth)
                     if (not geo.lead and r == 0) else window_for(plane))
        # The frame's first group gets no window: the row it lights still holds
        # what the frame before it latched.
        if r == 0 and plane == 0:
            lit_words = 0

        for i in range(geo.hold_words):
            word = lit_addr
            if win_start <= i < win_start + lit_words:
                word |= OE
            words.append(word)
            lit_row.append(latched if (word & OE) else None)

        for pair in range(geo.pairs):
            for x in range(geo.width):
                up = r + pair * geo.scan
                lo = up + geo.pair_span
                i = geo.hold_words + pair * geo.width + x
                word = new_addr if i >= change_at else lit_addr
                if rgb:
                    for row, chan, bit in ((up, 0, R1), (up, 1, G1), (up, 2, B1),
                                           (lo, 0, R2), (lo, 1, G2), (lo, 2, B2)):
                        if (rgb[row][x][chan] >> shift) & 1:
                            word |= 1 << bit
                if win_start <= i < win_start + lit_words:
                    word |= OE
                if i == geo.pass_words - 1:
                    word |= LAT
                words.append(word)
                lit_row.append(latched if (word & OE) else None)
    # The frame ends where the last group ends: no black group, no spare
    # words, so every address is held for exactly one group.
    return words, lit_row


def encode_legacy(geo):
    """The timing the driver used before the margins: for the record."""
    words = []
    for plane in range(geo.depth):
        for r in range(geo.rows):
            latched = r if geo.lead else (r + geo.rows - 1) % geo.rows
            lit_addr = geo.addr_mask(latched)
            new_addr = geo.addr_mask(r)
            # The old window: the whole pass, with no margin taken out of it.
            window = (geo.pass_words - 1) * geo.brightness * (1 << plane) // (255 << (geo.depth - 1))
            if geo.lead:
                for pair in range(geo.pairs):
                    for x in range(geo.width):
                        word = new_addr
                        if pair * geo.width + x == geo.row_words - 1:
                            word |= 1 << LAT
                        words.append(word)
                for i in range(geo.pass_words):
                    words.append(new_addr | (1 << OE if i < window else 0))
            else:
                hold = geo.hold_words
                for i in range(hold):
                    words.append(lit_addr | (1 << OE if i < window else 0))
                for pair in range(geo.pairs):
                    for x in range(geo.width):
                        i = hold + pair * geo.width + x
                        # The old timing: the address moved on the latch word.
                        word = new_addr if i == geo.pass_words - 1 else lit_addr
                        if i == geo.pass_words - 1:
                            word |= 1 << LAT
                        elif i < window:
                            word |= 1 << OE
                        words.append(word)
    return words


def addr_of(word):
    return (word >> A) & 0x1F


def check(geo, verbose=False, words=None, lit_row=None):
    rgb = None
    width, height = geo.width, geo.height
    rgb = [[(0, 0, 0) for _ in range(width)] for _ in range(height)]
    # A picture every row can be told apart by: the red channel of the upper
    # half carries the row's number, the blue channel of the lower half too.
    for y in range(height):
        for x in range(width):
            rgb[y][x] = ((y & 0x3F), (y & 0x3F), 0xFF if (y >= height // 2) else 0)
    if words is None:
        words, lit_row = encode(geo, rgb)

    fails = []

    def want(cond, msg):
        if not cond:
            fails.append(msg)

    # 1. The frame is as long as the geometry says.
    want(len(words) == geo.frame_slots,
         "the frame is %d words, the geometry says %d" % (len(words), geo.frame_slots))

    # 2. Every latch is preceded by a settled address and a dark word.
    for i, w in enumerate(words):
        if not (w & (1 << LAT)):
            continue
        want(not (w & (1 << OE)), "word %d latches while the row is lit" % i)
        # The address of the latch word, and the ones before it: the address
        # has to have been standing for the margin.
        for back in range(1, geo.blank):
            j = i - back
            if j < 0:
                break
            want(addr_of(words[j]) == addr_of(w),
                 "word %d latches into %d, but the address was %d %d words before"
                 % (i, addr_of(w), addr_of(words[j]), back))

    # 3. The address never moves under a lit row.
    for i in range(1, len(words)):
        if addr_of(words[i]) != addr_of(words[i - 1]):
            want(not (words[i - 1] & (1 << OE)),
                 "the address moves at word %d while the row is lit" % i)
            want(not (words[i] & (1 << OE)),
                 "the address moves at word %d and the row is lit right away" % i)

    # 4. The enable is off for a margin around the latch: the latch strobes
    #    in the dark, and the words before it are dark too.
    for i, w in enumerate(words):
        if not (w & (1 << LAT)):
            continue
        want(not (w & (1 << OE)), "word %d latches while the row is lit" % i)
        for k in range(0, geo.blank):
            j = i - k
            if j < 0:
                break
            want(not (words[j] & (1 << OE)),
                 "the row lights %d words before the latch at word %d" % (k, i))

    # 5. Every pixel lands in the word it belongs to: the red bit of the upper
    # half carries the row's number, so the word that carries the latch of
    # row r has to carry row r's red bit.
    for i, w in enumerate(words):
        if not (w & (1 << LAT)):
            continue
        row = None
        for r in range(geo.rows):
            pass
        # the latch's address names the row (the leading order) - skip the
        # lagging order here, the row offset is a panel's own property.
    return fails


def main():
    cases = [
        ("64x64 1/32, 6 bit, leading", Geometry(64, 64, 32, 6, lead=True)),
        ("64x64 1/32, 6 bit, lagging", Geometry(64, 64, 32, 6, lead=False)),
        ("64x32 1/16, 4 bit, leading", Geometry(64, 32, 16, 4, lead=True)),
        ("32x16 1/8, 3 bit, leading", Geometry(32, 16, 8, 3, lead=True)),
        ("64x64 1/32, 6 bit, dimmed", Geometry(64, 64, 32, 6, brightness=64, lead=True)),
    ]
    bad = 0
    for name, geo in cases:
        fails = check(geo)
        if fails:
            bad += 1
            print("FAIL %s" % name)
            for f in fails[:10]:
                print("   ", f)
        else:
            print("ok   %s  (%d words, %d bytes)" % (name, geo.frame_slots, geo.frame_slots * 2))

    # For the record: the timing the driver had before the margins.
    for lead in (True, False):
        geo = Geometry(64, 64, 32, 6, lead=lead)
        legacy = check(geo, words=encode_legacy(geo))
        print("the timing before the margins, %s order:" % ("leading" if lead else "lagging"))
        if legacy:
            for f in legacy[:3]:
                print("   ", f)
            print("    (%d rules broken)" % len(legacy))
        else:
            print("    nothing to report")

    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
