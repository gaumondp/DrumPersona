// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// A pad's place in the mix, as the project keeps it: where its hits go (the
// internal sound, MIDI, or both), how loud, and where between the speakers.
// Pure data and text: no JUCE.

#include "dp_model/domain.hpp"
#include "dp_model/patch.hpp"

#include <array>
#include <string>

namespace dp::synth
{

inline constexpr float kMinPadDb = -30.0f; // the bottom of the fader: silence (lower is not heard in a mix)
inline constexpr float kMaxPadDb = 6.0f;

struct PadMixEntry
{
    bool internal{ true };
    bool midi{ true };
    float levelDb{ 0.0f }; // kMinPadDb..kMaxPadDb
    float pan{ 0.5f };     // 0 left .. 1 right
    float reverbSend{ 0.0f }; // 0..1, how much goes to the reverb
    // The pad's sound, over its patch: 0..1, 0.5 = as the patch sounds (see shapedMacros).
    float tune{ 0.5f };
    float decay{ 0.5f };
    float tone{ 0.5f };
};

/**
 * How fast a card's Tune plays the sound: half speed (an octave down) at 0, as the patch at 0.5,
 * twice (an octave up) at 1. As a sampler, the sound gets shorter as it gets higher.
 * @param card the card's Tune, 0..1 (held in range).
 * @return the speed.
 */
float tuneSpeed (float card) noexcept;

/**
 * How much a card's Decay stretches the sound: a quarter as long at 0, as the patch at 0.5, four times at 1.
 * Kept apart from the patch's decay macro, so a patch's sound at 0.5 stays exactly its own.
 * @param card the card's Decay, 0..1 (held in range).
 * @return the factor on the sound's length.
 */
float decayStretch (float card) noexcept;

/**
 * The level a pad starts at in the mixer: cymbals 7.5 dB down and hi-hats 3 dB down,
 * so the drums sit on top of them; every other pad at 0 dB.
 * @param piece the pad.
 * @return its default level in dB.
 */
float defaultPadLevelDb (dp::Piece piece) noexcept;

/**
 * A pad's mix as it starts: both routes, its default level, in the centre, dry.
 * @param piece the pad.
 * @return the entry.
 */
PadMixEntry defaultPadMix (dp::Piece piece) noexcept;

struct PadMixState
{
    PadMixState()
    {
        for (std::size_t i = 0; i < pads.size(); ++i) pads[i] = defaultPadMix (static_cast<dp::Piece> (i));
    }
    std::array<PadMixEntry, static_cast<std::size_t> (dp::kNumPieces)> pads;
};

/**
 * The linear gain of a level.
 * @param levelDb dB; at or below kMinPadDb the pad is silent.
 * @return the gain (1 at 0 dB, 0 at the bottom of the range).
 */
float padGain (float levelDb) noexcept;

/**
 * The mix as text for the project: "pad:internal:midi:levelDb:pan:reverbSend:tune:decay:tone;..." for the pads that differ from the default.
 * @param mix the mix.
 * @return the text, empty when nothing differs.
 */
std::string padMixToString (const PadMixState& mix);

/**
 * The mix from project text. Anything unreadable leaves that pad at its default; a value out of range is held at its limit.
 * @param text what padMixToString wrote (or anything).
 * @return the mix.
 */
PadMixState parsePadMix (const std::string& text);

} // namespace dp::synth
