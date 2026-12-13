// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Limb-centric playability resolver.
// After
// composition: at most one strike per limb per tick (higher priority wins),
// and co-tick survivors get distinct micro-offsets (>= 1ms) so no two note-ons
// are strictly simultaneous.

#include "dp_model/bar.hpp"

#include <vector>

namespace dp
{

inline constexpr float kMinSeparationMs = 1.0f;

/**
 * Whether two strokes come from the same player's limb. A drummer's limb is one
 * player; on Limb::Percussion each piece is its own player (the percussion
 * section), so a clave and a conga never take a stroke from each other.
 * @param a one stroke.
 * @param b another.
 * @return true when one limb would play both.
 */
inline bool sameLimb (const Event& a, const Event& b) noexcept
{ return a.limb == b.limb && (a.limb != Limb::Percussion || a.piece == b.piece); }

// A flam's grace note sits this far ahead of its main stroke (fixed, so a
// replay sounds identical). No flam timing is modelled.
inline constexpr float kFlamLeadMs = 25.0f;

// Grace notes (Articulation::Grace) are part of their main stroke, not a
// stroke of their own: they never clash with it and never take a co-tick
// offset. A grace whose main stroke was dropped is dropped too.
void resolvePlayability (std::vector<Event>& events);
std::size_t maxSimultaneous (const std::vector<Event>& events);

// Re-pin every grace note kFlamLeadMs ahead of its main stroke (same tick,
// piece and limb), and drop orphan graces. Call after ANY pass that changes
// micro-timing per event (feel, pocket, timing vary), so jitter never pulls
// a flam apart or swaps the grace behind its main stroke.
void anchorGraceNotes (std::vector<Event>& events);
std::size_t maxSimultaneous (const std::vector<Event>& events);

// Timing jitter (feel, timing vary) is per stroke; a limb's next stroke may
// come at most this much EARLIER, relative to the one before it, per grid tick
// between them. Without it two 16th kicks drawn late-then-early land ~55 ms
// apart at 180 BPM: a lurch no foot plays. Tempo-free (compose has no BPM):
// 15 ms keeps 16ths >= 68 ms apart up to 180 BPM.
inline constexpr float kMaxLimbSqueezeMsPerTick = 15.0f;

// Human speed: the closest two single strokes of one hand / one foot may come
// (dp_render --check holds every bar to it), and the rate a limb keeps up
// through a groove (a faster line drops to what it can sustain: limitToTempo).
inline constexpr float kMinHandGapMs = 50.0f, kMinFootGapMs = 60.0f;
inline constexpr float kSustainHandMs = 70.0f, kSustainFootMs = 75.0f;

/**
 * At a fast tempo, drop the single strokes a limb cannot sustain: per player,
 * the strokes are kept by importance (the tick's beat strength, then priority,
 * then velocity), each only when no kept stroke of that player is closer than
 * it can play -- so 16th hats become 8ths, the beats stay. Doubles, bounces,
 * rolls and grace notes rebound off the stick and stay. Below about 210 BPM on
 * a 16th grid nothing changes.
 * @param events one bar (modified).
 * @param msPerTick the bar's grid step in ms at its tempo; <= 0 = unknown, no change.
 * @param ticksPerBeat the bar's ticks per beat (for the beat strength).
 * @param nextBar the next bar as composed (its downbeat strokes outrank this
 *        bar's last ones, across the bar line); nullptr = none.
 * @param ticksPerBar this bar's grid length (where the next downbeat sits).
 */
void limitToTempo (std::vector<Event>& events, float msPerTick, std::uint16_t ticksPerBeat,
                   const std::vector<Event>* nextBar = nullptr, std::uint16_t ticksPerBar = 0);

/**
 * Bound the squeeze between consecutive strokes of each limb (graces exempt,
 * then re-pinned to their stroke). Only a stroke pulled too early moves, to
 * the limit; the first stroke of each limb keeps its feel, unless the previous
 * bar's last stroke on that limb bounds it across the bar line.
 * @param events one bar (modified).
 * @param previousBar the bar before, UNLIMITED (so a bar depends only on its
 *        own and its neighbour's composition, whatever window composed it);
 *        nullptr = none.
 * @param previousTicksPerBar the previous bar's grid length.
 * @param msPerTick the grid step in ms at the bar's tempo; when known (> 0) the
 *        squeeze also never brings two strokes of a limb under human speed
 *        (kMinHandGapMs / kMinFootGapMs).
 */
void limitLimbJitter (std::vector<Event>& events, const std::vector<Event>* previousBar = nullptr,
                      std::uint16_t previousTicksPerBar = 0, float msPerTick = 0.0f);

/**
 * Drop the single strokes that land closer than human speed (kMinHandGapMs / kMinFootGapMs)
 * to a more important stroke of the same player, in real time (tick and micro-timing): after a
 * swing moved the off-beats, the cells next to them may come too close at a fast tempo.
 * Importance as limitToTempo (the tick's weight, then priority, then velocity).
 * @param events one bar (modified).
 * @param msPerTick the grid step at the tempo; <= 0 = unknown, no change.
 * @param ticksPerBeat the bar's ticks per beat (for the beat strength).
 * @param nextBar the next bar's strokes, or nullptr: across the bar line they win (a stroke of
 *                this bar too close to one of them on the same limb gives way).
 * @param ticksPerBar this bar's ticks (where the next bar starts); used with nextBar.
 */
void keepHumanGaps (std::vector<Event>& events, float msPerTick, std::uint16_t ticksPerBeat,
                    const std::vector<Event>* nextBar = nullptr, std::uint16_t ticksPerBar = 0);

} // namespace dp
