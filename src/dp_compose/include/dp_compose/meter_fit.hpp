// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Any style in any meter. A style is written in one meter; when the host plays
// another, its lanes are re-laid on the host's bar by the ROLE of each tick:
// which group of the bar it is in (the first group, an odd one, an even one),
// where it sits in its group (first, second, third pulse) and where inside the
// pulse (its subdivision). What a lane does on a role in its own meter, it does
// on that role in the new one: a 4/4 rock beat in 9/8 (3+3+3) keeps its kick on
// the first group, its snare on the second, its 8th hats; a 7/8 groove in 11/8
// keeps its closing group of three. Pure, no JUCE.

#include "dp_model/def.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace dp
{

// The meters DrumPersona composes in: x/2 and x/4 up to 16 beats, x/8 and x/16
// up to 32 (the host's meter, bar by bar).
inline constexpr int kMaxMeterNumerator = 32;

/**
 * @param num the numerator.
 * @param den the denominator.
 * @return whether DrumPersona composes in num/den.
 */
constexpr bool meterIsSupported (std::uint8_t num, std::uint8_t den) noexcept
{
    if (num == 0) return false;
    if (den == 2 || den == 4) return num <= 16;
    if (den == 8 || den == 16) return num <= kMaxMeterNumerator;
    return false;
}

/**
 * How a bar of num/den is grouped. x/8 and x/16 group their pulses: the style's
 * own grouping when it sums to num; else threes for a compound meter (6, 9, 12,
 * 15... = 3+3...), twos with a closing three for the others (7 = 2+2+3), a lone
 * group up to three. x/4 and x/2 group their beats only when odd (5/4 = 2+3,
 * 7/4 = 2+2+3); a plain x/4 has none (each beat its own).
 * @param num the numerator.
 * @param den the denominator.
 * @param styleGrouping the style's grouping, or nullptr.
 * @return the group sizes (summing to num), or empty for none.
 */
std::vector<std::uint8_t> meterGrouping (std::uint8_t num, std::uint8_t den,
                                         const std::vector<std::uint8_t>* styleGrouping);

/**
 * The style re-laid on num/den: same voices, velocities and fills, each lane's
 * weights (and its variants, velocity profile and tick mask) placed by role on
 * the new bar, on playback's grid for that meter. In the style's own meter it
 * is returned unchanged.
 * @param style the style.
 * @param num the host numerator.
 * @param den the host denominator.
 * @return the fitted style (timeSignature = num/den), or nullopt for a meter
 *         outside meterIsSupported or a style whose grid has no whole pulse.
 */
std::optional<StyleDef> fitStyleToMeter (const StyleDef& style, std::uint8_t num, std::uint8_t den);

} // namespace dp
