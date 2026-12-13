// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The song's meter and tempo map, LEARNED while the host plays.
//
// No plugin format hands over the whole map: each block only carries the
// current position. VST3 gives the bar start (ProcessContext::barPositionMusic)
// but no bar number; CLAP gives both (clap_event_transport::bar_start and
// bar_number, "bar at song pos 0 has the number 0"). So the map is built from
// what the host reports as it plays: exact at once under CLAP; under VST3 the
// bar number is counted from the meter spans seen so far, exact once the song
// has played through its meter changes.
//
// Realtime contract: fixed capacity, nothing allocated after construction. ONE
// writer (the audio thread) appends; any thread reads. An entry never changes
// once its count is published (release / acquire), so a reader sees whole
// entries only. A later observation that disagrees (the user moved a meter
// change, CLAP corrects a counted bar) is appended, and the latest entry wins.

#include "dp_time/time.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace dp
{

// A meter from `bar` on; that bar starts at host quarter-note `ppq`.
struct MeterSpan
{
    std::int64_t bar{ 0 };
    double ppq{ 0.0 };
    std::uint8_t num{ 4 }, den{ 4 };

    /** @return quarter notes per bar (7/8 = 3.5). */
    double quartersPerBar() const noexcept { return den > 0 ? num * 4.0 / den : 4.0; }
};

// A tempo from host quarter-note `ppq` on.
struct TempoPoint
{
    double ppq{ 0.0 };
    double bpm{ 120.0 };
};

class TimeMap
{
public:
    static constexpr std::size_t kMaxMeters = 512;
    static constexpr std::size_t kMaxTempos = 4096; // a ramp records one point per changed block

    TimeMap() = default;
    TimeMap (const TimeMap&) = delete;
    TimeMap& operator= (const TimeMap&) = delete;

    /**
     * Learn from one block (audio thread only, wait-free, no allocation).
     * @param barStartPpq host quarter-note of the current bar's start.
     * @param hostBar the host's bar number when it sends one (CLAP), else nullopt (VST3).
     * @param num, den the host meter.
     * @param ppq the block's start position (quarter notes).
     * @param bpm the block's tempo.
     * @param blockQuarters the block's length in quarter notes (a tempo heard
     *        within one block of a bar start is placed on that bar start).
     * @return the bar the block starts in.
     */
    std::int64_t observe (double barStartPpq, std::optional<std::int64_t> hostBar, std::uint8_t num, std::uint8_t den,
                          double ppq, double bpm, double blockQuarters) noexcept;

    /**
     * The meter of `bar`, if learned (any thread).
     * @param bar a bar index.
     * @return the meter, or nullopt before the first span (the caller's default).
     */
    std::optional<TimeSignature> meterOfBar (std::int64_t bar) const noexcept;

    /**
     * Where `bar` starts, in host quarter notes (any thread): from the span it
     * lies in, counting that span's meter forward.
     * @param bar a bar index.
     * @return the position, or nullopt before the first span.
     */
    std::optional<double> ppqOfBar (std::int64_t bar) const noexcept;

    /**
     * The tempo heard at host position `ppq` (any thread).
     * @param ppq a position in quarter notes.
     * @return the BPM, or nullopt before the first tempo point.
     */
    std::optional<double> bpmAt (double ppq) const noexcept;

    /** @return the learned meter spans, sorted by bar, latest entry winning (any thread). */
    std::vector<MeterSpan> meters() const;
    /** @return the learned tempo points, sorted by position, latest entry winning (any thread). */
    std::vector<TempoPoint> tempos() const;
    /** @return a number that grows when the METER map learns (any thread); tempo
        points do not count -- they change no composed bar. */
    std::size_t meterVersion() const noexcept;

private:
    // The span covering host position `ppq` (greatest ppq <= it, latest wins).
    const MeterSpan* spanAtPpq (double ppq, std::size_t count) const noexcept;
    const TempoPoint* tempoAtPpq (double ppq, std::size_t count) const noexcept;

    std::array<MeterSpan, kMaxMeters> meters_{};
    std::array<TempoPoint, kMaxTempos> tempos_{};
    std::atomic<std::size_t> meterCount_{ 0 };
    std::atomic<std::size_t> tempoCount_{ 0 };
};

} // namespace dp
