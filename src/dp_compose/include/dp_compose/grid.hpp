// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Bar grid for simple, compound and asymmetric time signatures.
// A grid gives
// the tick count of a bar and the accent ticks (group starts for odd meters);
// the composer builds its per-tick loop from this, so no meter is hard-wired to
// 4/4. Used by the v1 "follow the DAW signature" path: if a style supports the
// host meter it composes on this grid, else the neutral fallback uses the
// accents.

#include "dp_time/time.hpp" // BeatGrouping, TimeSignature

#include <cstdint>
#include <optional>
#include <vector>

namespace dp
{

// A composition grid for one bar.
struct BarGrid
{
    std::uint16_t ticksPerBar{ 0 };
    std::uint16_t ticksPerBeat{ 0 };
    std::vector<std::uint16_t> accents;
};

// An asymmetric numerator is not naturally grouped in twos/threes at the beat
// level: 5, 7, 11, 13 ... These MUST declare a beat grouping.
bool isAsymmetric (std::uint8_t numerator) noexcept;

/**
 * The common grouping of an odd numerator when the host gives none: pairs then
 * a closing three (5 = 2+3, 7 = 2+2+3, 11 = 2+2+2+2+3).
 * @param numerator the bar's numerator.
 * @return the group sizes, summing to the numerator.
 */
std::vector<std::uint8_t> defaultGrouping (std::uint8_t numerator);

/**
 * The grouping a bar of `numerator` uses: `grouping` when it fits (its groups
 * sum to the numerator -- a 7/8 style's 2+2+3 cannot group a 4/4 host bar),
 * else defaultGrouping for an odd numerator, else none.
 * @param numerator the bar's (host) numerator.
 * @param grouping the style's grouping, or nullptr.
 * @return the groups to pass to barGrid, or nullopt for none.
 */
std::optional<std::vector<std::uint8_t>> groupingFor (std::uint8_t numerator,
                                                      const std::vector<std::uint8_t>* grouping);

// The metric strength of a tick (strong and weak beats, as in music theory):
// Strong on a beat, Medium on the middle of an even beat (the eighth between),
// Weak elsewhere (the other subdivisions).
enum class BeatStrength
{
    Strong,
    Medium,
    Weak
};

/**
 * @param tick a tick of the bar.
 * @param ticksPerBeat the grid's ticks per beat (0 = unknown).
 * @return its strength; Strong when the beat length is unknown.
 */
constexpr BeatStrength beatStrength (std::uint16_t tick, std::uint16_t ticksPerBeat) noexcept
{
    if (ticksPerBeat == 0 || tick % ticksPerBeat == 0) return BeatStrength::Strong;
    if (ticksPerBeat % 2 == 0 && tick % (ticksPerBeat / 2) == 0) return BeatStrength::Medium;
    return BeatStrength::Weak;
}

// Build the grid for a signature + subdivision, with an optional grouping
// (nullptr = none). Returns nullopt if the signature is invalid, the
// subdivision cannot represent it on an integer grid, or an asymmetric meter is
// missing a valid grouping.
std::optional<BarGrid> barGrid (std::uint8_t numerator, std::uint8_t denominator, std::uint16_t subdivision,
                                const std::vector<std::uint8_t>* grouping);

} // namespace dp
