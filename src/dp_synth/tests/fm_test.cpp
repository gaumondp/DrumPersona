// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The FM engine: a DX7-style voice (6 operators, 32 algorithms, 4-stage
// envelopes) on msfa. A patch names the DX7 parameters; the engine plays one
// note per hit. Objective checks only: how it sounds is for a person.

#include "dp_synth/fm_engine.hpp"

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

dp::PatchDef fmPatch (std::vector<std::pair<std::string, float>> params)
{
    dp::PatchDef p;
    p.engine = dp::EngineKind::Fm;
    p.model = "dx7";
    p.params = std::move (params);
    return p;
}

// One sine at full level on op1 (algorithm 32: every operator a carrier), decaying to silence.
dp::PatchDef sine (float note = 69.0f)
{
    return fmPatch ({ { "algorithm", 32 },
                      { "note", note },
                      { "op1_output_level", 99 },
                      { "op1_eg_l3", 0 },
                      { "op1_eg_r2", 60 },
                      { "op1_eg_r3", 60 } });
}

std::vector<float> play (const FmParams& p, float velocity = 1.0f, float maxSeconds = 6.0f)
{
    prepareFmTables (kRate);
    FmEngine e;
    e.start (velocity, kRate, 1, p);
    std::vector<float> out;
    while (! e.done() && out.size() < (std::size_t) (maxSeconds * kRate)) out.push_back (e.next());
    return out;
}

FmParams params (const dp::PatchDef& patch)
{
    auto p = fmParamsFromPatch (patch);
    REQUIRE (p.has_value());
    return *p;
}

float crossingsPerSecond (const std::vector<float>& s, float from, float seconds)
{
    const auto a = (std::size_t) (from * kRate), b = std::min (s.size(), (std::size_t) ((from + seconds) * kRate));
    int c = 0;
    for (std::size_t i = a + 1; i < b; ++i) c += (s[i - 1] < 0.0f && s[i] >= 0.0f) ? 1 : 0;
    return (float) c / seconds;
}

float peak (const std::vector<float>& s)
{
    float m = 0;
    for (float v : s) m = std::max (m, std::abs (v));
    return m;
}
} // namespace

TEST_CASE ("a patch with no parameters is the DX7's initial voice", "[fm][patch]")
{
    const auto p = params (fmPatch ({}));
    CHECK (p.voice[134] == 0);       // algorithm 1
    CHECK (p.voice[5 * 21 + 16] == 99); // op1 at full output, the others silent
    CHECK (p.voice[0 * 21 + 16] == 0);
    CHECK (p.voice[5 * 21 + 18] == 1);  // frequency ratio 1
    CHECK (p.voice[5 * 21 + 20] == 7);  // detune centred
    CHECK (p.voice[144] == 24);         // transpose C3
    CHECK (p.note == 60);
}

TEST_CASE ("named parameters land where the DX7 keeps them; operators are numbered as on the DX7", "[fm][patch]")
{
    const auto p = params (fmPatch ({ { "algorithm", 5 },
                                      { "feedback", 7 },
                                      { "op6_freq_coarse", 3 },
                                      { "op1_eg_r1", 42 },
                                      { "pitch_eg_l1", 70 },
                                      { "note", 36 } }));
    CHECK (p.voice[134] == 4);           // shown 1..32, kept 0..31
    CHECK (p.voice[135] == 7);
    CHECK (p.voice[0 * 21 + 18] == 3);   // op6 comes first in a DX7 voice
    CHECK (p.voice[5 * 21 + 0] == 42);   // op1 last
    CHECK (p.voice[130] == 70);
    CHECK (p.note == 36);
}

TEST_CASE ("a parameter out of its DX7 range, or unknown, refuses the patch", "[fm][patch][robust]")
{
    CHECK_FALSE (fmParamsFromPatch (fmPatch ({ { "algorithm", 33 } })).has_value());
    CHECK_FALSE (fmParamsFromPatch (fmPatch ({ { "algorithm", 0 } })).has_value());
    CHECK_FALSE (fmParamsFromPatch (fmPatch ({ { "op3_eg_r1", 100 } })).has_value());
    CHECK_FALSE (fmParamsFromPatch (fmPatch ({ { "feedback", -1 } })).has_value());
    CHECK_FALSE (fmParamsFromPatch (fmPatch ({ { "op1_detune", 7.5f } })).has_value()); // whole numbers only
    CHECK_FALSE (fmParamsFromPatch (fmPatch ({ { "op7_eg_r1", 10 } })).has_value());
    CHECK_FALSE (fmParamsFromPatch (fmPatch ({ { "note", 128 } })).has_value());
    auto other = fmPatch ({});
    other.model = "dx9";
    CHECK_FALSE (fmParamsFromPatch (other).has_value());
}

