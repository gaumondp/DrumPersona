// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/reverb.hpp"

#include "freeverb/earlyref.hpp"
#include "freeverb/nrevb.hpp"
#include "freeverb/progenitor2.hpp"
#include "freeverb/zrev2.hpp"

#include <algorithm>
#include <cmath>

namespace dp::synth
{

struct Reverb::Engines
{
    fv3::nrevb_f plate;
    fv3::earlyref_f early; // the room's and the hall's early reflections
    fv3::progenitor2_f room;
    fv3::zrev2_f hall;
};

namespace
{
// Dragonfly's levels: the late part at full scale, the early reflections under it,
// and a part of them sent into the late tank (DistrhoPluginInfo.h presets).
constexpr float kEarlyLevel = 0.5f;
constexpr float kEarlySend = 0.2f;
constexpr float kGateMin = 0.08f;     // seconds the gate stays open after a hit: the shortest ...
constexpr float kGateMax = 0.5f;      // ... and the longest
constexpr float kGateRelease = 0.03f; // seconds it takes to shut: fast, not a click
constexpr float kGateThreshold = 0.01f; // -40 dB: a hit opens it, room noise does not
constexpr float kGatedDecay = 1.2f;   // the room behind the gate rings longer than the gate stays open
constexpr float kPlateGain = 1.4f; // +2.9 dB (reverb_test.cpp: the three types about as loud)
} // namespace

Reverb::Reverb() : fv_ (std::make_unique<Engines>()) {}
Reverb::~Reverb() = default;

float Reverb::decaySeconds (ReverbType type, float size) noexcept
{
    const float s = std::min (1.0f, std::max (0.0f, size));
    // An even step on a log scale between a short and a long decay, per type.
    const auto between = [s] (float lo, float hi) {
        return lo * std::pow (hi / lo, s);
    };
    switch (type)
    {
        case ReverbType::Plate: return between (0.3f, 3.0f);
        case ReverbType::Room:  return between (0.3f, 1.8f);
        case ReverbType::Hall:  return between (0.9f, 4.0f);
        case ReverbType::Gated: return between (kGateMin, kGateMax); // how long the gate stays open
    }
    return 1.0f;
}

float Reverb::tailSeconds (ReverbType type, float size) noexcept
{
    if (type == ReverbType::Gated) // the gate shuts, then nothing is heard (the room behind it is cut with it)
        return decaySeconds (type, size) + kGateRelease + 0.1f;
    // 60 dB is one decay time: three of them are -180 dB. The room at its short sizes rings longer than
    // its decay time says (measured: 2.4 s to -180 dB at size 0, for a decay time of 0.3 s), so three
    // seconds is the least; the half second is for the pre-delay, the early reflections and the delay lines.
    return std::max (3.0f * decaySeconds (type, size), 3.0f) + 0.5f;
}

void Reverb::setTailSamples() noexcept
{
    tailSamples_ = static_cast<long> (tailSeconds (type_, size_) * rate_);
    silentSamples_ = 0;
    silent_ = false;
}

void Reverb::setRoomDecay() noexcept
{ fv_->room.setrt60 (type_ == ReverbType::Gated ? kGatedDecay : decaySeconds (ReverbType::Room, size_)); }

void Reverb::prepare (float sampleRate, int maxBlock)
{
    rate_ = sampleRate;
    maxBlock_ = std::max (1, maxBlock);
    for (auto* b : { &inL_, &inR_, &earlyL_, &earlyR_, &lateInL_, &lateInR_ })
        b->assign ((std::size_t) maxBlock_, 0.0f);

    auto& f = *fv_;
    f.plate.setdryr (0); // wet only
    f.plate.setwetr (1);
    f.plate.setMuteOnChange (false);
    f.plate.setwidth (100.0f / 120.0f); // Dragonfly's plate width 100 %
    f.plate.setSampleRate (sampleRate);
    f.plate.setPreDelay (0.1f); // Freeverb3 mishandles a zero predelay (Dragonfly's note)

    f.early.loadPresetReflection (FV3_EARLYREF_PRESET_1);
    f.early.setMuteOnChange (false);
    f.early.setdryr (0);
    f.early.setwet (0); // 0 dB
    f.early.setwidth (0.8f);
    f.early.setLRDelay (0.3f);
    f.early.setLRCrossApFreq (750, 4);
    f.early.setDiffusionApFreq (150, 4);
    f.early.setSampleRate (sampleRate);
    f.early.setRSFactor (2.4f); // a 24 m space (Dragonfly's "Small Clear Hall"): fixed, it reallocates

    for (fv3::revbase_f* late : { static_cast<fv3::revbase_f*> (&f.room), static_cast<fv3::revbase_f*> (&f.hall) })
    {
        late->setMuteOnChange (false);
        late->setdryr (0);
        late->setwet (0);
        late->setwidth (1.0f);
        late->setSampleRate (sampleRate);
    }
    f.room.setRSFactor (1.6f);  // a 16 m chamber
    f.room.setPreDelay (4.0f);
    f.hall.setRSFactor (24.0f / 80.0f); // 24 m: Dragonfly's hall scales its late tank by size / 80
    f.hall.setPreDelay (4.0f);
    setSize (size_);
    setType (type_);
}

void Reverb::setType (ReverbType type) noexcept
{
    type_ = type;
    gateHold_ = 0;
    gateGain_ = 0.0f;
    setRoomDecay();
    setTailSamples();
    auto& f = *fv_;
    switch (type) // the reverb that takes over starts empty
    {
        case ReverbType::Plate: f.plate.mute(); break;
        case ReverbType::Room:
        case ReverbType::Gated:
            f.early.mute();
            f.room.mute();
            break;
        case ReverbType::Hall:
            f.early.mute();
            f.hall.mute();
            break;
    }
}

void Reverb::setSize (float size) noexcept
{
    size_ = std::min (1.0f, std::max (0.0f, size));
    setTailSamples();
    auto& f = *fv_;
    f.plate.setrt60 (decaySeconds (ReverbType::Plate, size_)); // setrt60 only recomputes gains
    setRoomDecay();
    f.hall.setrt60 (decaySeconds (ReverbType::Hall, size_));
}

void Reverb::process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
{
    if (maxBlock_ <= 0) // not prepared: no reverb, never a crash
    {
        std::fill_n (outL, n, 0.0f);
        std::fill_n (outR, n, 0.0f);
        return;
    }
    const auto zero = [] (float v) {
        return v == 0.0f;
    };
    if (std::all_of (inL, inL + n, zero) && std::all_of (inR, inR + n, zero))
    {
        silentSamples_ = std::min (silentSamples_ + n, tailSamples_ + n);
        if (silentSamples_ > tailSamples_)
        {
            if (! silent_) // the tail is under -140 dB: start the next sound from nothing
            {
                auto& f = *fv_;
                f.plate.mute();
                f.early.mute();
                f.room.mute();
                f.hall.mute();
            }
            silent_ = true;
            std::fill_n (outL, n, 0.0f);
            std::fill_n (outR, n, 0.0f);
            return;
        }
    }
    else
        silentSamples_ = 0;
    silent_ = false;
    for (int at = 0; at < n; at += maxBlock_)
        processChunk (inL + at, inR + at, outL + at, outR + at, std::min (maxBlock_, n - at));
}

void Reverb::processChunk (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
{
    auto& f = *fv_;
    // Freeverb3 takes non-const inputs: copy them, it is our own buffer then.
    std::copy_n (inL, n, inL_.data());
    std::copy_n (inR, n, inR_.data());
    if (type_ == ReverbType::Plate)
    {
        f.plate.processreplace (inL_.data(), inR_.data(), outL, outR, n);
        for (int i = 0; i < n; ++i) // measured about 4 dB under the room and the hall: level it with them
        {
            outL[i] *= kPlateGain;
            outR[i] *= kPlateGain;
        }
        return;
    }
    if (type_ == ReverbType::Gated)
    {
        processGated (outL, outR, n);
        return;
    }
    f.early.processreplace (inL_.data(), inR_.data(), earlyL_.data(), earlyR_.data(), n);
    for (int i = 0; i < n; ++i)
    {
        lateInL_[(std::size_t) i] = inL_[(std::size_t) i] + kEarlySend * earlyL_[(std::size_t) i];
        lateInR_[(std::size_t) i] = inR_[(std::size_t) i] + kEarlySend * earlyR_[(std::size_t) i];
    }
    fv3::revbase_f& late = type_ == ReverbType::Room ? static_cast<fv3::revbase_f&> (f.room) : f.hall;
    late.processreplace (lateInL_.data(), lateInR_.data(), outL, outR, n);
    for (int i = 0; i < n; ++i)
    {
        outL[i] += kEarlyLevel * earlyL_[(std::size_t) i];
        outR[i] += kEarlyLevel * earlyR_[(std::size_t) i];
    }
}

void Reverb::processGated (float* outL, float* outR, int n) noexcept
{
    auto& f = *fv_;
    const float* inL = inL_.data(); // the copy processChunk made: Freeverb3 takes non-const inputs
    const float* inR = inR_.data();
    const auto hit = [&] (int i) {
        return std::max (std::abs (inL[i]), std::abs (inR[i])) > kGateThreshold;
    };
    bool triggered = false;
    for (int i = 0; i < n && ! triggered; ++i) triggered = hit (i);
    if (gateHold_ <= 0 && gateGain_ <= 0.0f)
    {
        if (! triggered) // shut and nothing hit: nothing to hear, nothing to run
        {
            std::fill_n (outL, n, 0.0f);
            std::fill_n (outR, n, 0.0f);
            return;
        }
        f.early.mute(); // a new hit: a clean room, not what was left behind the closed gate
        f.room.mute();
    }
    f.early.processreplace (inL_.data(), inR_.data(), earlyL_.data(), earlyR_.data(), n);
    for (int i = 0; i < n; ++i)
    {
        lateInL_[(std::size_t) i] = inL[i] + kEarlySend * earlyL_[(std::size_t) i];
        lateInR_[(std::size_t) i] = inR[i] + kEarlySend * earlyR_[(std::size_t) i];
    }
    f.room.processreplace (lateInL_.data(), lateInR_.data(), outL, outR, n);
    const long holdSamples = static_cast<long> (decaySeconds (ReverbType::Gated, size_) * rate_);
    const float step = 1.0f / (kGateRelease * rate_);
    for (int i = 0; i < n; ++i)
    {
        if (hit (i)) gateHold_ = holdSamples;
        if (gateHold_ > 0)
        {
            --gateHold_;
            gateGain_ = 1.0f;
        }
        else
            gateGain_ = std::max (0.0f, gateGain_ - step);
        outL[i] = (outL[i] + kEarlyLevel * earlyL_[(std::size_t) i]) * gateGain_;
        outR[i] = (outR[i] + kEarlyLevel * earlyR_[(std::size_t) i]) * gateGain_;
    }
}

} // namespace dp::synth
