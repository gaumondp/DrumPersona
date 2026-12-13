// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/fm_engine.hpp"

#include "msfa/synth.h"
#include "msfa/controllers.h"
#include "msfa/dx7note.h"
#include "msfa/exp2.h"
#include "msfa/freqlut.h"
#include "msfa/pitchenv.h"
#include "msfa/sin.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <new>
#include <type_traits>

namespace dp::synth
{
namespace
{
static_assert (std::is_trivially_copyable_v<Dx7Note>, "FmEngine copies its note as bytes");
static_assert (sizeof (Dx7Note) <= 2048, "FmEngine::kNoteBytes is too small for Dx7Note");
static_assert (alignof (Dx7Note) <= 16, "FmEngine aligns its note storage to 16");

Dx7Note& noteIn (unsigned char* storage) { return *std::launder (reinterpret_cast<Dx7Note*> (storage)); }

// Which operators of each algorithm reach the output (bit i = msfa operator i: op6 is 0,
// op1 is 5). Derived from the `algorithms` table of msfa's fm_core.cc: an operator is a
// carrier when its output bus is 0.
constexpr std::uint8_t kCarriers[32] = { 0x28, 0x28, 0x24, 0x24, 0x2a, 0x2a, 0x28, 0x28, 0x28, 0x24, 0x24,
                                         0x28, 0x28, 0x28, 0x28, 0x20, 0x20, 0x20, 0x26, 0x34, 0x36, 0x2e,
                                         0x36, 0x3e, 0x3e, 0x34, 0x34, 0x29, 0x3a, 0x39, 0x3e, 0x3f };

std::vector<FmParamSpec> buildTable()
{
    std::vector<FmParamSpec> t;
    // The 21 bytes of an operator, in DX7 voice order.
    const struct
    {
        const char* name;
        int min, max, def;
    } op[21] = { { "eg_r1", 0, 99, 99 },         { "eg_r2", 0, 99, 99 },          { "eg_r3", 0, 99, 99 },
                 { "eg_r4", 0, 99, 99 },         { "eg_l1", 0, 99, 99 },          { "eg_l2", 0, 99, 99 },
                 { "eg_l3", 0, 99, 99 },         { "eg_l4", 0, 99, 0 },           { "kbd_break_point", 0, 99, 39 },
                 { "kbd_left_depth", 0, 99, 0 }, { "kbd_right_depth", 0, 99, 0 }, { "kbd_left_curve", 0, 3, 0 },
                 { "kbd_right_curve", 0, 3, 0 }, { "kbd_rate_scaling", 0, 7, 0 }, { "amp_mod_sens", 0, 3, 0 },
                 { "velocity_sens", 0, 7, 0 },   { "output_level", 0, 99, 0 },    { "osc_mode", 0, 1, 0 },
                 { "freq_coarse", 0, 31, 1 },    { "freq_fine", 0, 99, 0 },       { "detune", 0, 14, 7 } };
    for (int n = 1; n <= 6; ++n)
        for (int i = 0; i < 21; ++i)
        {
            const int def = (n == 1 && i == 16) ? 99 : op[i].def; // the initial voice: op1 alone, at full level
            t.push_back ({ "op" + std::to_string (n) + "_" + op[i].name, op[i].min, op[i].max, def, (6 - n) * 21 + i });
        }
    const struct
    {
        const char* name;
        int min, max, def, offset;
    } voice[19] = { { "pitch_eg_r1", 0, 99, 99, 126 },      { "pitch_eg_r2", 0, 99, 99, 127 },
                    { "pitch_eg_r3", 0, 99, 99, 128 },      { "pitch_eg_r4", 0, 99, 99, 129 },
                    { "pitch_eg_l1", 0, 99, 50, 130 },      { "pitch_eg_l2", 0, 99, 50, 131 },
                    { "pitch_eg_l3", 0, 99, 50, 132 },      { "pitch_eg_l4", 0, 99, 50, 133 },
                    { "algorithm", 1, 32, 1, 134 },         { "feedback", 0, 7, 0, 135 },
                    { "osc_key_sync", 0, 1, 1, 136 },       { "lfo_speed", 0, 99, 35, 137 },
                    { "lfo_delay", 0, 99, 0, 138 },         { "lfo_pitch_mod_depth", 0, 99, 0, 139 },
                    { "lfo_amp_mod_depth", 0, 99, 0, 140 }, { "lfo_key_sync", 0, 1, 1, 141 },
                    { "lfo_wave", 0, 5, 0, 142 },           { "pitch_mod_sens", 0, 7, 3, 143 },
                    { "transpose", 0, 48, 24, 144 } };
    for (const auto& v : voice) t.push_back ({ v.name, v.min, v.max, v.def, v.offset });
    t.push_back ({ "note", 0, 127, 60, -1 });
    return t;
}

float clamp01 (float v) { return std::min (1.0f, std::max (0.0f, v)); }
} // namespace

const std::vector<FmParamSpec>& fmParamTable()
{
    static const std::vector<FmParamSpec> table = buildTable();
    return table;
}

bool fmIsCarrier (int algorithm, int op) noexcept
{
    if (op < 1 || op > 6) return false;
    const int alg = std::clamp (algorithm, 1, 32) - 1;
    return (kCarriers[alg] & (1 << (6 - op))) != 0; // bit i is msfa's operator i: op6 is 0, op1 is 5
}

std::optional<FmParams> fmParamsFromPatch (const dp::PatchDef& patch)
{
    if (patch.engine != dp::EngineKind::Fm || patch.model != "dx7") return std::nullopt;
    const auto& table = fmParamTable();
    FmParams out;
    out.macros = patch.macros;
    for (const auto& spec : table)
        if (spec.offset >= 0)
            out.voice[(std::size_t) spec.offset] = (std::uint8_t) (spec.name == "algorithm" ? spec.def - 1 : spec.def);
    for (const auto& entry : patch.params)
    {
        const auto& [name, value] = entry;
        const auto it = std::find_if (table.begin(), table.end(),
                                      [&entry] (const FmParamSpec& s) { return s.name == entry.first; });
        if (it == table.end()) return std::nullopt;
        if (value != std::floor (value) || value < (float) it->min || value > (float) it->max) return std::nullopt;
        const int v = (int) value;
        if (it->offset < 0)
            out.note = v;
        else
            out.voice[(std::size_t) it->offset] = (std::uint8_t) (name == "algorithm" ? v - 1 : v);
    }
    return out;
}

void prepareFmTables (float sampleRate)
{
    // shortcut: msfa keeps its tables in globals, one sample rate for the whole process. Two
    // instances at two rates would share the last one's; give each its own copy if that happens.
    static std::mutex mutex;
    static float prepared = 0.0f;
    const std::lock_guard<std::mutex> lock (mutex);
    if (prepared == sampleRate) return;
    if (prepared == 0.0f)
    {
        Exp2::init();
        Tanh::init();
        Sin::init();
    }
    Freqlut::init (sampleRate);
    PitchEnv::init (sampleRate);
    prepared = sampleRate;
}

void FmEngine::start (float velocity, float sampleRate, std::uint32_t, const Params& params)
{
    const auto& m = params.macros;
    const float accent = clamp01 (velocity);
    auto voice = params.voice;
    // Tone: the modulators (the operators that do not reach the output) up or down, up to 20 steps.
    const int alg = std::min<int> (voice[134], 31);
    const int toneSteps = (int) std::lround ((clamp01 (m.tone) - 0.5f) * 40.0f);
    for (int op = 0; op < 6; ++op)
    {
        auto& level = voice[(std::size_t) op * 21 + 16];
        if (! (kCarriers[alg] & (1 << op)) && level > 0)
            level = (std::uint8_t) std::clamp ((int) level + toneSteps, 0, 99);
    }
    // Decay (the pad card's stretch): every operator's decay rates, about 6.5 steps per doubling
    // (msfa's envelope speed doubles every few steps); the tail guard stretches with them below.
    const float stretch = std::min (8.0f, std::max (0.125f, params.decayStretch));
    const int rateSteps = (int) std::lround (-std::log2 (stretch) * 6.5f);
    for (int op = 0; op < 6; ++op)
        for (int r = 1; r <= 3; ++r)
        {
            auto& rate = voice[(std::size_t) op * 21 + (std::size_t) r];
            rate = (std::uint8_t) std::clamp ((int) rate + rateSteps, 0, 99);
        }
    const int midinote = std::clamp (params.note + (int) std::lround ((clamp01 (m.tune) - 0.5f) * 24.0f), 0, 127);
    const int dxVelocity = std::clamp ((int) std::lround (accent * 127.0f), 1, 127);
    auto* note = new (note_) Dx7Note{}; // a fresh, zeroed note in the engine's own storage: no allocation
    note->init (reinterpret_cast<const char*> (voice.data()), midinote, dxVelocity);

    gain_ = m.level * 2.0f * (0.25f + 0.75f * accent); // as CIRCUIT: level 0.5 is unity, a soft hit is quieter
    const float seconds = stretch * 1.5f * std::pow (2.0f, (clamp01 (m.decay) - 0.5f) * 2.0f); // under -60 dB by then
    guardDecay_ = std::exp (-6.9f / (seconds * sampleRate));
    guard_ = 1.0f;
    dcCoeff_ = 1.0f - 6.2831853f * 15.0f / sampleRate;
    dcIn_ = dcOut_ = 0.0f;
    windowLength_ = std::max (1, (int) (0.02f * sampleRate));
    windowAge_ = 0;
    windowPeak_ = 0.0f;
    age_ = 0;
    minSamples_ = (int) (0.02f * sampleRate);
    maxSamples_ = (int) (2.0f * seconds * sampleRate);
    pos_ = kBlock; // the first next() computes a block
    done_ = false;
}

float FmEngine::next()
{
    if (done_) return 0.0f;
    if (pos_ >= kBlock)
    {
        static const Controllers centred = [] {
            Controllers c{};
            c.values_[kControllerPitch] = 0x2000; // no pitch bend
            return c;
        }();
        std::fill (block_, block_ + kBlock, 0);
        noteIn (note_).compute (block_, 1 << 23, 0, &centred); // no LFO: a drum hit has none
        pos_ = 0;
    }
    const float s = (float) block_[pos_++] * (1.0f / 268435456.0f); // msfa's full scale is 2^28 (synth_unit.cc)
    const float blocked = s - dcIn_ + dcCoeff_ * dcOut_;
    dcIn_ = s;
    dcOut_ = blocked;
    guard_ *= guardDecay_;
    const float out = 0.89f * std::tanh (blocked * gain_ * guard_ / 0.89f); // under -1 dBFS, as CIRCUIT

    windowPeak_ = std::max (windowPeak_, std::abs (out));
    if (++windowAge_ >= windowLength_)
    {
        if (age_ > minSamples_ && windowPeak_ < 0.0007f) done_ = true;
        windowAge_ = 0;
        windowPeak_ = 0.0f;
    }
    if (++age_ >= maxSamples_) done_ = true;
    return out;
}

} // namespace dp::synth
