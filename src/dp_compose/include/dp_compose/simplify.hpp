// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Simplify: the drummer plays fewer and fewer notes, down to the essentials. It only takes
// notes away, so a bar at a higher Simplify holds a subset of the bar at a lower one, each
// note at its own velocity: how hard the drummer hits stays with Power.

#include "dp_model/bar.hpp"

#include <cstdint>
#include <vector>

namespace dp
{

/**
 * Take the dispensable notes out of a bar, the least needed first. The essentials stay at
 * any value: the kick on the first beat, the snare (not a ghost) on the beats, the hi-hat or
 * ride on the beats, a crash on the first beat. Then come, in the order they go, the other
 * kicks on the beats and the timekeeper's eighths (from 50%), the off-beat kicks, sixteenths,
 * off-beat accents and open hats (from 25%), and the ghosts, toms, percussions and other
 * cymbals (from 0%). Each note has its own threshold in its band, drawn from the bar's seed,
 * so the notes leave one by one. A percussionist keeps its strokes on the beats.
 * @param events the bar (modified: notes removed, none changed).
 * @param pulses the beats the bar is felt in, ascending ticks: its quarters in x/4, its dotted
 *        quarters in 6/8, its groups in 7/8 (countInPulses); empty: only the first tick.
 * @param eighth ticks of an eighth (0: none off the pulses).
 * @param simplify 0 (as composed) .. 1 (the essentials only).
 * @param seed the bar's seed.
 * @param percussionist true for a percussion bar: its pieces are the pulse.
 */
void simplifyBar (std::vector<Event>& events, const std::vector<std::uint16_t>& pulses, std::uint16_t eighth,
                  float simplify, std::uint64_t seed, bool percussionist);

} // namespace dp
