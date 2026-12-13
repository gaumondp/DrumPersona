// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// forEachHitInBlock: micro-timing reaches the output, and the result does not
// depend on the host block size (replaying a song gives the same hits).

#include "dp_rt/emit.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

using namespace dp;

namespace
{
constexpr double kSr = 48000.0, kBpm = 120.0;
constexpr double kSpq = 60.0 / kBpm * kSr;   // 24000 samples per quarter
constexpr std::uint16_t kTpb = 16;            // 4/4, 16th grid -> 4 ticks per quarter

Event ev (std::uint16_t tick, Piece p, float ms)
{
    Event e;
    e.tick = tick;
    e.piece = p;
    e.limb = Limb::LeftHand;
    e.velocity = 100;
    e.microTimingMs = ms;
    return e;
}

struct Hit
{
    long long sample;
    Piece piece;
};

// Play `bars` from host sample `startSample` for `total` samples in blocks of
// `block`; the first block is a discontinuity (transport start / locate).
std::vector<Hit> play (const std::vector<Bar>& bars, long long startSample, long long total, int block)
{
    std::vector<Hit> out;
    for (long long s0 = startSample; s0 < startSample + total; s0 += block)
    {
        BlockWindow w;
        w.ppqStart = (double) s0 / kSpq;
        w.ppqEnd = (double) (s0 + block) / kSpq;
        w.samplesPerQuarter = kSpq;
        w.msPerQuarter = 60000.0 / kBpm;
        w.ticksPerQuarter = 4.0;
        w.ticksPerBar = kTpb;
        w.numSamples = block;
        w.continuous = s0 != startSample;
        forEachHitInBlock (
            w, [&] (std::uint64_t b) -> const Bar* { return b < bars.size() ? &bars[b] : nullptr; },
            [&] (const Event& e, int s) { out.push_back ({ s0 + s, e.piece }); });
    }
    std::sort (out.begin(), out.end(), [] (const Hit& a, const Hit& b) {
        return a.sample != b.sample ? a.sample < b.sample : a.piece < b.piece;
    });
    return out;
}

std::vector<Bar> song()
{
    std::vector<Bar> bars (2);
    bars[0].groove = { ev (0, Piece::Kick, 0.0f), ev (4, Piece::Snare, 20.0f), ev (12, Piece::Snare, -25.0f),
                       ev (12, Piece::Snare, 0.0f) };
    bars[1].groove = { ev (0, Piece::Kick, -25.0f), ev (8, Piece::Kick, 500.0f) };
    return bars;
}
} // namespace

TEST_CASE ("Micro-timing shifts a hit off the grid by its ms", "[emit]")
{
    const auto hits = play (song(), 0, (long long) (8 * kSpq), 512);
    // tick 4 = 1 quarter; +20 ms at 48 kHz = 960 samples.
    REQUIRE (std::any_of (hits.begin(), hits.end(),
                          [] (const Hit& h) { return h.piece == Piece::Snare && h.sample == (long long) kSpq + 960; }));
    // A flam pair at tick 12 stays two distinct hits 25 ms (1200 samples) apart.
    REQUIRE (std::any_of (hits.begin(), hits.end(), [] (const Hit& h) {
        return h.piece == Piece::Snare && h.sample == 3 * (long long) kSpq - 1200;
    }));
    REQUIRE (std::any_of (hits.begin(), hits.end(),
                          [] (const Hit& h) { return h.piece == Piece::Snare && h.sample == 3 * (long long) kSpq; }));
}

TEST_CASE ("Every hit plays exactly once, whatever the block size", "[emit]")
{
    const auto ref = play (song(), 0, (long long) (8 * kSpq), 512);
    REQUIRE (ref.size() == 6);
    for (int block : { 64, 100, 441, 1024, 4096 })
    {
        const auto h = play (song(), 0, (long long) (8 * kSpq), block);
        REQUIRE (h.size() == ref.size());
        for (std::size_t i = 0; i < h.size(); ++i)
        {
            REQUIRE (h[i].piece == ref[i].piece);
            REQUIRE (std::llabs (h[i].sample - ref[i].sample) <= 1); // fp rounding only
        }
    }
}

TEST_CASE ("A hit pulled ahead of a bar line crosses into the previous bar", "[emit]")
{
    // Bar 1 tick 0 at -25 ms plays 1200 samples before the bar line.
    const auto hits = play (song(), 0, (long long) (8 * kSpq), 512);
    REQUIRE (std::any_of (hits.begin(), hits.end(), [] (const Hit& h) {
        return h.piece == Piece::Kick && h.sample == 4 * (long long) kSpq - 1200;
    }));
}

TEST_CASE ("Starting on a bar line never drops a hit pulled ahead of it", "[emit]")
{
    // Locate straight onto bar 1: its -25 ms kick plays at the very first sample.
    const auto hits = play (song(), (long long) (4 * kSpq), (long long) (4 * kSpq), 512);
    REQUIRE (! hits.empty());
    REQUIRE (hits.front().piece == Piece::Kick);
    REQUIRE (hits.front().sample == 4 * (long long) kSpq);
}

TEST_CASE ("Micro-timing is clamped to the scheduler window", "[emit]")
{
    // +500 ms is clamped to +kMaxMicroMs (150 ms = 7200 samples), never lost.
    const auto hits = play (song(), 0, (long long) (8 * kSpq), 512);
    REQUIRE (std::any_of (hits.begin(), hits.end(), [] (const Hit& h) {
        return h.piece == Piece::Kick && h.sample == 6 * (long long) kSpq + 7200;
    }));
}

TEST_CASE ("Export places a hit by the same grid + micro-timing rule as playback", "[emit][export]")
{
    // 4/4, 16th grid, PPQ 960, 120 BPM (500 ms per quarter): 1 ms = 1.92 ticks.
    constexpr std::uint32_t ppq = 960, mtpb = 4 * ppq;
    REQUIRE (midiTickOf (ev (4, Piece::Snare, 0.0f), 0, kTpb, mtpb, ppq, 500.0) == 960);
    REQUIRE (midiTickOf (ev (4, Piece::Snare, 25.0f), 0, kTpb, mtpb, ppq, 500.0) == 1008);
    REQUIRE (midiTickOf (ev (0, Piece::Kick, -25.0f), 1, kTpb, mtpb, ppq, 500.0) == 3840 - 48);
    // Pulled ahead of the song start: lands on tick 0, like playback's first sample.
    REQUIRE (midiTickOf (ev (0, Piece::Kick, -25.0f), 0, kTpb, mtpb, ppq, 500.0) == 0);
    // Clamped like playback: +500 ms -> +150 ms = 288 ticks.
    REQUIRE (midiTickOf (ev (8, Piece::Kick, 500.0f), 0, kTpb, mtpb, ppq, 500.0) == 1920 + 288);
}
