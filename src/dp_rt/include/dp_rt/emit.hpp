// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Block scheduler for the audio thread: turns pre-composed bars into
// sample-accurate hits for ONE host block, honouring each event's
// microTimingMs (feel, pocket, flams, Timing knob). Pure, header-only,
// allocation-free and JUCE-free so it is unit-tested directly.
//
// Determinism contract: an event's play time is a pure function of its bar,
// tick, micro-timing and the tempo -- never of the host block size. Each event
// is emitted in exactly one block: the one whose [ppqStart, ppqEnd) contains
// its play time. Replaying the same song gives the same output at sample
// precision.

#include "dp_model/bar.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dp
{

// Hard bound on any micro-timing offset at output. It also sizes the lookahead
// window, so an event can never be skipped by the scheduler. 150 ms covers the
// worst stack: shuffle (~83) + pocket (50) + Timing knob (20).
inline constexpr float kMaxMicroMs = 150.0f;

struct BlockWindow
{
    double ppqStart{ 0.0 };          // host position at sample 0 of the block
    double ppqEnd{ 0.0 };            // exclusive
    double samplesPerQuarter{ 0.0 };
    double msPerQuarter{ 0.0 };      // 60000 / bpm
    double ticksPerQuarter{ 0.0 };   // grid ticks per quarter note
    std::uint16_t ticksPerBar{ 0 };
    std::int64_t barOffset{ 0 };     // trigger jump, added to the host bar
    int numSamples{ 0 };
    // false after a start / locate / loop wrap: the previous block did not end
    // where this one starts. Then hits whose GRID tick is in this block but
    // whose micro-timing pulls them before it play at sample 0 (never lost),
    // and hits from grid ticks before the jump are not played at all.
    bool continuous{ true };
};

/**
 * Emit every hit whose play time falls in this block.
 *
 * @param w        the block window (see BlockWindow)
 * @param barAt    callable (std::uint64_t absBar) -> const Bar* (nullptr = not cached)
 * @param emit     callable (const Event&, int sampleOffset) called once per hit
 */
template <class BarAt, class Emit> void forEachHitInBlock (const BlockWindow& w, BarAt&& barAt, Emit&& emit) noexcept
{
    if (w.ticksPerBar == 0 || w.ticksPerQuarter <= 0.0 || w.msPerQuarter <= 0.0 || w.samplesPerQuarter <= 0.0
        || w.numSamples <= 0 || w.ppqEnd <= w.ppqStart)
        return;

    const double windowQ = (double) kMaxMicroMs / w.msPerQuarter;
    const auto firstGrid = (std::int64_t) std::ceil ((w.ppqStart - windowQ) * w.ticksPerQuarter);
    const auto lastGrid = (std::int64_t) std::floor ((w.ppqEnd + windowQ) * w.ticksPerQuarter);

    for (std::int64_t gt = std::max<std::int64_t> (0, firstGrid); gt <= lastGrid; ++gt)
    {
        const double gridPpq = (double) gt / w.ticksPerQuarter;
        // Across a discontinuity, grid ticks before the block belong to the old
        // position: never play them.
        if (! w.continuous && gridPpq < w.ppqStart) continue;

        const std::int64_t bar = gt / w.ticksPerBar + w.barOffset;
        if (bar < 0) continue;
        const Bar* b = barAt ((std::uint64_t) bar);
        if (b == nullptr) continue;
        const auto tickInBar = (std::uint16_t) (gt % w.ticksPerBar);

        auto visit = [&] (const Event& ev) {
            if (ev.tick != tickInBar) return;
            const double ms = std::clamp ((double) ev.microTimingMs, -(double) kMaxMicroMs, (double) kMaxMicroMs);
            double t = gridPpq + ms / w.msPerQuarter;
            if (t < w.ppqStart)
            {
                if (w.continuous) return;   // already played by the previous block
                t = w.ppqStart;             // jump: pulled-ahead hit plays at sample 0
            }
            if (t >= w.ppqEnd) return;      // a later block plays it
            const int s = (int) std::llround ((t - w.ppqStart) * w.samplesPerQuarter);
            emit (ev, std::clamp (s, 0, w.numSamples - 1));
        };
        for (const auto& ev : b->groove) visit (ev);
        for (const auto& ev : b->locked) visit (ev); // user bar edits
    }
}

/**
 * .mid export: absolute MIDI tick of an event, by the SAME rule as playback
 * (grid position + micro-timing clamped to kMaxMicroMs). Never negative: a hit
 * pulled ahead of the song start lands on tick 0, as playback plays it at the
 * first sample.
 *
 * @param ev              the event
 * @param barIndex        absolute bar of the event (export-relative)
 * @param ticksPerBar     grid ticks per bar
 * @param midiTicksPerBar MIDI ticks per bar at `ppq`
 * @param ppq             MIDI ticks per quarter note
 * @param msPerQuarter    60000 / bpm
 * @return the MIDI tick
 */
/**
 * Like midiTickOf, for a bar placed by its own start tick (a song whose bars
 * differ in meter: ExportTimeline gives each bar's start and lengths).
 * @param barStartTick MIDI tick the event's bar starts at.
 * @return the MIDI tick.
 */
inline std::uint32_t midiTickAt (const Event& ev, std::uint64_t barStartTick, std::uint16_t ticksPerBar,
                                 std::uint32_t midiTicksPerBar, std::uint32_t ppq, double msPerQuarter) noexcept
{
    const std::uint16_t tpb = ticksPerBar > 0 ? ticksPerBar : 1;
    const auto grid = (std::int64_t) barStartTick + (std::int64_t) ev.tick * midiTicksPerBar / tpb;
    const double ms = std::clamp ((double) ev.microTimingMs, -(double) kMaxMicroMs, (double) kMaxMicroMs);
    const auto off = msPerQuarter > 0.0 ? (std::int64_t) std::llround (ms * ppq / msPerQuarter) : 0;
    return (std::uint32_t) std::max<std::int64_t> (0, grid + off);
}

inline std::uint32_t midiTickOf (const Event& ev, std::uint64_t barIndex, std::uint16_t ticksPerBar,
                                 std::uint32_t midiTicksPerBar, std::uint32_t ppq, double msPerQuarter) noexcept
{ return midiTickAt (ev, barIndex * midiTicksPerBar, ticksPerBar, midiTicksPerBar, ppq, msPerQuarter); }


} // namespace dp
