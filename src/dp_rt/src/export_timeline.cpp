// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_rt/export_timeline.hpp"

#include "dp_compose/compose.hpp"
#include "dp_engine/bridge.hpp"
#include "dp_rt/emit.hpp"

#include <algorithm>
#include <cmath>

namespace dp
{

ExportTimeline exportTimeline (const TimeMap* map, const StyleDef& style, std::uint64_t firstBar, std::uint64_t lastBar,
                               std::uint8_t defNum, std::uint8_t defDen, double defBpm, std::uint32_t ppq)
{
    ExportTimeline out;
    if (lastBar <= firstBar) return out;
    // Host position of the first bar: tempo points are host positions.
    const double hostStart = (map ? map->ppqOfBar ((std::int64_t) firstBar) : std::nullopt)
                                 .value_or ((double) firstBar * defNum * 4.0 / std::max<std::uint8_t> (defDen, 1));
    double quartersIn = 0.0; // quarter notes from the export start
    std::uint32_t tick = 0;
    for (std::uint64_t b = firstBar; b < lastBar; ++b)
    {
        const auto m = map ? map->meterOfBar ((std::int64_t) b) : std::nullopt;
        ExportBar e;
        e.num = m ? m->numerator : defNum;
        e.den = m ? m->denominator : defDen;
        const auto ts = TimeSignature::make (e.num, e.den);
        e.ticksPerBar = ts ? ts->ticksPerBar (playbackSubdivision (style, e.num, e.den)).value_or (16) : 16;
        const double quarters = e.num * 4.0 / std::max<std::uint8_t> (e.den, 1);
        e.midiTicksPerBar = (std::uint32_t) std::llround (quarters * ppq);
        e.startTick = tick;
        e.bpm = (map ? map->bpmAt (hostStart + quartersIn) : std::nullopt).value_or (defBpm);
        e.msPerQuarter = 60000.0 / std::max (e.bpm, 1.0);
        if (out.bars.empty() || out.bars.back().num != e.num || out.bars.back().den != e.den)
            out.smf.meters.push_back ({ tick, e.num, e.den });
        out.bars.push_back (e);
        tick += e.midiTicksPerBar;
        quartersIn += quarters;
    }
    // Tempo: the one at the export start, then every learned change inside it.
    out.smf.tempos.push_back ({ 0, out.bars.front().bpm });
    if (map)
        for (const auto& t : map->tempos())
        {
            const double q = t.ppq - hostStart;
            if (q <= 1e-6 || q >= quartersIn - 1e-6) continue;
            const auto at = (std::uint32_t) std::llround (q * ppq);
            if (std::abs (t.bpm - out.smf.tempos.back().bpm) > 1e-3) out.smf.tempos.push_back ({ at, t.bpm });
        }
    return out;
}

} // namespace dp

namespace dp
{

MidiStream midiStream (const std::vector<Bar>& bars, const ExportTimeline& tl, const KitDef& kit,
                       const BridgeDef& bridge, const PieceChannels* channels)
{
    MidiStream out;
    const std::uint8_t mapCh = bridge.channel > 0 ? (std::uint8_t) (bridge.channel - 1) : 0;
    for (std::size_t i = 0; i < bars.size() && i < tl.bars.size(); ++i)
    {
        const auto& tb = tl.bars[i];
        const auto emit = [&] (const Event& ev) {
            const auto gm = kitNote (kit, ev.piece, ev.articulation);
            if (! gm) return;
            const int own = channels != nullptr ? (*channels)[static_cast<std::size_t> (ev.piece)] : 0;
            const std::uint8_t ch = own > 0 ? (std::uint8_t) (std::min (own, 16) - 1) : mapCh;
            const std::uint32_t at =
                midiTickAt (ev, tb.startTick, tb.ticksPerBar, tb.midiTicksPerBar, kPPQ, tb.msPerQuarter);
            NoteEvent ne;
            ne.tick = at;
            ne.channel = ch;
            ne.note = bridgeNote (bridge, *gm);
            ne.velocity = std::max<std::uint8_t> (1, ev.velocity);
            ne.duration = 1; // like playback's 1-sample note-off; a flam's grace never cuts its stroke
            out.notes.push_back (ne);
            if (bridge.hihatUseCc)
                if (const auto open = hatOpenness (ev.piece)) out.ccs.push_back ({ at, ch, bridge.hihatCc, *open });
        };
        for (const auto& ev : bars[i].groove) emit (ev);
        for (const auto& ev : bars[i].locked) emit (ev);
    }
    return out;
}

} // namespace dp
