// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// One-bar fill generator.
// A persona-driven
// fill from the style's fill_rules, with a power profile and
// the persona's preferred rudiment shaping the rhythm.

#include "dp_compose/rng.hpp"
#include "dp_model/bar.hpp"
#include "dp_model/def.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace dp
{

// FillPowerProfile, TomDirection, FillType, StopMode, HihatFoot and FillDials
// now live in dp_model/def.hpp (pure data owned by the drummer); they are in
// scope here via that include.

/**
 * Add pedal-hat chicks on the left foot (fill, and the lead hand once
 * the hand has left the hi-hat).
 * @param events the bar (appended to).
 * @param foot the pattern; Off adds nothing.
 * @param ticks the bar's grid length.
 * @param style the bar's style (its meter and grouping: the foot counts the
 *        beats in x/4, the groups in x/8 and x/16).
 * @param velBase the hand's velocity; a chick plays at about half of it.
 */
void applyHihatFoot (std::vector<Event>& events, HihatFoot foot, std::uint16_t ticks, const StyleDef& style,
                     float velBase);

// Velocity delta (0..127 units) for `profile` at `progress` (0..1) and grid step.
float profileGain (FillPowerProfile profile, float progress, std::uint16_t step) noexcept;

// A fill and where it starts. A fill shorter than the bar (Length, manual
//) starts at startTick: the groove plays the beats before it.
struct ComposedFill
{
    std::vector<Event> events;
    std::uint16_t startTick{ 0 }; // 0 = the fill covers the whole bar
    // The crash the fill resolves on: tick 0 of the NEXT bar (the caller lands it there).
    std::optional<Event> landing;
    // The open-hat lead-in was drawn: the caller opens the groove's hi-hat before the fill (a
    // whole-bar fill carries its own open hat).
    bool openHatLead{ false };
};

/**
 * Compose a one-bar fill, deterministic from `seed`, with a power profile
 * and the fine dials.
 * @return the fill's events and its start tick.
 */
ComposedFill composeFill (const StyleDef&, const PersonaDef&, float power, std::uint64_t seed, FillPowerProfile,
                          const FillDials&);

} // namespace dp
