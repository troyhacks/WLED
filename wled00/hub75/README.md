# The HUB75 panel driver

This directory is the native HUB75 driver: a LED panel driven straight from
the chip's own pins, with no receiving card in between.  It is **ported from
[MoonLight](https://github.com/MoonModules/MoonLight)** (GPL-3.0, like
WLED-MM), and it is meant to be shared back and forth with that project.

MoonLight's HUB75 driver is the sibling of its `PanelCardDriver`, which drives
the same panels over Ethernet to a ColorLight card.  This one is the local
path: fourteen lines of the chip's own, and a bit-plane encoder that feeds
the panel's peripheral.

## The address, leading or lagging

MoonLight's encoder makes the row address **lag the data by one row**: row
`r`'s words name row `r - 1`, and the latch word moves the address to `r` in
the dark.  That is right on a panel whose shift register is **shared** between
the rows: the data goes into the one register and the latch puts it in the row
the address names.  It also keeps the picture on the panel in the frame it was
encoded, with no frame of latency.

On a panel whose shift register **belongs to the row**, the lag puts the data
in the wrong row: the picture comes out one row low.  The classic HUB75
timing - the address is set, the row's data is clocked into it, the latch
strobes - has no such problem and is right on both kinds of panel, at the
price of one frame of latency.

`Hub75Geometry::addressLeadsData` chooses between the two, and the LED
settings page exposes it ("Address leads the data").  Leading is the default
here; MoonLight's own panel takes the lagging one, so the setting is worth
keeping on both sides.

The lit window follows the address too.  With the address lagging, the first
row of a plane lights the last row of the plane before, so it takes that
plane's window; with the address leading, every row takes its own plane's
window, and the picture is even.

## The margins, and why the picture came out with bright lines

Three things have to be true at the latch, and the encoder now keeps all
three.  The old driver's `latch_blanking` is the model: four to eight words
of margin around the latch and around the move of the address.

* **The address has to settle before the latch strobes.**  The latch tells the
  panel which row the shifted data belongs to, and it reads the address at the
  moment it strobes.  An address that moves on the latch word has not settled
  by then - the panel's decode still carries the row it was on - so the data
  lands a row out.  In the lagging order the address therefore moves a margin
  *before* the latch, not on it.
* **The enable has to be off when the address moves**, or the panel shows the
  row change under a lit row: a bright line at every row boundary, on the
  brightest plane, so only at full brightness.
* **The enable has to be off for a margin before the latch too**, so the latch
  strobes in the dark.

The margin is `Hub75Geometry::blankWords`, and it is a **setting**: the LED
settings page has a field for it ("HUB75 blanking margin"), so a panel that
wants a bigger one can have it without a rebuild.  It costs the lit window,
not the frame: the frame's size does not move with it, so the brightness
slider still does not resize the buffer.

## The lit window, and the order of the groups

The window - how long the row is lit while a plane's bits are shown - is
**inside the row's words**, not after them: the row is lit while its own data
is clocked in, which is how the old driver lights it.  The latch then puts the
new plane's data in the row, and the next plane's window shows it.

The groups are **row-major**: a row's six planes are clocked out one after the
other, and the address sweeps the rows once a frame.  That matters twice:

* **The brightness.**  A row is lit while its own data is clocked in, so the
  row's slot is the six groups of its own planes.  Spread out over the frame
  instead - plane by plane - the same row is lit for a fiftieth of the time
  and the panel looks dark.  Row-major, a row at full brightness is lit for
  about 30% of its slot with the smooth setting below, and about 44% with the
  coarsest.
* **The address.**  It returns to row 0 once a frame instead of six times,
  and the row the address names on the way is the one a panel is most likely
  to show as a ghost.

How long a plane lights the row is the **transition bit**'s business, the old
driver's `lsbMsbTransitionBit`: every plane lights the row for the whole
window, and the low planes are scaled down.  At zero every plane lights the
row for the whole window, which is the brightest - and the coarsest, because
a pixel's brightness is then the number of its planes that are on and the
picture is posterised.  Deep enough (five, the default) every plane carries
its own binary weight, the picture is smooth, and the panel is a third as
bright.  It is a setting ("HUB75 transition bit").

**The frame's very first group gets no window.**  It is the odd one out: the
row it lights still holds what the frame before it latched, so its window
would show the picture as it was - a faint line at the first row of each
half, and a ghost of the old picture wherever the picture steps.  Giving it
no window costs that row one plane of its brightness, a sixty-fourth, which
nobody can see.

## The clock edge

The address, the latch and the enable all ride the data bus, so they all
change with the data.  The data therefore has to change on the edge *opposite*
the one the panel's chips sample on, or the address, the latch and the enable
are metastable at the sampling edge - which is what a bright line and a
scrambled row are made of.

PARLIO shifts the data out on the edge it is told to, so `shift_edge` is the
opposite of the panel's sampling edge: `PARLIO_SHIFT_EDGE_NEG` for a panel
that samples on the rising edge, which is what Espressif's own HUB75 example
uses.  The LCD_CAM's i80 bus puts the sampling edge in the middle of the
pixel clock, so it has half a clock of margin either way.

## The frame's end, and the row that holds the address

