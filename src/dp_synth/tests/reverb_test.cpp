// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The reverb: three types (plate, room, hall) built on Freeverb3 as Dragonfly
// Reverb uses it. Checks are objective (a tail exists, it is finite, it ends,
// a longer size rings longer, no allocation while processing); how it sounds is
// for a person to judge.

#include "dp_synth/reverb.hpp"


#include <catch2/catch_test_macros.hpp>

#include "alloc_counter.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "freeverb/efilter.hpp" // after the standard headers: it needs them first
#undef isfinite // freeverb defines it as a macro, which would make std::isfinite read std::std::isfinite

using namespace dp::synth;

namespace
{
constexpr float kRate = 48000.0f;
constexpr int kBlock = 256;

// Feed a click (one block with a single 1.0 sample) and render `seconds`; return the left channel.
std::vector<float> impulse (ReverbType type, float size, float seconds = 6.0f)
{
    Reverb r;
    r.prepare (kRate, kBlock);
    r.setType (type);
    r.setSize (size);
    std::vector<float> out;
    std::vector<float> inL (kBlock, 0.0f), inR (kBlock, 0.0f), oL (kBlock), oR (kBlock);
    const int blocks = static_cast<int> (seconds * kRate) / kBlock;
    for (int b = 0; b < blocks; ++b)
    {
        std::fill (inL.begin(), inL.end(), 0.0f);
        std::fill (inR.begin(), inR.end(), 0.0f);
        if (b == 0) inL[0] = inR[0] = 1.0f;
        r.process (inL.data(), inR.data(), oL.data(), oR.data(), kBlock);
        out.insert (out.end(), oL.begin(), oL.end());
    }
    return out;
}

// Seconds until the tail falls 60 dB under its loudest 20 ms window.
float decaySeconds (const std::vector<float>& s)
{
    const int w = static_cast<int> (0.02f * kRate);
    std::vector<float> windows;
    for (std::size_t i = 0; i + (std::size_t) w <= s.size(); i += (std::size_t) w)
    {
        float m = 0;
        for (int k = 0; k < w; ++k) m = std::max (m, std::abs (s[i + (std::size_t) k]));
        windows.push_back (m);
    }
    const auto loudest = std::max_element (windows.begin(), windows.end());
    for (auto it = loudest; it != windows.end(); ++it)
        if (*it < *loudest * 0.001f) return (float) std::distance (windows.begin(), it) * 0.02f;
    return (float) windows.size() * 0.02f; // never fell 60 dB in the time given
}
} // namespace

TEST_CASE ("every reverb type answers a click with a finite tail that dies away", "[reverb]")
{
    for (auto type : { ReverbType::Plate, ReverbType::Room, ReverbType::Hall, ReverbType::Gated })
    {
        INFO ("type " << (int) type);
        const auto s = impulse (type, 0.5f);
        float peak = 0;
        for (float v : s)
        {
            REQUIRE (std::isfinite (v));
            peak = std::max (peak, std::abs (v));
        }
        CHECK (peak > 0.001f);                    // there is a tail
        CHECK (peak < 2.0f);                      // and it does not blow up
        CHECK (decaySeconds (s) < 5.5f);          // it ends within the 6 s rendered
    }
}

TEST_CASE ("a bigger size rings longer", "[reverb]")
{
    for (auto type : { ReverbType::Plate, ReverbType::Room, ReverbType::Hall, ReverbType::Gated })
    {
        INFO ("type " << (int) type);
        CHECK (decaySeconds (impulse (type, 0.15f)) < decaySeconds (impulse (type, 0.85f)));
    }
}

TEST_CASE ("the three types are about as loud: switching does not jump in level", "[reverb]")
{
    auto energy = [] (ReverbType t) {
        double e = 0;
        for (float v : impulse (t, 0.5f, 2.0f)) e += (double) v * v;
        return 10.0 * std::log10 (e);
    };
    const double plate = energy (ReverbType::Plate), room = energy (ReverbType::Room), hall = energy (ReverbType::Hall);
    CHECK (std::abs (plate - room) <= 4.0); // dB
    CHECK (std::abs (plate - hall) <= 4.0);
    CHECK (std::abs (room - hall) <= 4.0);
}

