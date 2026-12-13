// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Intro builder:
// how a song opens. Pure -- no JUCE: the compose worker calls these on the
// Intro part's bars.
//   * a count-in on the first Intro bar, in the HOST meter (any meter);
//   * a crescendo snare roll on the last pulse of the Intro, into the song;
//   * a ride body (ride time, no backbeat) for the other Intro bars.

#include "dp_model/bar.hpp"
#include "dp_model/def.hpp"

#include <cstdint>
#include <optional>
#include <set>
#include <vector>

namespace dp
{

// An Intro's groove is at least this simplified (simplifyBar): no ghost, tom, ornament, open
// hat or 16th; the kicks and the eighths stay.
constexpr float kIntroSimplify = 0.5f;

// The pulses a drummer counts a bar in on.
struct CountInPulses
{
    std::uint16_t ticksPerBar{ 0 };
    std::vector<std::uint16_t> ticks; // one per pulse, ascending
};

/**
 * Count-in pulses of a meter on the style's grid: one per quarter in x/4, one
 * per dotted quarter in compound x/8 (6/8, 9/8, 12/8), one per beat group in an
 * asymmetric x/8 (7/8 = 2+2+3 by default, or `grouping`).
 * @param num numerator.
 * @param den denominator.
 * @param subdivision the style's grid (16 = 16ths of a whole note).
 * @param grouping the beat grouping for odd meters (nullptr = default).
 * @return the pulses, or nullopt when the meter has no grid at this subdivision.
 */
std::optional<CountInPulses> countInPulses (std::uint8_t num, std::uint8_t den, std::uint16_t subdivision,
                                            const std::vector<std::uint8_t>* grouping);

/**
 * The count-in bar: one stroke per pulse, nothing else.
 * @param pulses from countInPulses.
 * @param kind Sticks (clicked sticks) or Hihat (closed hi-hat); None = empty.
 * @param power 0..1, sets the (steady) level.
 * @return the events.
 */
std::vector<Event> countInEvents (const CountInPulses& pulses, CountIn kind, float power);

/**
 * Replace [fromTick, toTick) with a crescendo roll: one stroke per tick, hand
 * to hand, from soft to loud. Everything else in that window goes (the hands
 * are busy rolling).
 * @param events the bar (modified).
 * @param fromTick first tick of the roll.
 * @param toTick end of the roll (exclusive; the bar length for a pickup).
 * @param piece the rolled drum (the snare, or what the style has instead).
 * @param power 0..1, sets the peak.
 */
void addRollPickup (std::vector<Event>& events, std::uint16_t fromTick, std::uint16_t toTick, Piece piece, float power);

/**
 * The pickup a song plays: the drummer's, or a simpler one down its ladder (Roll -> Flam ->
 * Hit -> None, Toms -> OpenHat -> Hit -> None) when the song is simpler (Simplify from 25%,
 * 50%, 85%) or the drummer's fills are sparse (fill density under 0.6; none at 0).
 * @param chosen the drummer's (or the part's) pickup.
 * @param simplify 0..1.
 * @param fillDensity the fill dials' density (1 = the style's).
 * @return the pickup to play.
 */
IntroPickup introPickupFor (IntroPickup chosen, float simplify, float fillDensity) noexcept;

/**
 * Replace [fromTick, toTick) with an Intro pickup: the hands' strokes there go, the feet stay.
 * A gesture the kit cannot play falls back: Toms to the Roll, OpenHat and Flam to the Hit.
 * @param events the bar (modified).
 * @param pickup the gesture (None: untouched).
 * @param fromTick the last pulse.
 * @param toTick the bar's end.
 * @param capacity the voices it may use (the snare, else its stand-in, is the Roll's and the Hit's).
 * @param power 0..1, sets the level.
 */
void addPickup (std::vector<Event>& events, IntroPickup pickup, std::uint16_t fromTick, std::uint16_t toTick,
                const std::set<Piece>& capacity, float power);

/**
 * The ending a song plays: the drummer's, or a simpler one when the song is simpler (Big ->
 * Crash from Simplify 50%, every ending but the fade -> Hit from 90%) or the drummer's fills
 * are sparse (no Big ending under a fill density of 0.6).
 * @param chosen the drummer's (or the last part's) ending.
 * @param simplify 0..1.
 * @param fillDensity the fill dials' density.
 * @return the ending to play.
 */
Ending endingFor (Ending chosen, float simplify, float fillDensity) noexcept;

/**
 * Turn a groove bar into a ride intro: hats move to the ride and the snare
 * backbeat drops. A style without a ride keeps its hats (never a voice the
 * style lacks).
 * @param events the bar (modified).
 * @param capacity the style's voices (styleCapacity).
 */
void applyRideBody (std::vector<Event>& events, const std::set<Piece>& capacity);

} // namespace dp
