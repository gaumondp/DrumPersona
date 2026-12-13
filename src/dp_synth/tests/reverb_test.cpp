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
    for (auto type : { ReverbType::Plate, ReverbType::Room, ReverbType::Hall })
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
    for (auto type : { ReverbType::Plate, ReverbType::Room, ReverbType::Hall })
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
