// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The internal sound as the plug-in uses it. Per audio block: beginBlock(),
// queue() a hit for each note with its sample offset, then render(). The board
// plays each hit at exactly its offset, for the pads that have a voice and
// route to the internal sound, and chokes the pads a hit names.
//
// No JUCE, no allocation, no lock: fixed arrays only.

#include "dp_model/def.hpp"
#include "dp_model/domain.hpp"
#include "dp_model/piece_mask.hpp"
#include "dp_synth/master_bus.hpp"
#include "dp_synth/pad_mix.hpp"
#include "dp_synth/voice.hpp"
#include "dp_synth/voice_bank.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace dp::synth
{

/** What one pad plays. */
struct PadVoice
{
    bool hasVoice{ false };
    VoiceParams params;
};

/** A kit's choke group as the audio thread reads it: a hit of one piece fades the others out. */
struct ChokeCut
{
    dp::PieceMask pieces;     // the pads it cuts
    dp::PieceMask cutters;    // the pads whose hits cut them; none: the group's own pads
    bool cutsItself{ false }; // a hit also cuts the ringing hits of its own piece
    float fadeMs{ 5.0f };
};

/** The strokes with another stick a pad may sound apart: Brush, Mallet. */
inline constexpr int kStickVoices = 2;

/**
 * @param a an articulation.
 * @return its slot in Voicing::sticks (Brush 0, Mallet 1), or -1 for a stroke with the stick.
 */
constexpr int stickVoice (dp::Articulation a) noexcept
{ return a == dp::Articulation::Brush ? 0 : (a == dp::Articulation::Mallet ? 1 : -1); }

/** What every pad plays, and which pads cut each other: published by the kit, read by the audio thread. */
struct Voicing
{
    static constexpr int kMaxChokeGroups = static_cast<int> (dp::kMaxKitChokeGroups);
    std::array<PadVoice, static_cast<std::size_t> (dp::kNumPieces)> pads;
    /** Each pad's brush and mallet sounds (stickVoice); none: the pad's own sound. */
    std::array<std::array<PadVoice, kStickVoices>, static_cast<std::size_t> (dp::kNumPieces)> sticks;
    std::array<ChokeCut, kMaxChokeGroups> chokes{};
    int chokeCount{ 0 };
};

class SoundBoard
{
public:
    static constexpr int kPads = dp::kNumPieces;
    static constexpr int kMaxHitsPerBlock = 256;

    /**
     * Set the sample rate, size the main output and silence everything. Allocates: not for the audio thread.
     * @param sampleRate Hz.
     * @param maxBlock the largest block expected (a longer one is played in pieces).
     */
    void prepare (float sampleRate, int maxBlock);

    /**
     * Where a pad sits in the mix. Call before render(); it also moves voices already sounding.
     * @param pad the pad index.
     * @param gain linear level, 1 = as the patch sounds.
     * @param pan 0 = hard left, 0.5 = centre, 1 = hard right. A side keeps its full level, the other fades.
     * @param reverbSend 0..1: how much of the pad (after its level, before its pan) goes to the reverb.
     */
    void setPadMix (int pad, float gain, float pan, float reverbSend = 0.0f) noexcept
    {
        const float p = pan < 0.0f ? 0.0f : (pan > 1.0f ? 1.0f : pan);
        bank_.setPadGain (pad, gain * std::min (1.0f, 2.0f * (1.0f - p)), gain * std::min (1.0f, 2.0f * p));
        bank_.setPadSend (pad, gain * std::min (1.0f, std::max (0.0f, reverbSend)));
    }

    /**
     * How a pad's next hits sound over its patch (the card's Tune, Decay, Tone). Audio thread, before render();
     * a hit already sounding keeps its sound.
     * @param pad the pad index; anything else is ignored.
     * @param tune 0..1, 0.5 = as the patch.
     * @param decay 0..1, 0.5 = as the patch.
     * @param tone 0..1, 0.5 = as the patch.
     */
    void setPadShape (int pad, float tune, float decay, float tone) noexcept
    {
        if (pad >= 0 && pad < kPads) shape_[static_cast<std::size_t> (pad)] = { tune, decay, tone };
    }

    /** How many outputs a board plays on (render with several outputs). */
    static constexpr int kOutputs = 16;

    /**
     * Every output's settings at once (reverb, compressor, volume, No effect). Audio thread, before render().
     * @param s the settings.
     */
    void setMaster (const MasterSettings& s) noexcept
    {
        for (int o = 0; o < kOutputs; ++o) setOutput (o, s);
    }

    /**
     * One output's settings. Audio thread, before render().
     * @param output 0-based; others are ignored.
     * @param s the settings.
     */
    void setOutput (int output, const MasterSettings& s) noexcept
    {
        if (output >= 0 && output < kOutputs) masters_[static_cast<std::size_t> (output)].apply (s);
    }

    /**
     * Which output a pad plays on and its send into the shared reverb. Audio thread, before render().
     * @param pad the pad index.
     * @param output 0-based, 0..kOutputs - 1.
     * @param shared 0..1, after its level.
     */
    void setPadOutput (int pad, int output, float shared) noexcept { bank_.setPadOutput (pad, output, shared); }

    /** The reverb every output's pads may send to, its return added to one output before its effects. */
    struct SharedReverb
    {
        bool on{ false };
        ReverbType type{ ReverbType::Room };
        float size{ 0.6f };
        float level{ 1.0f };
        int output{ 0 }; // 0-based
    };
    /**
     * The shared reverb. Audio thread, before render(); moves the reverb only when its type or size changed.
     * @param s the settings.
     */
    void setSharedReverb (const SharedReverb& s) noexcept;

    /** Forget the hits of the previous block. */
    void beginBlock() noexcept { count_ = 0; }

    /**
     * Queue a hit for the coming render().
     * @param pad the pad index (a dp::Piece ordinal); anything else is ignored.
     * @param velocity 0..1.
     * @param sampleOffset the sample in the block; clamped into the block.
     * @param chokeMask pads (bit = pad index) whose voices this hit cuts in 5 ms (the bridge's choke
     *        groups), e.g. an open hi-hat when the closed one plays. The kit's choke groups (Voicing::chokes)
     *        cut first, each at its own fade.
     * @param articulation how it is struck: a brush or mallet stroke plays the pad's sound for it.
     */
    void queue (int pad, float velocity, int sampleOffset, dp::PieceMask chokeMask = {},
                dp::Articulation articulation = dp::Articulation::Single) noexcept;

    /**
     * The sound of the whole block, through the main output (reverb, compressor, volume, limiter).
     * @param voicing what each pad plays.
     * @param internalOn the global switch: false plays no new hit (a ringing one finishes).
     * @param routeMask pads (bit = pad index) that route to the internal sound.
     * @param left left channel, n samples: silent on entry (a cleared buffer), the final sound on exit.
     * @param right right channel, n samples: the same.
     * @param n the number of samples.
     */
    void render (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, float* left, float* right,
                 int n) noexcept;

    /**
     * The sound of the whole block on each output (setPadOutput), each through its own effects; the
     * outputs no pad plays on cost nothing and are left as they are.
     * @param voicing what each pad plays.
     * @param internalOn the global switch.
     * @param routeMask pads that route to the internal sound.
     * @param outL kOutputs left channels, n samples each (null: that output is not heard), overwritten
     *        on the outputs in use.
     * @param outR kOutputs right channels.
     * @param n the number of samples.
     */
    void render (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, float* const* outL,
                 float* const* outR, int n) noexcept;

    /**
     * @param output 0-based.
     * @return whether a pad plays on it, or the shared reverb returns there.
     */
    bool outputInUse (int output) const noexcept
    { return bank_.outputInUse (output) || (shared_.on && shared_.output == output); }

    /**
     * The voices and the main output always run at this rate, whatever the host's: the drum models
     * are tuned at 48 kHz (DaisySP, after Plaits; msfa's envelopes), so a kit sounds the same at any
     * rate. At another host rate the sound is converted (a windowed sinc, low-passed under half the
     * slower rate), as VCV Rack runs the Mutable Instruments models.
     */
    static constexpr float kInternalRate = 48000.0f;

    /**
     * @return how many host samples the converted sound comes late (0 when the host runs at 48 kHz).
     * shortcut: not reported to the host (under 1 ms, against the MIDI it emits on time); report it
     * with setLatencySamples if the internal sound must line up with recorded audio to the sample.
     */
    int latency() const noexcept;

private:
    struct Hit
    {
        int pad;
        float velocity;
        int offset;
        dp::PieceMask chokeMask;
        int stick; // stickVoice of its articulation, -1: the stick
    };
    /**
     * The hits of one piece of internal time, at their internal sample (no conversion), on every
     * output: outputs `count` wide (1: every pad on the first).
     */
    void renderInternal (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, float* const* outL,
                         float* const* outR, int outputs, int n, const Hit* hits, int count) noexcept;
    /** Play the hits on `outputs` outputs: straight or through the conversion to the host rate. */
    void renderOutputs (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, float* const* outL,
                        float* const* outR, int outputs, int n) noexcept;
    /** The next kChunk internal samples into the ring, with the pending hits that fall in them. */
    void renderChunk (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, int outputs) noexcept;

    std::array<Hit, kMaxHitsPerBlock> hits_{};
    struct Shape
    { float tune{ 0.5f }, decay{ 0.5f }, tone{ 0.5f }; };
    std::array<Shape, kPads> shape_{};
    std::array<std::uint32_t, kPads> strikes_{}; // each pad's strikes: a sequential round robin's step
    int count_{ 0 };
    VoiceBank<Voice, 32> bank_;
    std::array<MasterBus, kOutputs> masters_; // each output's effects
    // One piece at a time, per output: its dry pair and its pads' reverb send; and the shared send.
    std::array<std::vector<float>, kOutputs> dryL_, dryR_, sendL_, sendR_;
    std::vector<float> sharedL_, sharedR_, sharedWetL_, sharedWetR_;
    Reverb sharedReverb_;
    SharedReverb shared_;
    bool sharedReady_{ false };
    int maxBlock_{ 0 };
    int outputs_{ 1 }; // how many outputs the current render plays on

    // The conversion to the host rate (only when it is not 48 kHz).
    static constexpr int kHalf = 16;                // taps on each side of the read point
    static constexpr int kChunk = 16;               // internal samples rendered at a time
    static constexpr int kDelay = kHalf + kChunk + 1; // a hit lands this far ahead: never in a rendered chunk
    static constexpr int kRing = 1024;              // internal samples kept (a power of two)
    static constexpr int kPhases = 512;             // rows of the kernel table, between two input samples
    struct Pending
    {
        std::int64_t frame;
        int pad;
        float velocity;
        dp::PieceMask chokeMask;
        int stick;
    };
    bool convert_{ false };
    double ratio_{ 1.0 };     // internal samples per host sample
    double clock_{ 0.0 };     // the internal time of the next host sample
    std::int64_t frontier_{ 0 }; // the next internal sample to render
    std::array<std::vector<float>, kOutputs> ringL_, ringR_, chunkL_, chunkR_; // per output
    std::vector<float> table_;
    std::array<Pending, 2 * kMaxHitsPerBlock> pending_{};
    int pendingCount_{ 0 };
};

} // namespace dp::synth