TEST_CASE ("a hall rings longer than a room at the same size", "[reverb]")
{ CHECK (decaySeconds (impulse (ReverbType::Room, 0.5f)) < decaySeconds (impulse (ReverbType::Hall, 0.5f))); }

TEST_CASE ("silence in, silence out, and a type change clears the old tail", "[reverb]")
{
    Reverb r;
    r.prepare (kRate, kBlock);
    std::vector<float> in (kBlock, 0.0f), oL (kBlock), oR (kBlock);
    r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
    CHECK (*std::max_element (oL.begin(), oL.end()) == 0.0f);

    std::vector<float> click (kBlock, 0.0f);
    click[0] = 1.0f;
    r.process (click.data(), click.data(), oL.data(), oR.data(), kBlock);
    r.setType (ReverbType::Hall); // the plate's tail is cut, the hall starts empty
    for (int b = 0; b < 4; ++b) r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
    float tail = 0;
    for (float v : oL) tail = std::max (tail, std::abs (v));
    CHECK (tail == 0.0f);
}

TEST_CASE ("a block longer than prepare promised is processed in pieces, the same sound", "[reverb]")
{
    auto run = [] (int block) {
        Reverb r;
        r.prepare (kRate, kBlock);
        std::vector<float> in (2048, 0.0f), oL (2048), oR (2048);
        in[0] = 1.0f;
        for (int at = 0; at < 2048; at += block)
            r.process (in.data() + at, in.data() + at, oL.data() + at, oR.data() + at, std::min (block, 2048 - at));
        return oL;
    };
    CHECK (run (2048) == run (128));
}

TEST_CASE ("processing and changing the size do not allocate", "[reverb][realtime]")
{
    Reverb r;
    r.prepare (kRate, kBlock);
    std::vector<float> in (kBlock, 0.1f), oL (kBlock), oR (kBlock);
    gAllocations = 0;
    gCounting = true;
    for (int i = 0; i < 40; ++i)
    {
        if (i % 7 == 0) r.setSize ((float) (i % 10) / 10.0f);
        if (i == 20) r.setType (ReverbType::Room);
        r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
    }
    gCounting = false;
    CHECK (gAllocations.load() == 0);
}

TEST_CASE ("a tail is below -140 dB by the time the reverb calls itself silent", "[reverb][silence]")
{
    for (auto type : { ReverbType::Plate, ReverbType::Room, ReverbType::Hall, ReverbType::Gated })
        for (const float size : { 0.0f, 0.5f, 1.0f })
        {
            INFO ("type " << (int) type << ", size " << size);
            const float seconds = Reverb::tailSeconds (type, size);
            const auto s = impulse (type, size, seconds + 0.2f);
            float last = 0;
            for (std::size_t i = s.size() - (std::size_t) (0.2f * kRate); i < s.size(); ++i)
                last = std::max (last, std::abs (s[i]));
            CHECK (last < 1e-7f); // the click was 1.0: -140 dB
        }
}
namespace
{
struct SilenceRun
{
    std::vector<float> wait;  // the left output while the input is silent after a click
    std::vector<float> after; // the left output of the 20 blocks after a second click
    bool silentAtEnd{ false }, silentAfterClick{ false };
};

/**
 * A click, a wait for its whole tail, a second click.
 * @param type the reverb.
 * @param size its size.
 * @param speck whether the silence is a speck of 1e-30 (not silence: the reverb never skips) or zeros.
 * @return what was heard (the room's modulation noise is the same every run: the two runs of a comparison hear alike).
 */
SilenceRun silenceRun (ReverbType type, float size, bool speck)
{
    Reverb r;
    r.prepare (kRate, kBlock);
    r.setType (type);
    r.setSize (size);
    std::vector<float> in (kBlock, speck ? 1e-30f : 0.0f), click (kBlock, 0.0f), oL (kBlock), oR (kBlock);
    click[0] = 1.0f;
    SilenceRun run;
    r.process (click.data(), click.data(), oL.data(), oR.data(), kBlock);
    const int blocks = (int) (Reverb::tailSeconds (type, size) * kRate / kBlock) + 44;
    for (int i = 0; i < blocks; ++i)
    {
        r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
        run.wait.insert (run.wait.end(), oL.begin(), oL.end());
    }
    run.silentAtEnd = r.silent();
    r.process (click.data(), click.data(), oL.data(), oR.data(), kBlock);
    run.silentAfterClick = r.silent();
    run.after.insert (run.after.end(), oL.begin(), oL.end());
    for (int i = 0; i < 20; ++i)
    {
        r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
        run.after.insert (run.after.end(), oL.begin(), oL.end());
    }
    return run;
}
} // namespace

