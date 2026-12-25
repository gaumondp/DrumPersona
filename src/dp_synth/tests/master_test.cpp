// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The main output: the pads' reverb sends go through the reverb, the wet sound
// joins the dry one, then the compressor, the volume and a safety limiter.
// "No effect" leaves only the volume and the limiter.

#include "dp_synth/master_bus.hpp"

#include "alloc_counter.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace dp::synth;

namespace
{
constexpr float kRate = 48000.0f;
constexpr int kBlock = 256;

struct Bus
{
    std::vector<float> l, r, sl, sr;
    explicit Bus (int n)
        : l ((std::size_t) n, 0.0f), r ((std::size_t) n, 0.0f), sl ((std::size_t) n, 0.0f), sr ((std::size_t) n, 0.0f)
    {}
};

float peak (const std::vector<float>& s)
{
    float m = 0;
    for (float v : s) m = std::max (m, std::abs (v));
    return m;
}

// A steady 200 Hz tone at `amplitude` on the dry bus, nothing on the send.
Bus tone (float amplitude, int n = kBlock)
{
    Bus b (n);
    for (int i = 0; i < n; ++i)
        b.l[(std::size_t) i] = b.r[(std::size_t) i] = amplitude * std::sin (6.2831853f * 200.0f * (float) i / kRate);
    return b;
}

// Run `blocks` blocks of the same input through a bus with these settings; return the last block's left channel.
std::vector<float> run (const MasterSettings& s, float amplitude, int blocks = 40, bool withSend = false)
{
    MasterBus m;
    m.prepare (kRate, kBlock);
    m.apply (s);
    std::vector<float> last;
    for (int i = 0; i < blocks; ++i)
    {
        auto b = tone (amplitude);
        if (withSend) b.sl = b.sr = b.l;
        m.process (b.l.data(), b.r.data(), b.sl.data(), b.sr.data(), kBlock);
        last = b.l;
    }
    return last;
}
} // namespace

TEST_CASE ("the defaults leave a quiet dry sound as it is", "[master]")
{
    const MasterSettings s; // no compressor, no reverb level, 0 dB
    const auto in = tone (0.3f).l;
    const auto out = run (s, 0.3f);
    for (std::size_t i = 0; i < in.size(); ++i) REQUIRE (out[i] == Catch::Approx (in[i]).margin (1e-5));
}

TEST_CASE ("the volume range is the useful part: -30 dB is the bottom, and the bottom is off", "[master]")
{
    CHECK (kMinMasterDb == -30.0f);
    CHECK (kMaxMasterDb == 6.0f);
}

TEST_CASE ("the volume scales the output", "[master]")
{
    MasterSettings s;
    s.volumeDb = -6.0206f;
    CHECK (peak (run (s, 0.4f)) == Catch::Approx (0.2f).epsilon (0.02));
    s.volumeDb = kMinMasterDb;
    CHECK (peak (run (s, 0.4f)) <= 1e-6f);
}

TEST_CASE ("a volume set before the first block applies at once; a change while playing glides", "[master]")
{
    MasterBus m;
    m.prepare (kRate, kBlock);
    MasterSettings s;
    s.volumeDb = kMinMasterDb;
    m.apply (s);
    auto b = tone (0.5f);
    m.process (b.l.data(), b.r.data(), b.sl.data(), b.sr.data(), kBlock);
    CHECK (peak (b.l) <= 1e-6f); // silent from the very first sample

    s.volumeDb = 0.0f; // now playing: a jump would click
    m.apply (s);
    b = tone (0.5f);
    m.process (b.l.data(), b.r.data(), b.sl.data(), b.sr.data(), kBlock);
    CHECK (std::abs (b.l[1]) < 0.01f);  // it starts near silence...
    CHECK (std::abs (b.l[kBlock - 1]) > std::abs (b.l[1])); // ...and rises
}

TEST_CASE ("the compressor turns loud sounds down and leaves quiet ones alone", "[master]")
{
    MasterSettings s;
    s.compressor = 1.0f;
    CHECK (peak (run (s, 0.8f)) < 0.8f * 0.7f);                         // more than 3 dB less on a loud tone
    CHECK (peak (run (s, 0.05f)) == Catch::Approx (0.05f).epsilon (0.05)); // a quiet one passes
}

TEST_CASE ("the safety limiter keeps every sample inside full scale, and does not touch the rest", "[master]")
{
    MasterSettings s;
    s.volumeDb = 6.0f;
    CHECK (peak (run (s, 1.0f)) <= 1.0f);  // 2.0 in: held under 1
    CHECK (peak (run (s, 1.0f)) > 0.94f); // held at the ceiling, -0.5 dB
    s.volumeDb = 0.0f;
    const auto quiet = run (s, 0.5f);
    CHECK (peak (quiet) == Catch::Approx (0.5f).epsilon (0.01)); // below the limit: as it came
}