The frame ends where the last group ends: the row the bus rests on holds its
own picture, and the enable is off, so the bus idles in the dark.

There is deliberately **no** group of black words at the end of the frame, and
no spare words after it.  They would hold the address they carry for longer
than any other address is held - the address that names a row is on the bus
for one group, and the black group would make it two - and a panel whose row
select is not happy with the address sitting still shows that row as a faint
ghost.  The old driver has no such group either: every address is held for
exactly one row's words.

Two things can still go wrong at the frame's end, and both are the last
words:

* **The peripheral drops the words still in its FIFO** when the next
  transaction starts and resets it.  The frame's last latch is therefore not
  in the last words, but well before them: the group's own tail follows it.
* **The frame is written into cached memory** and the peripheral's DMA reads
  the memory, not the cache.  The LCD_CAM's driver flushes the buffer once per
  transaction; PARLIO loops the same buffer and never flushes it again, so
  the bus has to (`hub75::syncFrame`).  Without it the panel shows the frame
  as it was when the loop started, with the cache evicting the dirty lines
  under it: a picture that changes at random.

## The files, and where they come from

| This file | MoonLight's file | What changed |
|---|---|---|
| `Hub75Bus.h` | `src/platform/Hub75Bus.h` | The namespace only: MoonLight's `mm` is `hub75` here, plus `Hub75Geometry::addressLeadsData` (see below). |
| `Hub75Encode.h` | `src/platform/Hub75Encode.h` | The namespace only, plus the leading-address branch. |
| `Hub75Panel.h` / `Hub75Panel.cpp` | `src/platform/esp32/platform_esp32_hub75.cpp` | The namespace, the naming of the API (`init`, `start`, `buffer`, `deinit`), MoonLight's `platform::` helpers replaced by the plain ESP-IDF ones, and the pin bookkeeping moved up into the WLED bus. |

The namespace rename is the only thing to undo when a change goes back to
MoonLight: `hub75::` becomes `mm::`, and the `hub75::` prefix in the driver
becomes `mm::platform::`.

## What the pieces do

* **`Hub75Bus.h`** — the bus contract: which bit of the 16-bit bus word
  carries which panel line, and the geometry (`Hub75Geometry`) that sizes one
  frame: the panel's width and height, its scan rate, its bit depth and how
  long each plane is lit.
* **`Hub75Encode.h`** — the encoder.  It turns one RGB picture into the bit
  planes the panel's peripheral clocks out: a plane per bit, a row address
  that lags the data by one row, the latch riding the last word of a row, and
  the brightness carried by how long each plane is lit rather than by the
  values.
* **`Hub75Panel.cpp`** — the peripheral half.  Two backends:
  * **LCD_CAM** — the chip's i80 bus, sixteen bits wide, driven by the
    peripheral's own DMA.  A refill task queues the frame again as each scan
    completes, so the panel is scanned forever.
  * **PARLIO** — the parallel IO transmitter (the ESP32-P4 and the S31 have
    one; the S3 does not).  It loops the frame on its own, so its callback
  only counts the scans.

## Why the panel is a different kind of output

A strand latches a frame and holds it.  A panel lights only while it is
clocked, so there is no "show" call per frame: the peripheral scans one
buffer forever, and the bus writes the next frame into it between scans.
The frame therefore has to live in memory the peripheral's DMA can read: on
the chips with a PPA — the P4, the P4 rev 3, the S31 — that is the 16-pin,
DMA-capable PSRAM, and internal RAM is far too small for a display's pixels.
(The general notes about Espressif boards do not hold for those chips; the
rule here follows the chip and the IDF.)

**And there are two frames, not one.**  The encoder writes a frame in a few
milliseconds and the panel scans one in well under one, so the scan laps the
write: with a single buffer the panel holds two pictures at once — the rows
the writer has reached and the rows it has not, the boundary walking up the
panel as the write goes on.  A picture that changes completely between frames
then shows most of the frame *before* it, which is what "blown out" and
"lines" turned out to be.

So the encoder writes the frame the panel is **not** scanning, and the panel
picks the finished one up at its next frame boundary: the picture on the panel
is always a whole one, and it lags by the length of one encode.

That swap needs a backend that re-arms per scan.  The LCD_CAM's refill task
does, and it chooses the finished frame as it re-arms.  The PARLIO loops one
payload and cannot swap — it keeps the single frame, and the mixture it
cannot avoid.

## The WLED side of it

The bus itself (`BusHub75`, in `../bus_manager.cpp`) is WLED's: it holds the
picture the way WLED's 2D matrix does, so the effects, the segments and the
LED map work exactly as they do for a strip.  The LED count is the panel's
width times its height, and the picture fills it row by row.

The fourteen lines are in ribbon order - `R1, G1, B1, R2, G2, B2, A, B, C,
D, E, CLK, LAT, OE` - and the settings page names them one by one.

The brightness is the panel's lit time, so it does not scale the values: the
picture is held as it was drawn, and `getPixelColorRestored()` returns it
unchanged.

With `WLEDMM_REMAP_AT_OUTPUT` (the P4's build) the LED map is applied here,
at the output, and not in the renderer: the map is inverted, so it is indexed
by the panel's pixel and holds the matrix position the pixel takes its
colour from.