TEST_CASE ("a reverb that has heard nothing for its whole tail goes silent without changing what it would have said",
           "[reverb][silence]")
{
    for (auto type : { ReverbType::Plate, ReverbType::Room, ReverbType::Hall, ReverbType::Gated })
        for (const float size : { 0.0f, 0.5f, 1.0f })
        {
            INFO ("type " << (int) type << ", size " << size);
            const auto skipping = silenceRun (type, size, false);
            const auto always = silenceRun (type, size, true); // the speck is not silence: it never skips
            CHECK (skipping.silentAtEnd);
            CHECK_FALSE (always.silentAtEnd);
            CHECK_FALSE (skipping.silentAfterClick); // new sound: heard at once

            REQUIRE (skipping.wait.size() == always.wait.size());
            float worst = 0.0f;
            for (std::size_t i = 0; i < skipping.wait.size(); ++i)
                worst = std::max (worst, std::abs (skipping.wait[i] - always.wait[i]));
            CHECK (worst < 1e-6f); // -120 dB, over the whole wait: skipping changed nothing audible
            CHECK (*std::max_element (skipping.wait.end() - kBlock * 40, skipping.wait.end())
                   == 0.0f); // and then nothing

            // The second click is as loud as if the reverb had never stopped. (Not sample for sample: the slow
            // modulation of the room and the hall keeps turning in the one that never stopped.)
            double eSkipping = 0.0, eAlways = 0.0;
            for (const float v : skipping.after) eSkipping += (double) v * v;
            for (const float v : always.after) eAlways += (double) v * v;
            REQUIRE (eAlways > 0.0);
            CHECK (std::abs (10.0 * std::log10 (eSkipping / eAlways)) < 0.5); // dB
        }
}


TEST_CASE ("a new size or type makes the reverb wait out its tail again", "[reverb][silence]")
{
    Reverb r;
    r.prepare (kRate, kBlock);
    r.setSize (0.0f);
    std::vector<float> in (kBlock, 0.0f), oL (kBlock), oR (kBlock);
    const int blocks = (int) (Reverb::tailSeconds (ReverbType::Plate, 0.0f) * kRate / kBlock) + 4;
    for (int i = 0; i < blocks; ++i) r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
    REQUIRE (r.silent());
    r.setSize (1.0f); // a longer tail would need a longer wait
    r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
    CHECK_FALSE (r.silent());
    for (int i = 0; i < blocks; ++i) r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
    CHECK_FALSE (r.silent()); // the longer tail of the new size has not gone by
    r.setType (ReverbType::Hall);
    r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
    CHECK_FALSE (r.silent());
}

