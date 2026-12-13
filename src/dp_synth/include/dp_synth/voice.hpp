// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// One sounding voice of a pad's patch (an FM voice or a SoundFont hit), with the pad card's Tune
// and Tone over it. The voice bank holds these; a patch becomes VoiceParams once, off the audio thread.

#include "dp_synth/fm_engine.hpp"
#include "dp_synth/sfz_kit.hpp"
#include "dp_synth/soundfont.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <variant>

namespace dp::synth
{

/** What a pad plays: the engine and that engine's parameters. */
struct VoiceParams
{
    dp::EngineKind engine{ dp::EngineKind::Fm };
    FmParams fm;
    SampleParams sample; // SoundFont
    // The pad card's Tune and Tone, the same for every engine; at their defaults the voice is
    // exactly its patch (no resampling, no filter).
    float speed{ 1.0f }; // played this much faster: higher and shorter, as a sampler (0.5 .. 2)
    float tilt{ 0.5f };  // 0 darker .. 0.5 as it is .. 1 brighter
};

/**
 * The pad card's Decay, whatever the engine.
 * @param p the voice.
 * @param stretch the sound's length times this (decayStretch of the card).
 */
inline void setDecayStretch (VoiceParams& p, float stretch) noexcept
{ p.fm.decayStretch = p.sample.decayStretch = stretch; }

/**
 * The voice parameters a patch stands for.
 * @param patch a patch of any engine.
 * @return its parameters, or nullopt when its engine is not built yet or the patch is not valid for it.
 */
inline std::optional<VoiceParams> voiceParamsFromPatch (const dp::PatchDef& patch)
{
    VoiceParams v;
    v.engine = patch.engine;
    switch (patch.engine)
    {
        case dp::EngineKind::Fm:
            if (auto f = fmParamsFromPatch (patch))
            {
                v.fm = *f;
                return v;
            }
            return std::nullopt;
        case dp::EngineKind::SoundFont:
        case dp::EngineKind::Sfz:
            if (auto s = patch.engine == dp::EngineKind::Sfz ? sampleParamsFromSfzPatch (patch)
                                                             : sampleParamsFromPatch (patch))
            {
                v.sample = *s;
                return v;
            }
            return std::nullopt;
    }
    return std::nullopt;
}

class Voice
{
public:
    using Params = VoiceParams;

    void start (float velocity, float sampleRate, std::uint32_t seed, const Params& p)
    {
        if (p.engine == dp::EngineKind::SoundFont || p.engine == dp::EngineKind::Sfz)
            engine_.emplace<SampleEngine>().start (velocity, sampleRate, seed, p.sample);
        else
            engine_.emplace<FmEngine>().start (velocity, sampleRate, seed, p.fm);
        // Tune: read the engine at another speed (4-point Hermite between its samples). A sample
        // patch's own Tune too, on the FM scale (an octave either way over 0..1; FM shifts its
        // note instead), times the card's; the two together stay within an octave either way.
        float rate = p.speed;
        if (p.engine == dp::EngineKind::SoundFont || p.engine == dp::EngineKind::Sfz)
            rate *= std::pow (2.0f, (std::min (1.0f, std::max (0.0f, p.sample.macros.tune)) - 0.5f) * 2.0f);
        speed_ = std::min (2.0f, std::max (0.5f, rate));
        varispeed_ = speed_ != 1.0f;
        hist_[0] = hist_[1] = hist_[2] = hist_[3] = 0.0f;
        frac_ = 1.0f; // the first next() pulls the first sample
        zerosIn_ = 0;
        // shortcut: no anti-alias filter when played faster; the highs of a hat a fifth up and more
        // can fold down. Filter before reading if it is heard.
        // Tone: below 0.5 a low-pass from 20 kHz down to 600 Hz; above it, the band over 1.5 kHz up to +6 dB.
        const float t = std::min (1.0f, std::max (0.0f, p.tilt));
        tiltOn_ = std::abs (t - 0.5f) > 1e-4f;
        lp_ = 0.0f;
        if (t < 0.5f)
        {
            const float hz = 20000.0f * std::pow (600.0f / 20000.0f, (0.5f - t) * 2.0f);
            coeff_ = 1.0f - std::exp (-6.2831853f * std::min (hz, 0.45f * sampleRate) / sampleRate);
            boost_ = -1.0f; // the low-pass alone
        }
        else
        {
            coeff_ = 1.0f - std::exp (-6.2831853f * 1500.0f / sampleRate);
            boost_ = (t - 0.5f) * 2.0f; // the highs added once more at 1: +6 dB
        }
    }

    float next()
    {
        float s = varispeed_ ? readFaster() : engineNext();
        if (tiltOn_)
        {
            lp_ += coeff_ * (s - lp_);
            if (boost_ < 0.0f)
                s = lp_;
            else
                s = s + boost_ * (s - lp_);
            // The brighter side can pass full scale: hold it under -1 dBFS, as the engines do.
            s = std::min (0.89f, std::max (-0.89f, s));
        }
        return s;
    }

    bool done() const
    {
        const bool engineDone = std::visit ([] (const auto& e) { return e.done(); }, engine_);
        return engineDone && (! varispeed_ || zerosIn_ >= 4);
    }

private:
    float engineNext()
    {
        return std::visit ([] (auto& e) { return e.next(); }, engine_);
    }

    float readFaster()
    {
        frac_ += speed_;
        while (frac_ >= 1.0f)
        {
            frac_ -= 1.0f;
            const bool ended = std::visit ([] (const auto& e) { return e.done(); }, engine_);
            hist_[0] = hist_[1];
            hist_[1] = hist_[2];
            hist_[2] = hist_[3];
            hist_[3] = ended ? 0.0f : engineNext();
            if (ended) ++zerosIn_;
        }
        // 4-point, 3rd-order Hermite between hist_[1] and hist_[2].
        const float x = frac_, a = hist_[0], b = hist_[1], c = hist_[2], d = hist_[3];
        const float c1 = 0.5f * (c - a);
        const float c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
        const float c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * x + c2) * x + c1) * x + b;
    }

    std::variant<FmEngine, SampleEngine> engine_;
    float speed_{ 1.0f }, frac_{ 1.0f };
    bool varispeed_{ false }, tiltOn_{ false };
    float hist_[4]{};
    int zerosIn_{ 0 };
    float lp_{ 0.0f }, coeff_{ 0.0f }, boost_{ 0.0f };
};

} // namespace dp::synth
