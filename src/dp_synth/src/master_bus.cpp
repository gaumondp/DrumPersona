// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/master_bus.hpp"

#include "dp_model/num.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace dp::synth
{
namespace
{
float clampf (float v, float lo, float hi) { return std::min (hi, std::max (lo, v)); }

float dbToGain (float db) { return db <= kMinMasterDb ? 0.0f : std::pow (10.0f, db / 20.0f); }

/**
 * The safety limiter: the sample as it is up to the knee, then bent so it never reaches full scale.
 * Instant (no look-ahead, so no latency).
 */
/** Where the limiter holds the peaks: -0.5 dB, under the bend's knee. */
constexpr float kLimitCeiling = 0.944f;

float limit (float x)
{
    constexpr float knee = 0.95f, room = 1.0f - knee - 0.001f;
    const float a = std::abs (x);
    if (a <= knee) return x;
    const float bent = knee + room * std::tanh ((a - knee) / room);
    return x < 0.0f ? -bent : bent;
}

std::vector<std::string> fields (const std::string& text)
{
    std::vector<std::string> out;
    std::size_t from = 0;
    for (;;)
    {
        const auto at = text.find (':', from);
        out.push_back (text.substr (from, at == std::string::npos ? std::string::npos : at - from));
        if (at == std::string::npos) return out;
        from = at + 1;
    }
}
} // namespace

std::string masterSettingsToString (const MasterSettings& s)
{
    return std::string (s.noEffect ? "1" : "0") + ':' + dp::formatNumber (s.compressor) + ':'
        + std::to_string ((int) s.reverbType) + ':' + dp::formatNumber (s.reverbSize) + ':'
        + dp::formatNumber (s.reverbLevel) + ':' + dp::formatNumber (s.volumeDb);
}

MasterSettings parseMasterSettings (const std::string& text)
{
    MasterSettings s;
    const auto f = fields (text);
    if (f.size() != 6) return s;
    s.noEffect = f[0] == "1";
    if (const auto v = dp::parseNumber (f[1])) s.compressor = clampf (*v, 0.0f, 1.0f);
    if (const auto t = dp::parseInt (f[2]); t && *t >= 0 && *t <= 3) s.reverbType = (ReverbType) *t;
    if (const auto v = dp::parseNumber (f[3])) s.reverbSize = clampf (*v, 0.0f, 1.0f);
    if (const auto v = dp::parseNumber (f[4])) s.reverbLevel = clampf (*v, 0.0f, 1.0f);
    if (const auto v = dp::parseNumber (f[5])) s.volumeDb = clampf (*v, kMinMasterDb, kMaxMasterDb);
    return s;
}

void MasterBus::prepare (float sampleRate, int maxBlock)
{
    rate_ = sampleRate;
    maxBlock_ = std::max (1, maxBlock);
    reverb_.prepare (sampleRate, maxBlock_);
    wetL_.assign ((std::size_t) maxBlock_, 0.0f);
    wetR_.assign ((std::size_t) maxBlock_, 0.0f);
    attack_ = std::exp (-1.0f / (0.005f * sampleRate));  // 5 ms
    release_ = std::exp (-1.0f / (0.120f * sampleRate)); // 120 ms
    smooth_ = std::exp (-1.0f / (0.010f * sampleRate));  // 10 ms for the volume
    limitRelease_ = std::exp (-1.0f / (0.080f * sampleRate)); // 80 ms: the level comes back after a hit
    envelope_ = 0.0f;
    limitGain_ = 1.0f;
    gain_ = dbToGain (s_.volumeDb);
    reverbReady_ = false;
    playing_ = false;
    apply (s_);
}

void MasterBus::apply (const MasterSettings& s) noexcept
{
    if (! reverbReady_ || s.reverbType != s_.reverbType) reverb_.setType (s.reverbType);
    if (! reverbReady_ || s.reverbSize != s_.reverbSize) reverb_.setSize (s.reverbSize);
    reverbReady_ = true;
    s_ = s;
    if (! playing_) gain_ = dbToGain (s.volumeDb); // nothing sounded yet: no click to avoid, take it at once
}

void MasterBus::process (float* left, float* right, float* sendL, float* sendR, int n) noexcept
{
    if (maxBlock_ <= 0) return; // not prepared: leave the dry sound as it is
    playing_ = true;
    const bool effects = ! s_.noEffect;
    const float target = dbToGain (s_.volumeDb);
    // The compressor: a threshold from -6 dB down to -24 dB and a ratio from 1:1 up to 6:1.
    const float amount = clampf (s_.compressor, 0.0f, 1.0f);
    const float thresholdDb = -6.0f - 18.0f * amount;
    const float ratio = 1.0f + 5.0f * amount;
    const bool compress = effects && amount > 0.0f;

    for (int at = 0; at < n; at += maxBlock_)
    {
        const int len = std::min (maxBlock_, n - at);
        float* l = left + at;
        float* r = right + at;
        if (effects && s_.reverbLevel > 0.0f)
        {
            reverb_.process (sendL + at, sendR + at, wetL_.data(), wetR_.data(), len);
            if (! reverb_.silent()) // nothing left in the reverb: nothing to add
                for (int i = 0; i < len; ++i)
                {
                    l[i] += s_.reverbLevel * wetL_[(std::size_t) i];
                    r[i] += s_.reverbLevel * wetR_[(std::size_t) i];
                }
        }
        for (int i = 0; i < len; ++i)
        {
            float g = 1.0f;
            if (compress)
            {
                const float level = std::max (std::abs (l[i]), std::abs (r[i])); // linked: the stereo image holds
                envelope_ =
                    level > envelope_ ? level + attack_ * (envelope_ - level) : level + release_ * (envelope_ - level);
                const float overDb = 20.0f * std::log10 (std::max (envelope_, 1e-6f)) - thresholdDb;
                if (overDb > 0.0f) g = std::pow (10.0f, -(overDb - overDb / ratio) / 20.0f);
            }
            gain_ = target + smooth_ * (gain_ - target);
            // The limiter rides the level: it drops at once to what keeps the peak under the
            // ceiling and comes back over 80 ms, both channels together, so a loud hit is turned
            // down, not squared off. The bend after it only catches what the release lets through.
            const float a = l[i] * g * gain_, b = r[i] * g * gain_;
            const float level = std::max (std::abs (a), std::abs (b));
            const float wanted = level > kLimitCeiling ? kLimitCeiling / level : 1.0f;
            limitGain_ = wanted < limitGain_ ? wanted : wanted + limitRelease_ * (limitGain_ - wanted);
            l[i] = limit (a * limitGain_);
            r[i] = limit (b * limitGain_);
        }
    }
}

} // namespace dp::synth