namespace
{
/** Statistics of a long run of the room's modulation noise. */
struct NoiseStats
{
    double mean{ 0 }, deviation{ 0 }, peak{ 0 };
    double lag1{ 0 }, lag100{ 0 }, lag1000{ 0 }, lag8000{ 0 };
};

NoiseStats noiseStats (const std::vector<float>& v)
{
    NoiseStats s;
    const auto n = (double) v.size();
    for (const float x : v) s.mean += x / n;
    double var = 0;
    for (const float x : v)
    {
        var += (x - s.mean) * (x - s.mean) / n;
        s.peak = std::max (s.peak, (double) std::abs (x));
    }
    s.deviation = std::sqrt (var);
    const auto correlation = [&] (std::size_t lag) {
        double sum = 0;
        for (std::size_t i = 0; i + lag < v.size(); ++i) sum += (v[i] - s.mean) * (v[i + lag] - s.mean);
        return sum / (n - (double) lag) / var;
    };
    s.lag1 = correlation (1);
    s.lag100 = correlation (100);
    s.lag1000 = correlation (1000);
    s.lag8000 = correlation (8000);
    return s;
}
} // namespace

TEST_CASE ("the room's modulation noise is the same smooth pink noise, the same every time, a little at a time",
           "[reverb][noise]")
{
    constexpr std::size_t kBuffer = 32768; // the noise is made one buffer ahead of the one it plays
    fv3::noisegen_pink_frac_f noise, other;
    std::vector<float> a, b;
    long mostWork = 0;
    for (std::size_t i = 0; i < 20 * kBuffer; ++i)
    {
        a.push_back (noise());
        mostWork = std::max (mostWork, noise.lastWork());
        b.push_back (other());
    }
    CHECK (a == b); // no global state: two generators, one sequence each

    // The statistics of the generator it replaces (measured with rand(), 20 buffers): mean 0.06, deviation
    // 0.40, peak 1; correlation 0.9999 at lag 1, 0.992 at 100, 0.92 at 1000, 0.41 at 8000.
    const auto s = noiseStats (a);
    CHECK (std::abs (s.mean) < 0.2);
    CHECK (s.deviation > 0.33);
    CHECK (s.deviation < 0.46);
    CHECK (s.peak <= 1.0);
    CHECK (s.lag1 > 0.998);
    CHECK (s.lag100 > 0.98);
    CHECK (s.lag1000 > 0.85);
    CHECK (s.lag1000 < 0.97);
    CHECK (s.lag8000 > 0.2);
    CHECK (s.lag8000 < 0.6);

    // One midpoint of the next buffer a sample, never a whole buffer in one call (it took 250 us).
    CHECK (mostWork <= 1);
}

TEST_CASE ("two room reverbs do not disturb each other, and a room sounds the same every time", "[reverb][noise]")
{
    const auto run = [] (bool withOther) {
        Reverb a, b;
        for (auto* r : { &a, &b })
        {
            r->prepare (kRate, kBlock);
            r->setType (ReverbType::Room);
            r->setSize (0.5f);
        }
        std::vector<float> in (kBlock, 0.0f), click (kBlock, 0.0f), oa (kBlock), ob (kBlock), junk (kBlock), out;
        click[0] = 1.0f;
        for (int i = 0; i < 120; ++i)
        {
            const auto& x = i == 0 ? click : in;
            a.process (x.data(), x.data(), oa.data(), junk.data(), kBlock);
            if (withOther) b.process (x.data(), x.data(), ob.data(), junk.data(), kBlock);
            out.insert (out.end(), oa.begin(), oa.end());
        }
        return out;
    };
    const auto alone = run (false);
    CHECK (*std::max_element (alone.begin(), alone.end()) > 0.001f);
    CHECK (run (false) == alone); // the same every time
    CHECK (run (true) == alone); // a second room running changes nothing
}

// ---- the gated reverb: a dense room cut short by a gate --------------------------------------------------

namespace
{
// The loudest sample of the left channel between two times, in seconds.
float peakBetween (const std::vector<float>& s, float from, float to)
{
    float m = 0.0f;
    const auto end = std::min (s.size(), (std::size_t) (to * kRate));
    for (auto i = (std::size_t) (from * kRate); i < end; ++i) m = std::max (m, std::abs (s[i]));
    return m;
}
} // namespace

