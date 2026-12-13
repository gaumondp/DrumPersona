// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The reverb of the main output: plate, room or hall, built on Freeverb3 the way
// Dragonfly Reverb uses it (src/dp_synth/third_party/freeverb3):
//   plate = nrevb;  room = earlyref + progenitor2;  hall = earlyref + zrev2.
// Wet only: the caller mixes it with the dry sound. prepare() allocates (call it
// off the audio thread); process(), setType() and setSize() do not.

#include <memory>
#include <vector>

namespace dp::synth
{

enum class ReverbType
{
    Plate,
    Room,
    Hall
};

class Reverb
{
public:
    Reverb();
    ~Reverb();
    Reverb (const Reverb&) = delete;
    Reverb& operator= (const Reverb&) = delete;

    /**
     * Size every delay line for the rate and the largest block. Allocates: not on the audio thread.
     * @param sampleRate Hz.
     * @param maxBlock the largest block process() will usually get (a longer one is cut in pieces).
     */
    void prepare (float sampleRate, int maxBlock);

    /**
     * Choose the reverb. The new one starts empty: the old tail is cut.
     * @param type plate, room or hall.
     */
    void setType (ReverbType type) noexcept;

    /** @return the reverb in use. */
    ReverbType type() const noexcept { return type_; }

    /**
     * How long it rings, 0..1 (the time it takes to fade by 60 dB, per type).
     * @param size 0 = short, 1 = long.
     */
    void setSize (float size) noexcept;

    /**
     * The wet sound of a stereo input.
     * @param inL left input, n samples.
     * @param inR right input, n samples.
     * @param outL left output, n samples (written, not added to).
     * @param outR right output, n samples.
     * @param n the number of samples.
     */
    void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept;

    /**
     * Seconds to fade by 60 dB for a type and a size.
     * @param type the reverb.
     * @param size 0..1.
     * @return the decay time.
     */
    static float decaySeconds (ReverbType type, float size) noexcept;

private:
    void processChunk (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept;

    struct Engines; // the Freeverb3 objects, kept out of this header
    std::unique_ptr<Engines> fv_;
    std::vector<float> inL_, inR_, earlyL_, earlyR_, lateInL_, lateInR_;
    int maxBlock_{ 0 };
    ReverbType type_{ ReverbType::Plate };
    float size_{ 0.5f };
};

} // namespace dp::synth
