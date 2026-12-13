// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The main output of the internal sound. Per block:
//   dry + reverb(send) * reverbLevel -> compressor -> volume -> limiter (it turns the level down
//   over a loud moment, then a soft bend for what still gets through).
// "No effect" skips the reverb and the compressor: only the volume and the
// limiter stay (the limiter protects ears and host, it does not colour the
// sound below full scale). prepare() allocates; process() and apply() do not.

#include "dp_synth/reverb.hpp"

#include <string>

namespace dp::synth
{

inline constexpr float kMinMasterDb = -30.0f; // the bottom of the fader: silence (lower is not heard)
inline constexpr float kMaxMasterDb = 6.0f;

struct MasterSettings
{
    bool noEffect{ false };
    float compressor{ 0.0f };  // 0 = off .. 1 = strong
    ReverbType reverbType{ ReverbType::Room };
    float reverbSize{ 0.4f };  // 0..1, how long it rings
    float reverbLevel{ 0.3f }; // 0..1, the wet sound joining the dry one
    float volumeDb{ 0.0f };    // kMinMasterDb..kMaxMasterDb
};

/** The settings as project text ("noEffect:compressor:type:size:level:volumeDb"). */
std::string masterSettingsToString (const MasterSettings& s);

/**
 * The settings from project text. A value out of range is held at its limit; anything unreadable is the default.
 * @param text what masterSettingsToString wrote (or anything).
 * @return the settings.
 */
MasterSettings parseMasterSettings (const std::string& text);

class MasterBus
{
public:
    /**
     * Size the reverb and the buffers. Allocates: not on the audio thread.
     * @param sampleRate Hz.
     * @param maxBlock the largest block expected (a longer one is processed in pieces).
     */
    void prepare (float sampleRate, int maxBlock);

    /**
     * Take new settings (the audio thread, once per block). Moves the reverb only when its settings changed.
     * @param s the settings.
     */
    void apply (const MasterSettings& s) noexcept;

    /**
     * Mix and finish a block, in place.
     * @param left dry left in, final left out.
     * @param right dry right in, final right out.
     * @param sendL the pads' reverb send, left (read; may be changed).
     * @param sendR the pads' reverb send, right.
     * @param n the number of samples.
     */
    void process (float* left, float* right, float* sendL, float* sendR, int n) noexcept;

private:
    Reverb reverb_;
    std::vector<float> wetL_, wetR_;
    MasterSettings s_;
    bool reverbReady_{ false };
    bool playing_{ false }; // a block went through since prepare(): a volume change now glides
    int maxBlock_{ 0 };
    float rate_{ 48000.0f };
    float envelope_{ 0.0f };   // the compressor's level follower
    float limitGain_{ 1.0f };  // the limiter's level: 1 untouched, lower over a loud moment
    float limitRelease_{ 0.0f }; // how fast it comes back
    float gain_{ 1.0f };       // the volume, smoothed so a move does not click
    float attack_{ 0.0f }, release_{ 0.0f }, smooth_{ 0.0f };
};

} // namespace dp::synth