TEST_CASE ("the gated reverb is loud while its gate is open and exactly zero once it has closed", "[reverb][gated]")
{
    for (const float size : { 0.0f, 0.5f, 1.0f })
    {
        INFO ("size " << size);
        const float gate = Reverb::decaySeconds (ReverbType::Gated, size);
        const auto s = impulse (ReverbType::Gated, size, gate + 1.0f);
        CHECK (peakBetween (s, 0.0f, gate * 0.9f) > 0.01f);
        CHECK (peakBetween (s, gate + 0.06f, gate + 1.0f) == 0.0f); // the gate has fully closed: no tail
        // the same room, ungated, is still ringing there
        const auto room = impulse (ReverbType::Room, size, gate + 1.0f);
        CHECK (peakBetween (room, gate + 0.06f, gate + 0.2f) > 1e-5f);
    }
}

TEST_CASE ("the size sets the length of the gate, from a snap to half a second", "[reverb][gated]")
{
    const float shortGate = Reverb::decaySeconds (ReverbType::Gated, 0.0f);
    const float longGate = Reverb::decaySeconds (ReverbType::Gated, 1.0f);
    CHECK (shortGate >= 0.05f);
    CHECK (shortGate <= 0.12f);
    CHECK (longGate >= 0.4f);
    CHECK (longGate <= 0.6f);
}

TEST_CASE ("the gated reverb is about as loud as the room while its gate is open", "[reverb][gated]")
{
    const auto gated = impulse (ReverbType::Gated, 0.5f, 1.0f);
    const auto room = impulse (ReverbType::Room, 0.5f, 1.0f);
    const float a = peakBetween (gated, 0.0f, 0.1f), b = peakBetween (room, 0.0f, 0.1f);
    REQUIRE (b > 0.0f);
    CHECK (std::abs (20.0f * std::log10 (a / b)) <= 4.0f); // dB
}

TEST_CASE ("every hit that crosses the threshold reopens the gate with a clean room", "[reverb][gated]")
{
    Reverb r;
    r.prepare (kRate, kBlock);
    r.setType (ReverbType::Gated);
    r.setSize (0.0f);
    std::vector<float> click (kBlock, 0.0f), none (kBlock, 0.0f), oL (kBlock), oR (kBlock);
    click[0] = 1.0f;
    r.process (click.data(), click.data(), oL.data(), oR.data(), kBlock);
    const int wait = (int) (0.5f * kRate / kBlock); // well past the gate, the room is still ringing inside
    for (int i = 0; i < wait; ++i) r.process (none.data(), none.data(), oL.data(), oR.data(), kBlock);
    float quiet = 0.0f;
    for (int i = 0; i < kBlock; ++i) quiet = std::max (quiet, std::abs (oL[(std::size_t) i]));
    CHECK (quiet == 0.0f);
    r.process (click.data(), click.data(), oL.data(), oR.data(), kBlock); // the second hit
    float second = 0.0f;
    for (int i = 0; i < kBlock; ++i) second = std::max (second, std::abs (oL[(std::size_t) i]));
    const auto first = impulse (ReverbType::Gated, 0.0f, 0.1f);
    CHECK (std::abs (20.0f * std::log10 (second / peakBetween (first, 0.0f, (float) kBlock / kRate)))
           <= 1.0f); // as the first
}

TEST_CASE ("a signal under the gate threshold does not open the gated reverb", "[reverb][gated]")
{
    Reverb r;
    r.prepare (kRate, kBlock);
    r.setType (ReverbType::Gated);
    std::vector<float> in (kBlock, 0.0005f), oL (kBlock), oR (kBlock); // -66 dB
    float loudest = 0.0f;
    for (int i = 0; i < 40; ++i)
    {
        r.process (in.data(), in.data(), oL.data(), oR.data(), kBlock);
        for (float v : oL) loudest = std::max (loudest, std::abs (v));
    }
    CHECK (loudest == 0.0f);
}
