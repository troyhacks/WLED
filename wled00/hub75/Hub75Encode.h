#pragma once

/*
    WLED-MM-P4 - HUB75 panel driver.

    The frame encoder: the RGB picture becomes bit planes of 16-bit bus words,
    one word per pixel clock (a slot).

    Ported from MoonLight (https://github.com/MoonModules/MoonLight), file
    src/platform/Hub75Encode.h, which is GPL-3.0 like WLED.  The namespace is
    MoonLight's "mm" renamed to "hub75"; see hub75/README.md.

    @author Ewowi (MoonLight)
    @license GNU GENERAL PUBLIC LICENSE Version 3
*/

#include "Hub75Bus.h"   // Hub75Layout, Hub75Geometry: the bus contract the encode builds

#include <cstddef>   // size_t
#include <cstdint>

namespace hub75 {

/// HUB75 encode: the frame the driver hands a port, as bit planes of 16-bit bus words, one word per pixel clock (a slot). A pure data transform on the bus contract (Hub75Bus.h).
///
/// @attribution mrcodetastic, hzeller, ESPHome
///
/// @technical
///
/// ## The wire layout
///
/// One encoded frame, outermost first:
///
///   for each bit plane p (0 = least significant)
///     for each scan row r
///       hold words, then one word per column x -> one bus word: the six color bits for
///                                     (x, r) and (x, r + rows), addressed to
///                                     the row in the latch; the last column's
///                                     word also latches row r, dark
///
/// Every word on the bus is a clock, so the latch rides the last column's word: a word of its own would shift one pixel more than the panel holds. The hold words lead the row's words only where the row is narrow (Hub75Bus.h, Hold words); a wider row's group is its columns exactly.
///
/// ## The address lags the data by one row
///
/// A panel lights where output-enable, the addressed row and the latched row meet, and the latch holds the row last strobed. So row r's words name row r - 1, the latch word moves the address to r in the dark, and row 0's words name the last row.
///
/// The lit window follows the data in the latch: row 0's words light the last row of the plane before, so they take that plane's window, and plane 0's take the top plane's, where the buffer wraps.
///
/// ## The address has to settle before the latch
///
/// The latch tells the panel which row the shifted data belongs to, and it reads
/// the address at the moment it strobes.  An address that moves on the latch
/// word has not settled by then: the panel's decode still carries the row it
/// was on, so the data lands a row out.
///
/// So the address moves a margin before the latch, not on it, and the enable is
/// off from that word on: the panel never sees the address move under a lit
/// row, which is what it shows as a bright line.  The margin is the old
/// driver's `latch_blanking`, four to eight words, and it is the same margin
/// that keeps the row change out of the picture (Hub75Bus.h, `blankWords`).
///
/// ## A leading address, and the window that has to follow the latch
///
/// A leading address (Hub75Bus.h, `addressLeadsData`) is the other convention: the row's words name the row itself, which is what a panel whose shift register belongs to the row needs, since the data has to arrive in the row it belongs to.
///
/// The lit window then cannot come before the latch, or the panel would show the row as it was a scan ago: the window follows the latch, in words of its own, and the group grows by the widest window. The tail is as long as the top plane's window at full brightness, so the frame's size does not move with the brightness slider.
///
/// The margin comes before the window rather than inside it: the latch has to
/// settle before the row lights, or the row shows what it held a moment ago.
///
/// ## The panel's rows may sit a step round
///
/// An address names the row the latch loads and the row the light shows.  On
/// some panels that row is not the one the address names but the one after
/// it, and the picture comes out a row out: every row's content on the row
/// below, wrapping inside each half.
///
/// The geometry carries the step (Hub75Bus.h, `addressOffset`) and the
/// encoder takes the address off it, so a row's data is addressed to the row
/// before it.  A panel that takes the address as it stands wants 0, and the
/// step belongs to the panel, not to the order: it moves the address on the
/// wire, so both orders are corrected by it.
///
/// ## The frame ends dark
///
/// The bus is idle between scans, and an idle bus carries no address and no colour. A panel that is still enabled while the bus idles lights whichever row the address names, which for an idle bus is row 0: a ghost at the top and in the middle of the picture. So the frame ends with a group that clocks black into row 0 and latches it, and the ghost, if the hardware shows one, shows black.
///
/// ## Brightness is time
///
/// A panel's chips only switch a column on or off, so plane p lights 2^p as long as plane 0 and brightness shortens every plane's window: plane p lights `2^p × brightness × (pass - 1) / (255 × 2^(bitDepth-1))` words of its pass, rounded. The hold words (Hub75Bus.h, Hold words) make the weights exact on a narrow row's stretched pass at full brightness.
///
/// The lowest plane rounds to zero below brightness `255 × 2^(bitDepth-2) / (pass - 1)`: a quarter for a 64-word row at 6 bits and a 256-word row at 8 bits (below 64 the picture is 7-bit), half for a stretched row, where the lowest plane is one word at full brightness.

namespace detail {

/// One body, compiled twice: with `kHold` false the hold words are the constant 0, a wide row's per-word loop.
template <bool kHold>
inline size_t hub75EncodeFrame(const uint8_t* rgb, uint8_t* out, const Hub75Geometry& geo) {
    // The default layout, a compile-time constant: every bit position below folds into an immediate.
    constexpr Hub75Layout lay{};
    const uint16_t rows = geo.scanRows();
    const uint16_t pairs = geo.rowsPerScan() / 2;   // color passes per address step
    const uint16_t pairSpan = geo.height / 2;       // upper row pairs with row + span
    // Only the first `addrBits` are read, so a 1/8 panel leaves D and E unread.
    constexpr uint8_t addr[5] = {lay.a, lay.b, lay.c, lay.d, lay.e};
    uint8_t addrBits = 3;                       // 1/8 scan
    if (geo.scanRate > 8) addrBits = 4;         // 1/16
    if (geo.scanRate > 16) addrBits = 5;        // 1/32

    // A row's address lines as one mask, built once per scan row rather than bit by bit on every word.
    // The panel's rows may sit a step round from its address (Hub75Bus.h, addressOffset), so
    // the address that names a row is the one before it: -1 for such a panel, 0 for the usual
    // one, where the address names the row itself.
    auto addrMask = [&](uint16_t row) {
        const int32_t a = (static_cast<int32_t>(row) + geo.addressOffset) & (rows - 1);
        uint16_t m = 0;
        for (uint8_t bit = 0; bit < addrBits; bit++)
            if ((a >> bit) & 1) m |= static_cast<uint16_t>(1u << addr[bit]);
        return m;
    };
    const size_t holdWords = kHold ? geo.holdWords() : 0;
    const size_t passWords = geo.rowWords() + holdWords;
    const bool leading = geo.addressLeadsData;
    // The blanking margin: the enable stays off for this many words around the
    // latch and around the move of the address (Hub75Bus.h, blankWords).  It is
    // what keeps the panel from showing the row change as a bright line, and it
    // is what lets the address settle before the latch strobes.
    const size_t blank = geo.blankWords;

    size_t w = 0;
    // One group: the words of one row of one plane.  Returns the words written.
    auto emitGroup = [&](uint16_t r, uint8_t plane, size_t w) -> size_t {
        // Depth < 8 keeps the HIGH bits: dropping those would dim every bright pixel.
        const uint8_t shift = static_cast<uint8_t>(8 - geo.bitDepth + plane);
        // The row in the LATCH while these words clock in.  When the address
        // leads the data it is the row being encoded; when it lags, it is the
        // previous one.
        const uint16_t latched = leading
            ? r
            : static_cast<uint16_t>((r + rows - 1) % rows);
        // The address of the row that is lit while these words clock in, and
        // the address the latch strobes: the row being encoded.  The two are
        // the same in the leading order and one row apart in the lagging one.
        const uint16_t litAddr = addrMask(latched);
        const uint16_t newAddr = addrMask(r);
        // The word the address moves on.  In the leading order it moves at the
        // group's first word and stays there.  In the lagging order it moves a
        // margin before the latch, so the decode has settled when the latch
        // strobes: an address that moves on the latch word itself leaves the
        // panel latching into the row it was on before.
        const size_t changeAt = leading ? 0 : (passWords > blank ? passWords - blank : 0);
        // The lit window's place inside the group: after the margin that lets
        // the address settle, and before the margin that keeps the enable off
        // around the latch and around the next address change - that margin is
        // what stops the panel showing the row change as a bright line.
        const size_t winStart = holdWords + blank;
        const size_t winEnd = leading
            ? (passWords > blank ? passWords - blank : 0)
            : (changeAt > blank ? changeAt - blank : 0);
        const size_t windowMax = (winEnd > winStart) ? (winEnd - winStart) : 0;
        // The window's length: the brightness slider's share of it, and the low
        // planes get a shorter one - the old driver's `lsbMsbTransitionBit`.
        // With the transition at zero every plane lights the row for the whole
        // window, which is the brightest and the coarsest: a pixel's brightness
        // is then the number of its planes that are on, and the picture is
        // posterised.  Deep enough, every plane carries its own binary weight
        // and the picture is smooth.
        // The window's length does **not** follow the brightness.  The core
        // already scales the colour by the segment's brightness on its way to
        // the bus (its `scaled_col`), so scaling the window as well would dim
        // the picture twice - and the effects that draw the framebuffer
        // themselves (the PPA ones) scale the colour once, so the two paths
        // would not even agree with each other.
        //
        // The brightness is the picture's, carried by its planes; the window
        // is the panel's.  At full brightness this changes nothing.
        const size_t active = windowMax;
        auto windowFor = [&](uint8_t p) {
            if (p < geo.transitionBit) {
                const size_t shift = geo.transitionBit - p;
                return static_cast<uint32_t>((active + (1u << (shift - 1))) >> shift);
            }
            return static_cast<uint32_t>(active);
        };
        // The window of this plane, and of the plane before it: the lagging
        // order's row 0 lights the row the last plane latched, so it takes
        // that plane's window.
        uint32_t litWords = (!leading && r == 0)
            ? windowFor(static_cast<uint8_t>((plane + geo.bitDepth - 1) % geo.bitDepth))
            : windowFor(plane);
        // The frame's very first group is the odd one out: the row it lights
        // still holds what the frame before it latched, so the window would
        // show the picture as it was.  It gets no window at all, which costs
        // the first row of each half one plane of its brightness - a
        // sixty-fourth - and nothing anybody can see.
        if (r == 0 && plane == 0) litWords = 0;

        // The hold words lead the pass: no data shifts in yet (color 0), the
        // address names the latched row, and the enable follows the window
        // like any other word.
        if constexpr (kHold) {
            for (size_t i = 0; i < holdWords; i++) {
                uint16_t word = litAddr;
                if (i >= winStart && i < winStart + litWords) word |= static_cast<uint16_t>(1u << lay.oe);
                // Little-endian, matching how the peripheral latches a 16-bit bus word.
                out[w++] = static_cast<uint8_t>(word & 0xFF);
                out[w++] = static_cast<uint8_t>((word >> 8) & 0xFF);
            }
        }
        for (uint16_t pair = 0; pair < pairs; pair++)
        for (uint16_t x = 0; x < geo.width; x++) {
            // Pair p of step r is row r + p*the scan rate, paired half a panel below.
            const uint16_t upRow = static_cast<uint16_t>(r + pair * geo.scanRate);
            const size_t up = (static_cast<size_t>(upRow) * geo.width + x) * 3;
            const size_t lo = (static_cast<size_t>(upRow + pairSpan) * geo.width + x) * 3;
            // The index counts from the pass start, hold words first.
            const size_t i = holdWords + static_cast<size_t>(pair) * geo.width + x;
            // The address moves on at changeAt, and the latch strobes the row
            // being encoded, in the dark.
            uint16_t word = (i >= changeAt) ? newAddr : litAddr;
            if ((rgb[up + 0] >> shift) & 1) word |= static_cast<uint16_t>(1u << lay.r1);
            if ((rgb[up + 1] >> shift) & 1) word |= static_cast<uint16_t>(1u << lay.g1);
            if ((rgb[up + 2] >> shift) & 1) word |= static_cast<uint16_t>(1u << lay.b1);
            if ((rgb[lo + 0] >> shift) & 1) word |= static_cast<uint16_t>(1u << lay.r2);
            if ((rgb[lo + 1] >> shift) & 1) word |= static_cast<uint16_t>(1u << lay.g2);
            if ((rgb[lo + 2] >> shift) & 1) word |= static_cast<uint16_t>(1u << lay.b2);
            // The enable is lit inside the window only; the latch rides the last
            // word, which is dark.
            if (i >= winStart && i < winStart + litWords) word |= static_cast<uint16_t>(1u << lay.oe);
            if (i == passWords - 1) word |= static_cast<uint16_t>(1u << lay.lat);
            // Little-endian, matching how the peripheral latches a 16-bit bus word.
            out[w++] = static_cast<uint8_t>(word & 0xFF);
            out[w++] = static_cast<uint8_t>((word >> 8) & 0xFF);
        }
        return w;
    };

    // The order of the groups: the rows outside and the planes inside, so a
    // row's six planes are clocked out one after the other - the old driver's
    // order.
    //
    // It matters twice over.  The brightness: a row is lit while its own data
    // is clocked in, so the row's slot is the six groups of its own planes,
    // and a row at full brightness is lit for most of them.  Spread out over
    // the frame instead, the same row is lit for a fiftieth of the time and
    // the panel looks dark.  And the address: it returns to row 0 once a
    // frame instead of six times, and the row the address names on the way is
    // the one a panel is most likely to show as a ghost.
    for (uint16_t r = 0; r < rows; r++)
        for (uint8_t plane = 0; plane < geo.bitDepth; plane++)
            w = emitGroup(r, plane, w);
    // The frame ends where the last group ends: the row the bus rests on holds
    // its own picture, and the enable is off (the lit window leaves a word
    // dark at the end of the group), so the bus idles in the dark.
    //
    // There is deliberately **no** group of black words at the end of the
    // frame, and no spare words after it: they would hold the address they
    // carry for longer than any other address is held, and a panel whose row
    // select is not happy with the address sitting still shows the row that
    // holds the address as a faint ghost.  The old driver has no such group
    // either - every address is held for exactly one row's words - and its
    // picture has no ghost.
    return w;
}

}  // namespace detail

/// Encode one RGB frame into @xref{the-wire-layout|bit planes>, @xref{the-address-lags-the-data-by-one-row|the address a row late>, @xref{brightness-is-time|brightness as time>; bytes written, or 0 on a bad geometry: a dark frame beats half a frame.
inline size_t hub75Encode(const uint8_t* rgb, uint8_t* out, const Hub75Geometry& geo) {
    if (!rgb || !out) return 0;
    if (!geo.valid()) return 0;
    return geo.holdWords() ? detail::hub75EncodeFrame<true>(rgb, out, geo)
                           : detail::hub75EncodeFrame<false>(rgb, out, geo);
}

}  // namespace hub75
