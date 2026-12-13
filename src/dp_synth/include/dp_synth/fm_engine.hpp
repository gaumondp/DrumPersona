// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The FM engine: a DX7-style voice (6 operators, 32 algorithms, 4-stage
// envelopes) on msfa, Google's DX7 emulation (src/dp_synth/third_party/msfa).
// A patch names the DX7 parameters (fmParamTable); one FmEngine plays one hit.
// It owns no heap memory and gives the same samples for the same hit.

#include "dp_model/patch.hpp"

// msfa is not included here: its headers define macros (N, LG_N) that break other code
// (JUCE). The note lives in raw storage, built and checked in fm_engine.cpp.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dp::synth
{

/** One FM parameter as a patch names it, and where it lives in a DX7 voice. */
struct FmParamSpec
{
    std::string name; // e.g. "op1_eg_r1", "algorithm", "note"
    int min, max, def;
    int offset; // the byte of the 156-byte DX7 voice; -1 for "note", which is ours
};

/**
 * Every FM parameter: 21 per operator (op1..op6, numbered as on the DX7), the voice's
 * own 19, and the note a hit plays. The one table the loader, the tests and a future
 * editor use (SE-16.5).
 * @return the table.
 */
const std::vector<FmParamSpec>& fmParamTable();

/**
 * Whether an operator reaches the output in an algorithm (a carrier) or only modulates others.
 * @param algorithm 1..32, as on the DX7 (held in range).
 * @param op 1..6, as on the DX7.
 * @return true for a carrier.
 */
bool fmIsCarrier (int algorithm, int op) noexcept;

/** What makes one FM sound differ from another. */
struct FmParams
{
    std::array<std::uint8_t, 156> voice{}; // a DX7 voice, unpacked, operators 6..1 then the rest
    int note{ 60 };                        // the MIDI note a hit plays
    dp::MacroSet macros;
    float decayStretch{ 1.0f }; // the pad card's Decay over the patch: the sound's length times this (1 = as the patch)
};

/**
 * The engine parameters a patch stands for.
 * @param patch a patch of any engine.
 * @return its parameters, or nullopt when it is not a "dx7" FM patch, or a parameter is
 *         unknown, not a whole number, or out of its DX7 range.
 */
std::optional<FmParams> fmParamsFromPatch (const dp::PatchDef& patch);

/**
 * Build the tables msfa computes with, for a sample rate. Not for the audio thread:
 * call it from prepare(). A second call at the same rate does nothing.
 * @param sampleRate Hz.
 */
void prepareFmTables (float sampleRate);

class FmEngine
{
public:
    using Params = FmParams;

    /**
     * Strike: one DX7 note. prepareFmTables must have run for this rate.
     * @param velocity 0..1.
     * @param sampleRate Hz.
     * @param seed unused (FM has no noise); kept for the engine interface.
     * @param params the voice and macros.
     */
    void start (float velocity, float sampleRate, std::uint32_t seed, const Params& params);

    /** @return the next mono sample. */
    float next();

    /** @return true once the sound has died away. */
    bool done() const { return done_; }

private:
    static constexpr int kBlock = 64; // msfa's N
    static constexpr int kNoteBytes = 2048; // room for msfa's Dx7Note (checked in fm_engine.cpp)
    alignas (16) unsigned char note_[kNoteBytes]{}; // a Dx7Note: plain data, so copying the engine copies it
    alignas (16) std::int32_t block_[kBlock]{};
    int pos_{ kBlock };
    float gain_{ 1.0f };
    float guardDecay_{ 1.0f }, guard_{ 1.0f };
    float dcIn_{ 0.0f }, dcOut_{ 0.0f }, dcCoeff_{ 0.998f };
    float windowPeak_{ 0.0f };
    int windowLength_{ 960 }, windowAge_{ 0 };
    int age_{ 0 }, minSamples_{ 0 }, maxSamples_{ 0 };
    bool done_{ true };
};

} // namespace dp::synth