TEST_CASE ("two loud hits together are turned down, not squared off: the limiter rides the gain", "[master]")
{
    // A kick and a low floor tom on one downbeat, each near full scale: 1.8 together. The limiter
    // lowers the level over the hit and gives it back slowly; it does not bend each sample (a
    // bent wave is the distortion heard as clipping).
    MasterSettings s;
    const auto out = run (s, 1.8f);
    CHECK (peak (out) <= 1.0f);
    CHECK (peak (out) > 0.9f);
    const auto in = tone (1.8f).l;
    const float k = peak (out) / 1.8f;
    float worst = 0.0f; // how far the wave is from the same wave turned down
    for (std::size_t i = 0; i < in.size(); ++i) worst = std::max (worst, std::abs (out[i] - k * in[i]));
    CHECK (worst < 0.02f);
    // Once it is quiet again the level comes back, and a quiet sound passes untouched.
    MasterBus m;
    m.prepare (kRate, kBlock);
    m.apply (s);
    for (int i = 0; i < 20; ++i)
    {
        auto b = tone (1.8f);
        m.process (b.l.data(), b.r.data(), b.sl.data(), b.sr.data(), kBlock);
    }
    std::vector<float> last;
    for (int i = 0; i < 200; ++i) // a second later
    {
        auto b = tone (0.3f);
        m.process (b.l.data(), b.r.data(), b.sl.data(), b.sr.data(), kBlock);
        last = b.l;
    }
    CHECK (peak (last) == Catch::Approx (0.3f).epsilon (0.01));
}

TEST_CASE ("the reverb send is heard only through the reverb, scaled by its level", "[master]")
{
    MasterSettings s;
    s.reverbLevel = 0.0f;
    const auto dry = run (s, 0.3f, 40, true);
    s.reverbLevel = 1.0f;
    const auto wet = run (s, 0.3f, 40, true);
    double diff = 0;
    for (std::size_t i = 0; i < dry.size(); ++i) diff += std::abs (wet[i] - dry[i]);
    CHECK (diff > 0.1); // the reverb adds something
}

TEST_CASE ("No effect: no compressor, no reverb, the volume and the limiter stay", "[master]")
{
    MasterSettings s;
    s.compressor = 1.0f;
    s.reverbLevel = 1.0f;
    s.noEffect = true;
    const auto in = tone (0.6f).l;
    const auto out = run (s, 0.6f, 40, true);
    for (std::size_t i = 0; i < in.size(); ++i) REQUIRE (out[i] == Catch::Approx (in[i]).margin (1e-5)); // untouched
    s.volumeDb = -6.0206f;
    CHECK (peak (run (s, 0.6f, 40, true)) == Catch::Approx (0.3f).epsilon (0.02)); // the volume still works
}

TEST_CASE ("settings round-trip through project text; unreadable text gives the defaults", "[master]")
{
    MasterSettings s;
    s.noEffect = true;
    s.compressor = 0.4f;
    s.reverbType = ReverbType::Hall;
    s.reverbSize = 0.7f;
    s.reverbLevel = 0.25f;
    s.volumeDb = -3.0f;
    const auto back = parseMasterSettings (masterSettingsToString (s));
    CHECK (back.noEffect);
    CHECK (back.compressor == Catch::Approx (0.4f));
    CHECK (back.reverbType == ReverbType::Hall);
    CHECK (back.reverbSize == Catch::Approx (0.7f));
    CHECK (back.reverbLevel == Catch::Approx (0.25f));
    CHECK (back.volumeDb == Catch::Approx (-3.0f));

    s.reverbType = ReverbType::Gated;
    CHECK (parseMasterSettings (masterSettingsToString (s)).reverbType == ReverbType::Gated);

    const auto bad = parseMasterSettings ("1:9:7:nan:-4:300");
    CHECK (bad.compressor == 1.0f);                    // held at its limit
    CHECK (bad.reverbType == MasterSettings{}.reverbType); // not a type: the default
    CHECK (bad.reverbSize == MasterSettings{}.reverbSize); // not a number: the default
    CHECK (bad.reverbLevel == 0.0f);
    CHECK (bad.volumeDb == Catch::Approx (kMaxMasterDb));
    CHECK_FALSE (parseMasterSettings ("garbage").noEffect);
}

TEST_CASE ("the main output does not allocate, whatever the settings do", "[master][realtime]")
{
    MasterBus m;
    m.prepare (kRate, kBlock);
    auto b = tone (0.5f);
    gAllocations = 0;
    gCounting = true;
    for (int i = 0; i < 30; ++i)
    {
        MasterSettings s;
        s.compressor = (float) (i % 3) / 2.0f;
        s.reverbType = (ReverbType) (i % 4);
        s.reverbSize = (float) (i % 5) / 4.0f;
        s.reverbLevel = 0.5f;
        s.noEffect = i % 7 == 0;
        m.apply (s);
        m.process (b.l.data(), b.r.data(), b.sl.data(), b.sr.data(), kBlock);
    }
    gCounting = false;
    CHECK (gAllocations.load() == 0);
}