TEST_CASE ("the table of FM parameters covers the whole DX7 voice, once each", "[fm][patch]")
{
    const auto& table = fmParamTable();
    CHECK (table.size() == 6 * 21 + 19 + 1); // operators, the voice's own, and the note
    std::vector<int> seen (156, 0);
    for (const auto& spec : table)
        if (spec.offset >= 0) ++seen[(std::size_t) spec.offset];
    for (int i = 0; i < 145; ++i)
    {
        INFO ("byte " << i);
        CHECK (seen[(std::size_t) i] == 1);
    }
}

TEST_CASE ("a single sine on op1 plays the note's pitch", "[fm][engine]")
{
    const auto s = play (params (sine (69.0f))); // A4
    REQUIRE (s.size() > (std::size_t) (0.2f * kRate));
    CHECK (crossingsPerSecond (s, 0.02f, 0.1f) == Catch::Approx (440.0).epsilon (0.03));
    const auto octave = play (params (sine (81.0f)));
    CHECK (crossingsPerSecond (octave, 0.02f, 0.1f) == Catch::Approx (880.0).epsilon (0.03));
}

TEST_CASE ("an FM sound is finite, audible, under -1 dBFS, without DC, and it ends", "[fm][engine]")
{
    const auto s = play (params (sine()));
    double sum = 0;
    for (float v : s)
    {
        REQUIRE (std::isfinite (v));
        sum += v;
    }
    CHECK (peak (s) > 0.1f);
    CHECK (peak (s) <= 0.89f);
    CHECK (std::abs (sum / (double) s.size()) <= 0.001);
    CHECK (s.size() < (std::size_t) (6.0f * kRate)); // it ended by itself
}

TEST_CASE ("the same hit gives the same samples; a harder hit is louder", "[fm][engine]")
{
    CHECK (play (params (sine())) == play (params (sine())));
    CHECK (peak (play (params (sine()), 0.3f)) < peak (play (params (sine()), 1.0f)));
}

TEST_CASE ("the macros: tune moves the pitch, level the loudness, tone the modulators", "[fm][engine][macros]")
{
    auto p = params (sine (69.0f));
    p.macros.tune = 0.75f; // half way up: +6 semitones
    CHECK (crossingsPerSecond (play (p), 0.02f, 0.1f)
           == Catch::Approx (440.0 * std::pow (2.0, 6.0 / 12.0)).epsilon (0.03));

    auto quiet = params (sine());
    quiet.macros.level = 0.25f;
    CHECK (peak (play (quiet)) < peak (play (params (sine()))));

    // Algorithm 1: op2 modulates op1. More tone = more modulator = more partials = more crossings.
    const auto fmTone = fmPatch ({ { "algorithm", 1 },
                                   { "note", 57 },
                                   { "op1_output_level", 99 },
                                   { "op2_output_level", 70 },
                                   { "op2_freq_coarse", 3 },
                                   { "op1_eg_l3", 0 },
                                   { "op1_eg_r3", 50 } });
    auto dark = params (fmTone), bright = params (fmTone);
    dark.macros.tone = 0.2f;
    bright.macros.tone = 0.8f;
    CHECK (crossingsPerSecond (play (dark), 0.02f, 0.1f) < crossingsPerSecond (play (bright), 0.02f, 0.1f));
}

TEST_CASE ("a held sustain level is still ended by the decay macro's guard", "[fm][engine]")
{
    // L3 = 99: on a DX7 this rings while the key is down. A drum hit has no key up: the guard ends it.
    auto held = params (fmPatch ({ { "algorithm", 32 }, { "op1_output_level", 99 } }));
    held.macros.decay = 0.2f;
    const auto s = play (held, 1.0f, 8.0f);
    CHECK (s.size() < (std::size_t) (3.0f * kRate));
}

TEST_CASE ("starting and playing an FM voice does not allocate", "[fm][engine][realtime]")
{
    prepareFmTables (kRate);
    const auto p = params (sine());
    FmEngine e;
    gAllocations = 0;
    gCounting = true;
    for (int hit = 0; hit < 5; ++hit)
    {
        e.start (1.0f, kRate, (std::uint32_t) hit, p);
        for (int i = 0; i < 2000; ++i) (void) e.next();
    }
    gCounting = false;
    CHECK (gAllocations.load() == 0);
}
