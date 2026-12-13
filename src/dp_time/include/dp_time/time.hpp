// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Timing primitives (L0). A TimeSignature + subdivision defines a bar's tick grid.
// PPQ is the MIDI resolution used only for .mid export.

#include <cstdint>
#include <optional>
#include <vector>

namespace dp
{

// Standard MIDI pulses-per-quarter-note for .mid export.
inline constexpr std::uint32_t kPPQ = 960;

// A musical time signature, e.g. 4/4, 7/8, 3/4.
struct TimeSignature
{
    std::uint8_t numerator{ 4 };
    std::uint8_t denominator{ 4 };

    // Build a valid signature: nonzero numerator, denominator a power of two in
    // 1..=64. Returns nullopt otherwise.
    static std::optional<TimeSignature> make (std::uint8_t num, std::uint8_t den) noexcept;

    // Ticks in one bar at `subdivision` (grid per whole note). nullopt if the
    // division is not exact. 4/4 at 16 => 16; 7/8 at 16 => 14.
    std::optional<std::uint16_t> ticksPerBar (std::uint16_t subdivision) const noexcept;

    // MIDI ticks (PPQ-based) in one bar: numerator * (4/den) * PPQ.
    std::optional<std::uint32_t> midiTicksPerBar() const noexcept;

    bool operator== (const TimeSignature& o) const noexcept
    { return numerator == o.numerator && denominator == o.denominator; }
};

// Tick index on a bar grid -> MIDI tick position within the bar (scaled to PPQ).
// nullopt if tick >= ticksPerBar or the grid is empty.
std::optional<std::uint32_t> tickToMidi (std::uint16_t tick, std::uint16_t ticksPerBar,
                                         std::uint32_t midiTicksPerBar) noexcept;

// A beat grouping for asymmetric signatures, e.g. 7/8 => [2,2,3].
struct BeatGrouping
{
    std::vector<std::uint8_t> groups;

    // The groups must sum to `numerator`.
    bool isValidFor (std::uint8_t numerator) const noexcept;

    // Tick indices where each group starts (accent positions for an odd meter).
    std::vector<std::uint16_t> accentTicks (std::uint16_t ticksPerBeat) const;
};

} // namespace dp
