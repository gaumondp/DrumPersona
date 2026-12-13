// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The off-line views of a song (.mid export, analysis JSON) laid out on the
// song's real timeline: each bar in ITS meter and tempo, from the learned
// TimeMap -- so a song with tempo / meter changes exports as it played. With
// nothing learned (the transport never ran) every bar takes the defaults.

#include "dp_engine/smf.hpp"
#include "dp_model/bar.hpp"
#include "dp_model/def.hpp"
#include "dp_time/time_map.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace dp
{

// One exported bar: where it starts and the grid / meter / tempo it plays in.
struct ExportBar
{
    std::uint32_t startTick{ 0 };     // MIDI tick of the bar start (export starts at 0)
    std::uint16_t ticksPerBar{ 16 };  // playback's grid ticks in this bar
    std::uint32_t midiTicksPerBar{ 0 };
    std::uint8_t num{ 4 }, den{ 4 };
    double bpm{ 120.0 };              // the tempo at the bar start
    double msPerQuarter{ 500.0 };
};

struct ExportTimeline
{
    std::vector<ExportBar> bars; // bars[i] == song bar (firstBar + i)
    SmfTimeline smf;             // every tempo + meter change, at MIDI ticks
};

/**
 * Lay bars [firstBar, lastBar) on the song's timeline.
 * @param map the learned map (nullptr or empty = defaults throughout).
 * @param style the global style (its subdivision sets playback's grid).
 * @param firstBar, lastBar the exported range.
 * @param defNum, defDen the meter for a bar the map does not know.
 * @param defBpm the tempo where the map knows none.
 * @param ppq the MIDI division.
 * @return the bars and the SMF timeline.
 */
ExportTimeline exportTimeline (const TimeMap* map, const StyleDef& style, std::uint64_t firstBar, std::uint64_t lastBar,
                               std::uint8_t defNum, std::uint8_t defDen, double defBpm, std::uint32_t ppq);

/** The notes and controller changes of a .mid, before writeSmfTimed. */
struct MidiStream
{
    std::vector<NoteEvent> notes;
    std::vector<CcEvent> ccs;
};

/** A MIDI channel per piece, 1..16; 0: the bridge's (an output layout's channel). */
using PieceChannels = std::array<std::uint8_t, static_cast<std::size_t> (kNumPieces)>;

/**
 * What a .mid holds, as playback sends it: every groove and locked note of
 * each bar through the kit (a piece it lacks is not sent) and the bridge, on
 * the bar's place in the timeline, and a hat's openness CC with it when the
 * bridge sends one. The plug-in's export and dp_render --mid share it.
 * @param bars bars[i] is the timeline's bar i.
 * @param tl the timeline (exportTimeline, the same range).
 * @param kit the kit.
 * @param bridge the MIDI map.
 * @param channels each piece's channel when its output has one (nullptr: the bridge's for all).
 * @return the stream.
 */
MidiStream midiStream (const std::vector<Bar>& bars, const ExportTimeline& tl, const KitDef& kit,
                       const BridgeDef& bridge, const PieceChannels* channels = nullptr);

} // namespace dp
