// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The reverb of the main output: plate, room, hall or gated, built on Freeverb3 the way
// Dragonfly Reverb uses it (src/dp_synth/third_party/freeverb3):
//   plate = nrevb;  room = earlyref + progenitor2;  hall = earlyref + zrev2;
//   gated = the room, cut by a gate that a hit opens (the size is how long it stays open).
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
    Hall,
    Gated // a room cut short by a gate: the size is the length of the gate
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
     * @param type plate, room, hall or gated.
     */
    void setType (ReverbType type) noexcept;

    /** @return the reverb in use. */
    ReverbType type() const noexcept { return type_; }

    /**
     * How long it rings, 0..1 (the time it takes to fade by 60 dB, per type).
     * @param size 0 = short, 1 = long (for the gated reverb: the length of its gate, 80 ms to 500 ms).
     */
    void setSize (float size) noexcept;

    /**
     * @return whether the last process() wrote only zeros without running the reverb: its input had been silent
     *         for the whole tail (tailSeconds, under -140 dB), so nothing was left to hear. The caller may skip
     *         mixing the wet sound in.
     */
    bool silent() const noexcept { return silent_; }

    /**
     * The wet sound of a stereo input. Once the input has been exactly zero for the whole tail, the reverb is
     * not run (the output is zeros, silent() is true) until sound comes in again: no sound is lost, the tail
     * has already faded under -140 dB.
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

    /**
     * How long after its last sound the reverb still has anything to say: the time its tail takes to
     * fall under -140 dB (measured: the room, at its short sizes, rings longer than its decay time says).
     * @param type the reverb.
     * @param size 0..1.
     * @return seconds.
     */
    static float tailSeconds (ReverbType type, float size) noexcept;

private:
    /** The room's decay: its own per size, a fixed dense one for the gated reverb. */
    void setRoomDecay() noexcept;
    /** The gated reverb's chunk (input already copied to inL_/inR_): the room, then the gate on its output. */
    void processGated (float* outL, float* outR, int n) noexcept;
    /** The wait before a silent input means a silent output, in samples (tailSeconds). */
    void setTailSamples() noexcept;
    void processChunk (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept;

    struct Engines; // the Freeverb3 objects, kept out of this header
    std::unique_ptr<Engines> fv_;
    std::vector<float> inL_, inR_, earlyL_, earlyR_, lateInL_, lateInR_;
    int maxBlock_{ 0 };
    ReverbType type_{ ReverbType::Plate };
    float size_{ 0.5f };
    float rate_{ 48000.0f };
    long tailSamples_{ 0 };    // how long the input stays zero before the reverb is silent
    long silentSamples_{ 0 };  // how long it has been zero
    bool silent_{ false };
    long gateHold_{ 0 };       // samples the gate stays open after the last hit
    float gateGain_{ 0.0f };   // 0 closed, 1 open
};

} // namespace dp::synth
