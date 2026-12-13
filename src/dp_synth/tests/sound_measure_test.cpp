// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The yardstick first: the measures read what a known signal is (a sine's pitch, a noise's
// flatness, a decay's length, a clap's bursts), so a shipped-sound check built on them means
// something.

#include "dp_synth/sound_measure.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

using namespace dp::synth;

namespace
{
constexpr float kRate = 48000.0f;
constexpr double kPi = 3.14159265358979323846;

/** A decaying sine: `seconds` long, falling 60 dB over `decay` seconds. */
std::vector<float> sine (double hz, double seconds, double decay)
{
    std::vector<float> s ((std::size_t) (seconds * kRate));
    for (std::size_t i = 0; i < s.size(); ++i)
        s[i] = (float) (0.8 * std::sin (2.0 * kPi * hz * (double) i / kRate)
                        * std::exp (-6.9 * (double) i / (decay * kRate)));
    return s;
}

/** White noise from a fixed generator, `seconds` long, at a steady level. */
std::vector<float> noise (double seconds, std::uint32_t seed = 7)
{
    std::vector<float> s ((std::size_t) (seconds * kRate));
    for (auto& v : s)
    {
        seed = seed * 1664525u + 1013904223u;
        v = 0.5f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
    }
    return s;
}
} // namespace

TEST_CASE ("a decaying sine reads as its pitch, with all its energy low and no noise", "[measure]")
{
    for (const double hz : { 55.0, 110.0, 440.0 })
    {
        INFO ("sine " << hz << " Hz");
        const auto m = measure (sine (hz, 1.0, 0.8), kRate);
        CHECK (m.pitch == Catch::Approx (hz).epsilon (0.02));
        CHECK (m.flatness < 0.02f);
        CHECK (m.highShare < 0.01f);
        CHECK (m.lowShare > 0.95f);
        CHECK (m.centroid == Catch::Approx (hz).epsilon (0.25));
    }
    CHECK (measure (sine (200.0, 1.0, 0.8), kRate).bodyShare > 0.9f);
}

TEST_CASE ("a decay's length is where it falls 40 dB under its peak; the attack is when it peaks", "[measure]")
{
    const auto m = measure (sine (220.0, 2.0, 0.9), kRate); // -60 dB at 0.9 s: -40 dB at 0.6 s
    CHECK (m.length == Catch::Approx (0.6).margin (0.02));
    CHECK (m.attack < 0.002f);
    CHECK (m.peak == Catch::Approx (0.8f).epsilon (0.01));
}

TEST_CASE ("white noise is flat and bright; a sine is not", "[measure]")
{
    const auto n = measure (noise (0.5), kRate);
    CHECK (n.flatness > 0.5f);
    CHECK (n.highShare > 0.6f);
    CHECK (n.centroid > 8000.0f);
    CHECK (n.upperDb > measure (sine (300.0, 0.5, 0.4), kRate).upperDb + 40.0f); // a 300 Hz sine has nothing over 2 kHz
}

TEST_CASE ("bursts count the separate rises of a clap, not the cycles of a low drum", "[measure]")
{
    // Three noise bursts 10 ms apart, each falling fast; the third rings on as the tail.
    auto clap = noise (0.3);
    for (std::size_t i = 0; i < clap.size(); ++i)
    {
        const double t = (double) i / kRate;
        const bool tail = t >= 0.02;
        clap[i] *= (float) std::exp (-(tail ? t - 0.02 : std::fmod (t, 0.01)) / (tail ? 0.05 : 0.002));
    }
    CHECK (measure (clap, kRate).bursts == 3);
    CHECK (measure (noise (0.3), kRate).bursts == 1);
    CHECK (measure (sine (50.0, 0.6, 0.5), kRate).bursts <= 1);
}

TEST_CASE ("a sound cut short ends loud; a sound that faded ends quiet", "[measure]")
{
    CHECK (measure (sine (300.0, 0.05, 2.0), kRate).tailEnd > 0.3f); // stopped mid-ring
    CHECK (measure (sine (300.0, 1.5, 0.8), kRate).tailEnd < 0.001f);
}

