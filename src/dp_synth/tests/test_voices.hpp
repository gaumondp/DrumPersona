// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// A few FM voices for the tests that need a sound but not a shipped one: a low kick, a
// noise snare, a closed and an open hat (a noise chain, each operator modulating the next
// at full level). They do not change when the shipped kits do.

#include "dp_synth/fm_engine.hpp"
#include "dp_synth/voice.hpp"

#include <string>
#include <utility>
#include <vector>

namespace dp::synth::test
{

enum class TestVoice
{
    Kick,
    Snare,
    HatClosed,
    HatOpen
};

/**
 * The parameters of a noise chain on algorithm 1: op3 on top of op4..op6 at full level.
 * @param note the MIDI note.
 * @param r2 op3's decay rate (lower is longer).
 * @return the patch parameters.
 */
inline std::vector<std::pair<std::string, float>> noiseChain (float note, float r2)
{
    std::vector<std::pair<std::string, float>> p{
        { "algorithm", 1 },         { "note", note },    { "feedback", 7 },   { "op1_output_level", 0 },
        { "op3_output_level", 99 }, { "op3_eg_r1", 99 }, { "op3_eg_r2", r2 }, { "op3_eg_r3", 99 },
        { "op3_eg_r4", 99 },        { "op3_eg_l1", 99 }, { "op3_eg_l2", 0 },  { "op3_eg_l3", 0 },
        { "op3_eg_l4", 0 }
    };
    const float coarse[] = { 7, 13, 19 }, fine[] = { 31, 17, 41 };
    for (int i = 0; i < 3; ++i)
    {
        const auto op = "op" + std::to_string (4 + i) + "_";
        for (const char* k : { "output_level", "eg_r1", "eg_r2", "eg_r3", "eg_r4", "eg_l1", "eg_l2", "eg_l3" })
            p.emplace_back (op + k, 99.0f);
        p.emplace_back (op + "eg_l4", 0.0f);
        p.emplace_back (op + "freq_coarse", coarse[i]);
        p.emplace_back (op + "freq_fine", fine[i]);
    }
    return p;
}

/**
 * A test voice.
 * @param v which one.
 * @return its parameters (always valid).
 */
inline VoiceParams testVoice (TestVoice v)
{
    dp::PatchDef p;
    p.engine = dp::EngineKind::Fm;
    p.model = "dx7";
    switch (v)
    {
        case TestVoice::Kick:
            p.params = { { "algorithm", 5 },         { "note", 33 },        { "op1_output_level", 99 },
                         { "op1_eg_r2", 55 },        { "op1_eg_l3", 0 },    { "op1_eg_l2", 0 },
                         { "op2_output_level", 72 }, { "op2_eg_r2", 80 },   { "op2_eg_l2", 0 },
                         { "op2_eg_l3", 0 },         { "pitch_eg_r1", 72 }, { "pitch_eg_l1", 50 },
                         { "pitch_eg_l2", 50 },      { "pitch_eg_l3", 50 }, { "pitch_eg_l4", 86 } };
            break;
        case TestVoice::Snare:     p.params = noiseChain (50, 60); break;
        case TestVoice::HatClosed: p.params = noiseChain (96, 72); break;
        case TestVoice::HatOpen:   p.params = noiseChain (96, 45); break;
    }
    VoiceParams out;
    out.engine = dp::EngineKind::Fm;
    out.fm = *fmParamsFromPatch (p);
    return out;
}

} // namespace dp::synth::test
