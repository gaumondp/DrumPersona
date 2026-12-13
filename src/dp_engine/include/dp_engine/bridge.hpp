// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Kit -> Bridge MIDI pipeline (L3). The kit gives each
// active piece its internal GM note; the bridge maps that note to the target
// product note and sets the channel. Choke groups shorten an earlier note when
// a later same-group onset cuts it (NoteOff strategy).

#include "dp_model/bar.hpp"
#include "dp_model/def.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace dp
{

// A note-on with a duration (its note-off is duration ticks later). Absolute
// MIDI ticks. channel is 0-based (wire).
struct NoteEvent
{
    std::uint32_t tick{ 0 };
    std::uint8_t channel{ 0 };
    std::uint8_t note{ 0 };
    std::uint8_t velocity{ 0 };
    std::uint32_t duration{ 0 };
};

inline constexpr std::uint32_t kHitDurationTicks = 30;

// Internal GM note for a piece via the kit; nullopt if the kit lacks it.
std::optional<std::uint8_t> kitNote (const KitDef&, Piece);

// The note of a stroke: the pad's own note for a brush or mallet stroke it sounds apart, else the
// pad's note; nullopt if the kit lacks the piece. No allocation: the audio thread calls it.
std::optional<std::uint8_t> kitNote (const KitDef&, Piece, Articulation) noexcept;

// Internal GM note -> target note through the bridge (identity when absent).
std::uint8_t bridgeNote (const BridgeDef&, std::uint8_t gmNote);

// Continuous hi-hat openness value (0..127) for a hat piece, for CC control
// Hi-hat CC values: PedalHat 0, ClosedHat 32, HalfOpenHat 70, OpenHat 110; nullopt for non-hats.
std::optional<std::uint8_t> hatOpenness (Piece) noexcept;

// Render one bar's events into absolute-tick NoteEvents through kit+bridge,
// with choke groups resolved.
std::vector<NoteEvent> renderBar (const Bar&, const KitDef&, const BridgeDef&, std::uint32_t barStartTick,
                                  std::uint16_t ticksPerBar, std::uint32_t midiTicksPerBar);

} // namespace dp
