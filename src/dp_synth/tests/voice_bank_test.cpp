// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The voice bank: a fixed set of voices that start on a trigger, steal the
// oldest when full, stop on a choke, and never click, allocate or leave a
// non-finite sample. Tested with a plain decaying sine (TestEngine), not a real
// engine, so these checks stay valid whichever engines exist.

#include "dp_synth/voice_bank.hpp"

#include <catch2/catch_test_macros.hpp>

#include "alloc_counter.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
constexpr float kRate = 48000.0f;

// A 200 Hz sine that decays over ~0.3 s: loud enough that a hard cut would jump.
struct TestEngine
{
    struct Params
    {};
    float phase{ 0 }, amp{ 0 }, decay{ 0.9999f };
    void start (float velocity, float, std::uint32_t, const Params&)
    {
        amp = 0.8f * velocity;
        phase = 0;
    }
    float next()
    {
        const float s = amp * std::sin (phase);
        phase += 2.0f * 3.14159265f * 200.0f / kRate;
        amp *= decay;
        return s;
    }
    bool done() const { return amp < 0.001f; }
};

using Bank = dp::synth::VoiceBank<TestEngine, 4>;

// Render n samples in one go into a vector (left channel).
std::vector<float> render (Bank& bank, int n)
{
    std::vector<float> l (static_cast<std::size_t> (n)), r (static_cast<std::size_t> (n));
    bank.render (l.data(), r.data(), n);
    return l;
}

// The biggest jump between two neighbouring samples: what a click is.
float biggestStep (const std::vector<float>& s)
{
    float m = 0;
    for (std::size_t i = 1; i < s.size(); ++i) m = std::max (m, std::abs (s[i] - s[i - 1]));
    return m;
}

float peak (const std::vector<float>& s)
{
    float m = 0;
    for (float v : s) m = std::max (m, std::abs (v));
    return m;
}
} // namespace

TEST_CASE ("a trigger sounds, then the voice ends and is free again", "[synth]")
{
    Bank bank;
    bank.prepare (kRate);
    CHECK (peak (render (bank, 512)) == 0.0f); // nothing triggered, nothing heard

    bank.trigger (0, 1.0f);
    CHECK (bank.activeVoices() == 1);
    CHECK (peak (render (bank, 512)) > 0.1f);

    render (bank, 200000); // the decay is long gone
    CHECK (bank.activeVoices() == 0);
}

TEST_CASE ("the bank never plays more voices than it has", "[synth]")
{
    Bank bank;
    bank.prepare (kRate);
    for (int i = 0; i < 100; ++i) bank.trigger (i % 7, 1.0f);
    CHECK (bank.activeVoices() <= 4);
}

TEST_CASE ("when full, a pad steals its own oldest voice before touching another pad", "[synth]")
{
    Bank bank;
    bank.prepare (kRate);
    bank.trigger (5, 1.0f); // pad 5, the oldest of all
    for (int i = 0; i < 6; ++i) bank.trigger (0, 1.0f); // pad 0 fills the rest and keeps stealing
    CHECK (bank.voicesOfPad (5) == 1); // pad 5 was not the thief's victim
    CHECK (bank.voicesOfPad (0) == 3);
}

TEST_CASE ("stealing a voice does not click", "[synth]")
{
    Bank bank;
    bank.prepare (kRate);
    std::vector<float> all;
    for (int i = 0; i < 8; ++i) // 8 hits in a bank of 4: every hit after the 4th steals
    {
        bank.trigger (0, 1.0f);
        const auto block = render (bank, 307); // not a whole number of periods: a cut lands mid-wave
        all.insert (all.end(), block.begin(), block.end());
    }
    CHECK (biggestStep (all) <= 0.1f);
}

TEST_CASE ("a choke silences the pad without a click", "[synth]")
{
    Bank bank;
    bank.prepare (kRate);
    bank.trigger (3, 1.0f);
    bank.trigger (4, 1.0f);
    auto heard = render (bank, 1000);
    bank.choke (3);
    const auto after = render (bank, 2000); // 5 ms is 240 samples: well inside
    heard.insert (heard.end(), after.begin(), after.end()); // the step across the choke counts too
    CHECK (biggestStep (heard) <= 0.1f);
    CHECK (bank.voicesOfPad (3) == 0);
    CHECK (bank.voicesOfPad (4) == 1); // the other pad plays on
}

TEST_CASE ("rendering in small blocks gives exactly the samples of one big block", "[synth]")
{
    Bank a, b;
    a.prepare (kRate);
    b.prepare (kRate);
    a.trigger (1, 0.7f);
    b.trigger (1, 0.7f);
    const auto whole = render (a, 1024);
    std::vector<float> parts;
    for (int i = 0; i < 8; ++i)
    {
        const auto p = render (b, 128);
        parts.insert (parts.end(), p.begin(), p.end());
    }
    CHECK (whole == parts);
}

TEST_CASE ("the same triggers give the same samples, whatever the seed history", "[synth]")
{
    auto run = [] {
        Bank bank;
        bank.prepare (kRate);
        std::vector<float> out;
        for (int i = 0; i < 20; ++i)
        {
            bank.trigger (i % 3, 0.5f + 0.02f * (float) i);
            const auto b = render (bank, 200);
            out.insert (out.end(), b.begin(), b.end());
        }
        return out;
    };
    CHECK (run() == run());
}

TEST_CASE ("a storm of triggers and chokes stays finite", "[synth][robust]")
{
    Bank bank;
    bank.prepare (kRate);
    std::uint32_t x = 12345;
    for (int i = 0; i < 2000; ++i)
    {
        x = x * 1664525u + 1013904223u;
        bank.trigger ((int) (x >> 24) % 9, 0.0f + (float) ((x >> 8) & 255) / 255.0f);
        if ((x & 7) == 0) bank.choke ((int) (x >> 16) % 9);
        for (float v : render (bank, 37)) REQUIRE (std::isfinite (v));
    }
}

TEST_CASE ("trigger and render do not allocate", "[synth][realtime]")
{
    Bank bank;
    bank.prepare (kRate);
    std::vector<float> l (256), r (256);
    gAllocations = 0;
    gCounting = true;
    for (int i = 0; i < 50; ++i)
    {
        bank.trigger (i % 5, 1.0f);
        if (i % 9 == 0) bank.choke (i % 5);
        bank.render (l.data(), r.data(), 256);
    }
    gCounting = false;
    CHECK (gAllocations.load() == 0);
}
