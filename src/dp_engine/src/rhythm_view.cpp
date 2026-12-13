// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_engine/rhythm_view.hpp"

#include "dp_compose/compose.hpp"
#include "dp_compose/meter_fit.hpp"

#include <algorithm>
#include <set>

namespace dp
{

int padResolution (const std::vector<std::uint16_t>& ticks, int ticksPerBeat)
{
    if (ticksPerBeat <= 0) return 0;
    for (int r = 1; r < ticksPerBeat; ++r)
        if (std::all_of (ticks.begin(), ticks.end(), [&] (std::uint16_t t) { return (t * r) % ticksPerBeat == 0; }))
            return r;
    return ticksPerBeat;
}

BarView buildBarView (const Bar& bar, std::uint8_t sigNum, std::uint8_t sigDen, std::uint16_t ticksPerBar,
                      const std::vector<std::uint8_t>* styleGrouping, const std::vector<Piece>& pads)
{
    BarView v;
    v.beats = sigNum;
    v.groupStart.assign (sigNum, false);
    // The groups playback lays the style on (meter_fit), so the corners match what is heard.
    std::size_t at = 0;
    for (const auto g : meterGrouping (sigNum, sigDen, styleGrouping))
    {
        if (at < v.groupStart.size()) v.groupStart[at] = true;
        at += g;
    }
    const int ticksPerBeat = (ticksPerBar > 0 && sigNum > 0 && ticksPerBar % sigNum == 0) ? ticksPerBar / sigNum : 0;
    for (const Piece piece : pads)
    {
        PadView pad;
        pad.piece = piece;
        std::vector<std::uint16_t> ticks;
        for (const auto* events : { &bar.groove, &bar.locked })
            for (const auto& e : *events)
                if (e.piece == piece) ticks.push_back (e.tick);
        std::sort (ticks.begin(), ticks.end());
        for (const auto t : ticks)
            if (ticksPerBar > 0) pad.beats.push_back ((float) t * sigNum / ticksPerBar);
        pad.resolution = padResolution (ticks, ticksPerBeat);
        v.pads.push_back (std::move (pad));
    }
    return v;
}

CardGrid fitCards (int count, int width, int height, int headerH, int gap, int minCardW, int defaultCols)
{
    if (count < 1 || width < 1) return {};
    const auto at = [&] (int cols) {
        CardGrid g;
        g.cols = cols;
        g.cardW = (width - gap * (cols + 1)) / cols;
        const int rows = (count + cols - 1) / cols;
        g.totalH = gap + rows * (g.cardW + headerH + gap);
        return g;
    };
    // The preferred row first, then more columns (smaller cards) until all fit.
    for (int cols = std::min (defaultCols, count); cols <= count; ++cols)
    {
        const auto g = at (cols);
        if (g.cardW < minCardW) break;
        if (g.totalH <= height) return g;
    }
    // None fits at a readable size: the most columns that are still readable, scrolling.
    CardGrid readable = at (1);
    for (int cols = 1; cols <= count; ++cols)
        if (at (cols).cardW >= minCardW) readable = at (cols);
    readable.scrolls = readable.totalH > height;
    return readable;
}

std::vector<Piece> visiblePads (const std::vector<StyleDef>& styles, const KitDef& kit, bool anyPartUsesSecondKickSnare,
                                bool anyPercussionist)
{
    std::set<Piece> capacity;
    for (const auto& s : styles) capacity.merge (gestureCapacity (s)); // what the drummer may play there
    if (anyPercussionist)
        for (int i = 0; i < kNumPieces; ++i)
            if (isPercussionistPiece ((Piece) i)) capacity.insert ((Piece) i);

    std::set<Piece> shown;
    for (const bool second : { false, true })
    {
        if (second && ! anyPartUsesSecondKickSnare) break;
        // One hit per piece on its own tick, through the same passes playback uses.
        std::vector<Event> events;
        std::uint16_t tick = 0;
        for (const Piece p : capacity)
        {
            Event e;
            e.tick = tick++;
            e.piece = p;
            e.limb = limbDefault (p);
            e.velocity = 90;
            events.push_back (e);
        }
        if (second) applySecondKickSnare (events, &kit);
        applyKitRouting (events, kit);
        for (const auto& e : events) shown.insert (e.piece);
    }
    std::vector<Piece> out;
    for (const auto& kp : kit.pieces)
        if (shown.count (kp.piece) && std::find (out.begin(), out.end(), kp.piece) == out.end())
            out.push_back (kp.piece);
    return out;
}

} // namespace dp