TEST_CASE ("the measures are the same at another sample rate", "[measure]")
{
    std::vector<float> at96 ((std::size_t) (96000.0 * 1.0));
    for (std::size_t i = 0; i < at96.size(); ++i)
        at96[i] = (float) (0.8 * std::sin (2.0 * kPi * 110.0 * (double) i / 96000.0)
                           * std::exp (-6.9 * (double) i / (0.8 * 96000.0)));
    const auto a = measure (sine (110.0, 1.0, 0.8), kRate);
    const auto b = measure (at96, 96000.0f);
    CHECK (b.pitch == Catch::Approx (a.pitch).epsilon (0.02));
    CHECK (b.length == Catch::Approx (a.length).epsilon (0.03));
}

TEST_CASE ("partials: the modes of a membrane read as their own peaks, a sine as one", "[measure]")
{
    // The first four modes of an ideal membrane (Bessel zeros) on 120 Hz, falling 6 dB each.
    std::vector<float> drum ((std::size_t) (0.5 * kRate), 0.0f);
    const double ratios[] = { 1.0, 1.594, 2.136, 2.296 };
    for (int m = 0; m < 4; ++m)
        for (std::size_t i = 0; i < drum.size(); ++i)
            drum[i] += (float) (0.4 * std::pow (0.5, m) * std::sin (2.0 * kPi * 120.0 * ratios[m] * (double) i / kRate)
                                * std::exp (-6.9 * (double) i / (0.4 * kRate)));
    const auto p = partialsOf (drum, kRate, 0.0f, 0.15f, 30.0f);
    REQUIRE (p.size() == 4);
    for (int m = 0; m < 4; ++m)
    {
        CHECK (p[(std::size_t) m].freq == Catch::Approx (120.0 * ratios[m]).epsilon (0.01));
        CHECK (p[(std::size_t) m].db == Catch::Approx (-6.02 * m).margin (3.0)); // close modes leak into each other
    }
    CHECK (partialsOf (sine (200.0, 0.5, 0.4), kRate, 0.0f, 0.15f, 30.0f).size() == 1);
}

TEST_CASE ("a stick's click shows over 2 kHz in the first 10 ms; a pure tone does not", "[measure]")
{
    auto struck = sine (150.0, 0.5, 0.4);
    const auto click = noise (0.002);
    for (std::size_t i = 0; i < click.size(); ++i)
        struck[i] +=
            2.0f * click[i] * (float) std::exp (-(double) i / (0.001 * kRate)); // a stick: as loud as the head, 1 ms
    CHECK (measure (sine (150.0, 0.5, 0.4), kRate).attackUpperShare < 0.01f);
    CHECK (measure (struck, kRate).attackUpperShare > 0.03f);
}

TEST_CASE ("a pitch glide reads as the strongest partial falling", "[measure]")
{
    std::vector<float> glide ((std::size_t) (0.5 * kRate));
    double phase = 0.0;
    for (std::size_t i = 0; i < glide.size(); ++i)
    {
        const double t = (double) i / kRate;
        phase += 2.0 * kPi * 150.0 * std::pow (2.0, 2.0 / 12.0 * std::exp (-t / 0.05)) / kRate; // 2 semitones down
        glide[i] = (float) (0.8 * std::sin (phase) * std::exp (-6.9 * t / 0.5));
    }
    CHECK (strongestPartial (glide, kRate, 0.0f, 0.04f) > 150.0f * std::pow (2.0f, 1.0f / 12.0f));
    CHECK (strongestPartial (glide, kRate, 0.15f, 0.35f) == Catch::Approx (150.0).epsilon (0.01));
}

TEST_CASE ("a fingerprint file reads back what was written, and a drift names the number that moved", "[measure]")
{
    Fingerprint f;
    f.id = "k7m2p9x4";
    f.name = "X7 snare";
    f.m = measure (sine (180.0, 0.5, 0.3), kRate);
    const auto back = fingerprintsFromText (fingerprintsToText ({ f }));
    REQUIRE (back.size() == 1);
    CHECK (back[0].id == "k7m2p9x4");
    CHECK (back[0].name == "X7 snare");
    CHECK (fingerprintDrift (f.m, back[0].m).empty());

    auto louder = f.m;
    louder.peak *= 1.3f; // +2.3 dB
    louder.length *= 1.2f;
    const auto drift = fingerprintDrift (f.m, louder);
    REQUIRE (drift.size() == 2);
    CHECK (drift[0].rfind ("peak", 0) == 0);
    CHECK (drift[1].rfind ("length", 0) == 0);
    CHECK (fingerprintsFromText ("garbage\n#comment\nid\tname\t1\n").empty());
}
