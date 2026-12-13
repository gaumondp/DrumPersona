// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// A fixed set of voices for the audio thread. No allocation, no lock, no
// exception: everything lives in the bank, sized at compile time.
//
// An Engine is a small value type (it owns no heap memory) with
//     using Params = ...;      // what makes one sound differ from another
//     void  start (float velocity, float sampleRate, std::uint32_t seed, const Params&);
//     float next();            // one mono sample
//     bool  done() const;      // true once it has died away
// A trigger takes a free slot; with none free it steals the oldest voice of the
// same pad, else the oldest of all, fading the old sound out over a few
// milliseconds so the steal does not click. A choke fades a pad out the same
// way. Each trigger gets a seed from a counter, never from a clock, so the same
// triggers always give the same samples.

#include <algorithm>
#include <cstdint>
#include <type_traits>

namespace dp::synth
{

template <class Engine, int kVoices> class VoiceBank
{
    static_assert (std::is_copy_assignable_v<Engine>,
                   "a stolen voice is copied to fade out (the engine must own no heap memory)");
    static_assert (kVoices > 0, "a bank needs at least one voice");

public:
    using Params = typename Engine::Params;

    /**
     * Set the sample rate and silence every voice. Not for the audio thread.
     * @param sampleRate the host rate in Hz.
     */
    void prepare (float sampleRate) noexcept
    {
        rate_ = sampleRate;
        chokeSamples_ = std::max (1, static_cast<int> (0.005f * sampleRate)); // 5 ms
        stealSamples_ = std::max (1, static_cast<int> (0.003f * sampleRate)); // 3 ms
        for (auto& s : slots_) s = Slot{};
        std::fill (gainLeft_, gainLeft_ + kMixPads, 1.0f);
        std::fill (gainRight_, gainRight_ + kMixPads, 1.0f);
        std::fill (send_, send_ + kMixPads, 0.0f);
        triggers_ = 0;
        clock_ = 0;
    }

    /**
     * Start a voice for a pad.
     * @param pad the pad index (any non-negative number; used to find "its" voices).
     * @param velocity 0..1.
     * @param params the sound to play (the pad's patch).
     */
    void trigger (int pad, float velocity, const Params& params = Params{}) noexcept
    {
        Slot& s = slots_[static_cast<std::size_t> (pickSlot (pad))];
        if (s.active) // a steal: the old sound fades out on its own copy
        {
            s.dying = s.eng;
            s.dyingGain = s.gain;
            s.dyingStep = -s.gain / static_cast<float> (stealSamples_);
        }
        s.eng.start (velocity, rate_, static_cast<std::uint32_t> (pad) * 2654435761u + (++triggers_) * 40503u, params);
        s.pad = pad;
        s.active = true;
        s.choking = false;
        s.gain = 1.0f;
        s.gainStep = 0.0f;
        s.age = ++clock_;
    }

    /**
     * Where a pad sits in the mix: how much of its sound goes to each speaker.
     * It applies to the voices already sounding too, so a fader moves live.
     * @param pad the pad index (0..127; others are ignored).
     * @param left gain on the left channel, 0 or more.
     * @param right gain on the right channel, 0 or more.
     */
    void setPadGain (int pad, float left, float right) noexcept
    {
        if (pad < 0 || pad >= kMixPads) return;
        gainLeft_[pad] = left;
        gainRight_[pad] = right;
    }

    /**
     * Fade out every voice of a pad over 5 ms (a closed hi-hat cuts the open one).
     * @param pad the pad index.
     */
    void choke (int pad) noexcept { choke (pad, chokeSamples_); }

    /**
     * Fade out every voice of a pad over a given time (a palm on a bayan is slower than a hi-hat).
     * A voice already fading keeps its fade.
     * @param pad the pad index.
     * @param fadeSamples the fade, in samples at the bank's rate (at least 1).
     */
    void choke (int pad, int fadeSamples) noexcept
    {
        const float samples = static_cast<float> (std::max (1, fadeSamples));
        for (auto& s : slots_)
            if (s.active && s.pad == pad && ! s.choking)
            {
                s.choking = true;
                s.gainStep = -s.gain / samples;
            }
    }

    /**
     * How much of a pad goes to the reverb send (after its level, before its pan).
     * @param pad the pad index (0..127; others are ignored).
     * @param send 0 or more.
     */
    void setPadSend (int pad, float send) noexcept
    {
        if (pad < 0 || pad >= kMixPads) return;
        send_[pad] = send;
    }

    /**
     * Add the sound of the next n samples to a stereo pair (mono voices, same level on both).
     * @param left left channel, n samples, added to.
     * @param right right channel, n samples, added to.
     * @param n the number of samples.
     */
    void render (float* left, float* right, int n) noexcept { render (left, right, nullptr, nullptr, n); }

    /**
     * Add the sound of the next n samples to a stereo pair, and each pad's reverb send to a second pair.
     * @param left left channel, n samples, added to.
     * @param right right channel, n samples, added to.
     * @param sendL the reverb send, left, n samples, added to (null: no send).
     * @param sendR the reverb send, right.
     * @param n the number of samples.
     */
    void render (float* left, float* right, float* sendL, float* sendR, int n) noexcept
    {
        for (auto& s : slots_)
            for (int i = 0; i < n; ++i)
            {
                float v = 0.0f;
                if (s.dyingGain > 0.0f)
                {
                    v += s.dying.next() * s.dyingGain;
                    s.dyingGain += s.dyingStep;
                    if (s.dying.done()) s.dyingGain = 0.0f;
                }
                if (s.active)
                {
                    v += s.eng.next() * s.gain;
                    s.gain += s.gainStep;
                    if (s.gain <= 0.0f || s.eng.done()) s.active = false;
                }
                else if (s.dyingGain <= 0.0f)
                    break; // nothing left in this slot for the rest of the block
                const int mixPad = std::min (std::max (s.pad, 0), kMixPads - 1);
                left[i] += v * gainLeft_[mixPad];
                right[i] += v * gainRight_[mixPad];
                if (sendL != nullptr)
                {
                    sendL[i] += v * send_[mixPad];
                    sendR[i] += v * send_[mixPad];
                }
            }
    }

    /**
     * Which output a pad plays on (the render with several outputs), and how much of it goes to the
     * shared reverb. It applies to the voices already sounding too.
     * @param pad the pad index (0..127; others are ignored).
     * @param output 0-based; held to the outputs a render gives.
     * @param shared 0 or more, after its level, before its pan.
     */
    void setPadOutput (int pad, int output, float shared) noexcept
    {
        if (pad < 0 || pad >= kMixPads) return;
        output_[pad] = static_cast<std::uint8_t> (std::max (0, std::min (output, 255)));
        shared_[pad] = shared;
    }

    /** Where a render with several outputs adds the sound: one dry pair and one reverb send pair an output. */
    struct Outputs
    {
        float* const* dryL;
        float* const* dryR;
        float* const* sendL;
        float* const* sendR;
        float* sharedL; // the shared reverb's send (null: none)
        float* sharedR;
        int count; // at least 1
    };

    /**
     * Add the sound of the next n samples to each pad's output (setPadOutput; past the last output,
     * the last), its reverb send to that output's send pair, its shared send to the shared pair.
     * @param o the outputs.
     * @param n the number of samples.
     */
    void render (const Outputs& o, int n) noexcept
    {
        for (auto& s : slots_)
        {
            if (! s.active && s.dyingGain <= 0.0f) continue;
            const int mixPad = std::min (std::max (s.pad, 0), kMixPads - 1);
            const int out = std::min ((int) output_[mixPad], o.count - 1);
            float* l = o.dryL[out];
            float* r = o.dryR[out];
            float* sl = o.sendL[out];
            float* sr = o.sendR[out];
            const float gl = gainLeft_[mixPad], gr = gainRight_[mixPad], send = send_[mixPad], shared = shared_[mixPad];
            for (int i = 0; i < n; ++i)
            {
                float v = 0.0f;
                if (s.dyingGain > 0.0f)
                {
                    v += s.dying.next() * s.dyingGain;
                    s.dyingGain += s.dyingStep;
                    if (s.dying.done()) s.dyingGain = 0.0f;
                }
                if (s.active)
                {
                    v += s.eng.next() * s.gain;
                    s.gain += s.gainStep;
                    if (s.gain <= 0.0f || s.eng.done()) s.active = false;
                }
                else if (s.dyingGain <= 0.0f)
                    break;
                l[i] += v * gl;
                r[i] += v * gr;
                sl[i] += v * send;
                sr[i] += v * send;
                if (o.sharedL != nullptr)
                {
                    o.sharedL[i] += v * shared;
                    o.sharedR[i] += v * shared;
                }
            }
        }
    }

    /**
     * @param output 0-based.
     * @return whether a pad plays on it (setPadOutput), or a sound is still ringing there.
     */
    bool outputInUse (int output) const noexcept
    {
        for (int p = 0; p < kMixPads; ++p)
            if (output_[p] == output) return true;
        return false;
    }

    /** @return how many voices are sounding. */
    int activeVoices() const noexcept
    {
        int c = 0;
        for (const auto& s : slots_) c += s.active ? 1 : 0;
        return c;
    }

    /**
     * @param pad the pad index.
     * @return how many voices of that pad are sounding and not being choked.
     */
    int voicesOfPad (int pad) const noexcept
    {
        int c = 0;
        for (const auto& s : slots_) c += (s.active && s.pad == pad && ! s.choking) ? 1 : 0;
        return c;
    }

private:
    struct Slot
    {
        Engine eng{};
        Engine dying{}; // the sound a steal is fading out
        int pad{ -1 };
        bool active{ false };
        bool choking{ false };
        std::uint64_t age{ 0 };
        float gain{ 1.0f }, gainStep{ 0.0f };
        float dyingGain{ 0.0f }, dyingStep{ 0.0f };
    };

    /**
     * The slot a new voice takes: a free one, else the oldest of the same pad,
     * else the oldest of all.
     * @param pad the pad being triggered.
     * @return the slot index.
     */
    int pickSlot (int pad) const noexcept
    {
        // shortcut: a free slot that still has a fading steal in it is a second choice, not skipped;
        // taking it cuts that fade. Raise kVoices or give each slot two fading copies if it is ever heard.
        int freeSlot = -1;
        for (int i = 0; i < kVoices; ++i)
            if (! slots_[static_cast<std::size_t> (i)].active)
            {
                if (slots_[static_cast<std::size_t> (i)].dyingGain <= 0.0f) return i;
                if (freeSlot < 0) freeSlot = i;
            }
        if (freeSlot >= 0) return freeSlot;

        int oldestOfPad = -1, oldest = 0;
        for (int i = 0; i < kVoices; ++i)
        {
            const auto& s = slots_[static_cast<std::size_t> (i)];
            if (s.age < slots_[static_cast<std::size_t> (oldest)].age) oldest = i;
            if (s.pad == pad && (oldestOfPad < 0 || s.age < slots_[static_cast<std::size_t> (oldestOfPad)].age))
                oldestOfPad = i;
        }
        return oldestOfPad >= 0 ? oldestOfPad : oldest;
    }

    static constexpr int kMixPads = 128; // every piece (dp::PieceMask holds 128)
    float gainLeft_[kMixPads] = {};
    float gainRight_[kMixPads] = {};
    float send_[kMixPads] = {}; // the reverb send per pad, 0 until set
    std::uint8_t output_[kMixPads] = {}; // the output per pad (several outputs), 0 until set
    float shared_[kMixPads] = {};        // the shared reverb send per pad, 0 until set
    Slot slots_[kVoices];
    float rate_{ 48000.0f };
    int chokeSamples_{ 240 }, stealSamples_{ 144 };
    std::uint32_t triggers_{ 0 };
    std::uint64_t clock_{ 0 };
};

} // namespace dp::synth
