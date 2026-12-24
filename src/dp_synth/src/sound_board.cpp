// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/sound_board.hpp"

#include <algorithm>
#include <cmath>

namespace dp::synth
{

void SoundBoard::prepare (float sampleRate, int maxBlock)
{
    // The voices and the main output always run at 48 kHz (kInternalRate); see the header.
    maxBlock_ = std::max ({ 1, maxBlock, kChunk });
    prepareFmTables (kInternalRate); // msfa's tables, built here, off the audio thread
    bank_.prepare (kInternalRate);
    for (std::size_t o = 0; o < (std::size_t) kOutputs; ++o)
    {
        masters_[o].prepare (kInternalRate, maxBlock_);
        for (auto* b : { &dryL_[o], &dryR_[o], &sendL_[o], &sendR_[o] }) b->assign ((std::size_t) maxBlock_, 0.0f);
        for (auto* b : { &ringL_[o], &ringR_[o] }) b->assign (kRing, 0.0f);
        for (auto* b : { &chunkL_[o], &chunkR_[o] }) b->assign (kChunk, 0.0f);
    }
    for (auto* b : { &sharedL_, &sharedR_, &sharedWetL_, &sharedWetR_ }) b->assign ((std::size_t) maxBlock_, 0.0f);
    sharedReverb_.prepare (kInternalRate, maxBlock_);
    sharedReady_ = false;
    setSharedReverb (shared_);
    strikes_.fill (0);
    count_ = 0;

    convert_ = std::abs (sampleRate - kInternalRate) > 0.5f && sampleRate > 0.0f;
    ratio_ = convert_ ? (double) kInternalRate / (double) sampleRate : 1.0;
    clock_ = 0.0;
    frontier_ = 0;
    pendingCount_ = 0;
    table_.clear();
    if (! convert_) return;

    // The kernel: a sinc low-passed at 92 % of half the slower rate, under a Blackman window
    // 2 * kHalf input samples wide, one row per phase between two input samples, each row
    // summing to 1 (a steady level stays the same).
    const double cutoff = 0.92 * std::min (1.0, (double) sampleRate / (double) kInternalRate);
    const double pi = 3.14159265358979323846;
    table_.assign ((std::size_t) (kPhases + 1) * 2 * kHalf, 0.0f);
    for (int p = 0; p <= kPhases; ++p)
    {
        const double frac = (double) p / kPhases;
        double sum = 0.0;
        float* row = table_.data() + (std::size_t) p * 2 * kHalf;
        for (int i = 0; i < 2 * kHalf; ++i)
        {
            const double d = frac + (double) (kHalf - 1 - i); // from this tap to the read point
            const double x = cutoff * d;
            const double sinc = std::abs (x) < 1e-9 ? 1.0 : std::sin (pi * x) / (pi * x);
            const double w = (d + kHalf) / (2.0 * kHalf);   // 0..1 across the window
            const double blackman = 0.42 - 0.5 * std::cos (2.0 * pi * w) + 0.08 * std::cos (4.0 * pi * w);
            const double tap = std::abs (d) >= kHalf ? 0.0 : cutoff * sinc * blackman;
            row[i] = (float) tap;
            sum += tap;
        }
        for (int i = 0; i < 2 * kHalf; ++i) row[i] = (float) (row[i] / sum);
    }
}

int SoundBoard::latency() const noexcept { return convert_ ? (int) std::lround ((double) kDelay / ratio_) : 0; }

void SoundBoard::queue (int pad, float velocity, int sampleOffset, dp::PieceMask chokeMask,
                        dp::Articulation articulation) noexcept
{
    if (pad < 0 || pad >= kPads || count_ >= kMaxHitsPerBlock) return;
    // Insertion keeping offset order (equal offsets keep their arrival order).
    int at = count_++;
    while (at > 0 && hits_[static_cast<std::size_t> (at - 1)].offset > sampleOffset)
    {
        hits_[static_cast<std::size_t> (at)] = hits_[static_cast<std::size_t> (at - 1)];
        --at;
    }
    hits_[static_cast<std::size_t> (at)] = { pad, velocity, sampleOffset, chokeMask, stickVoice (articulation) };
}

void SoundBoard::setSharedReverb (const SharedReverb& s) noexcept
{
    if (! sharedReady_ || s.type != shared_.type) sharedReverb_.setType (s.type);
    if (! sharedReady_ || s.size != shared_.size) sharedReverb_.setSize (s.size);
    sharedReady_ = maxBlock_ > 0;
    shared_ = s;
    shared_.output = std::min (std::max (s.output, 0), kOutputs - 1);
}

void SoundBoard::render (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, float* left, float* right,
                         int n) noexcept
{
    // One output: every pad on it, through the first output's effects.
    float* l[1] = { left };
    float* r[1] = { right };
    renderOutputs (voicing, internalOn, routeMask, l, r, 1, n);
}

void SoundBoard::render (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, float* const* outL,
                         float* const* outR, int n) noexcept
{ renderOutputs (voicing, internalOn, routeMask, outL, outR, kOutputs, n); }

void SoundBoard::renderOutputs (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, float* const* outL,
                                float* const* outR, int outputs, int n) noexcept
{
    if (maxBlock_ <= 0) // not prepared: nothing to play into
    {
        count_ = 0;
        return;
    }
    outputs_ = outputs;
    if (! convert_)
    {
        renderInternal (voicing, internalOn, routeMask, outL, outR, outputs, n, hits_.data(), count_);
        count_ = 0;
        return;
    }

    // Each hit goes to its internal sample, kDelay ahead: past every chunk already rendered.
    for (int i = 0; i < count_; ++i)
    {
        const Hit& h = hits_[(std::size_t) i];
        if (pendingCount_ >= (int) pending_.size()) break; // a flood: the rest of this block is dropped
        const auto offset = std::min (std::max (h.offset, 0), std::max (0, n - 1));
        auto frame = (std::int64_t) std::floor (clock_ + offset * ratio_) + kDelay;
        frame = std::max (frame, frontier_);
        int at = pendingCount_++;
        while (at > 0 && pending_[(std::size_t) (at - 1)].frame > frame)
        {
            pending_[(std::size_t) at] = pending_[(std::size_t) (at - 1)];
            --at;
        }
        pending_[(std::size_t) at] = { frame, h.pad, h.velocity, h.chokeMask, h.stick };
    }
    count_ = 0;

    // Each host sample of each output in use read from the internal ones around its time, through the kernel.
    bool used[kOutputs] = {};
    for (int o = 0; o < outputs; ++o) used[o] = outL[o] != nullptr && (outputs == 1 || outputInUse (o));
    for (int j = 0; j < n; ++j)
    {
        const double t = clock_ + j * ratio_;
        const auto n0 = (std::int64_t) std::floor (t);
        while (frontier_ <= n0 + kHalf) renderChunk (voicing, internalOn, routeMask, outputs);
        const auto phase = (int) std::lround ((t - (double) n0) * kPhases);
        const float* row = table_.data() + (std::size_t) phase * 2 * kHalf;
        for (int o = 0; o < outputs; ++o)
        {
            if (! used[o]) continue;
            const auto& rl = ringL_[(std::size_t) o];
            const auto& rr = ringR_[(std::size_t) o];
            float l = 0.0f, r = 0.0f;
            for (int i = 0; i < 2 * kHalf; ++i)
            {
                const auto at = (std::size_t) ((n0 - kHalf + 1 + i) & (kRing - 1));
                l += row[i] * rl[at];
                r += row[i] * rr[at];
            }
            outL[o][j] = l;
            outR[o][j] = r;
        }
    }
    clock_ += n * ratio_;
}

void SoundBoard::renderChunk (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, int outputs) noexcept
{
    std::array<Hit, 2 * kMaxHitsPerBlock> local;
    int taken = 0;
    while (taken < pendingCount_ && pending_[(std::size_t) taken].frame < frontier_ + kChunk)
    {
        const auto& p = pending_[(std::size_t) taken];
        local[(std::size_t) taken] = { p.pad, p.velocity, (int) (p.frame - frontier_), p.chokeMask, p.stick };
        ++taken;
    }
    std::copy (pending_.begin() + taken, pending_.begin() + pendingCount_, pending_.begin());
    pendingCount_ -= taken;

    float* l[kOutputs];
    float* r[kOutputs];
    for (std::size_t o = 0; o < (std::size_t) kOutputs; ++o)
    {
        std::fill (chunkL_[o].begin(), chunkL_[o].end(), 0.0f);
        std::fill (chunkR_[o].begin(), chunkR_[o].end(), 0.0f);
        l[o] = chunkL_[o].data();
        r[o] = chunkR_[o].data();
    }
    renderInternal (voicing, internalOn, routeMask, l, r, outputs, kChunk, local.data(), taken);
    // Every output's ring moves on (a silent one too), so an output that comes into use reads no old sound.
    for (std::size_t o = 0; o < (std::size_t) outputs; ++o)
        for (int i = 0; i < kChunk; ++i)
        {
            const auto at = (std::size_t) ((frontier_ + i) & (kRing - 1));
            ringL_[o][at] = chunkL_[o][(std::size_t) i];
            ringR_[o][at] = chunkR_[o][(std::size_t) i];
        }
    frontier_ += kChunk;
}

void SoundBoard::renderInternal (const Voicing& voicing, bool internalOn, dp::PieceMask routeMask, float* const* outL,
                                 float* const* outR, int outputs, int n, const Hit* hits, int count) noexcept
{
    // The outputs this render plays on: one alone takes every pad.
    bool used[kOutputs] = {};
    for (int o = 0; o < outputs; ++o) used[o] = outL[o] != nullptr && (outputs == 1 || outputInUse (o));
    const bool shared = shared_.on && outputs > 1;
    int next = 0; // the next hit to play
    for (int from = 0; from < n; from += maxBlock_)
    {
        const int to = std::min (n, from + maxBlock_);
        const int len = to - from;
        float* dl[kOutputs];
        float* dr[kOutputs];
        float* sl[kOutputs];
        float* sr[kOutputs];
        for (std::size_t o = 0; o < (std::size_t) outputs; ++o)
        {
            for (auto* b : { &dryL_[o], &dryR_[o], &sendL_[o], &sendR_[o] }) std::fill_n (b->data(), len, 0.0f);
            dl[o] = dryL_[o].data();
            dr[o] = dryR_[o].data();
            sl[o] = sendL_[o].data();
            sr[o] = sendR_[o].data();
        }
        if (shared)
        {
            std::fill_n (sharedL_.data(), len, 0.0f);
            std::fill_n (sharedR_.data(), len, 0.0f);
        }
        const auto renderTo = [&] (int a, int b) { // [a, b) of this piece
            float* odl[kOutputs];
            float* odr[kOutputs];
            float* osl[kOutputs];
            float* osr[kOutputs];
            for (int o = 0; o < outputs; ++o)
            {
                odl[o] = dl[o] + a;
                odr[o] = dr[o] + a;
                osl[o] = sl[o] + a;
                osr[o] = sr[o] + a;
            }
            const VoiceBank<Voice, 32>::Outputs out{
                odl,    odr, osl, osr, shared ? sharedL_.data() + a : nullptr, shared ? sharedR_.data() + a : nullptr,
                outputs
            };
            bank_.render (out, b - a);
        };
        int done = from;
        // The hits of this piece, each at its sample (offsets past the block land on its last sample).
        while (next < count && std::min (std::max (hits[next].offset, 0), n - 1) < to)
        {
            const Hit& h = hits[next++];
            const int at = std::min (std::max (h.offset, done), to);
            if (at > done)
            {
                renderTo (done - from, at - from);
                done = at;
            }
            // The kit's groups first, at their own fade (a pad already fading keeps its fade), then the
            // bridge's at the default one. Before the trigger: a piece that cuts itself cuts its last hit.
            const auto hitPiece = static_cast<dp::Piece> (h.pad);
            for (int g = 0; g < std::min (voicing.chokeCount, Voicing::kMaxChokeGroups); ++g)
            {
                const auto& cut = voicing.chokes[static_cast<std::size_t> (g)];
                if (! (cut.cutters.any() ? cut.cutters : cut.pieces).test (hitPiece)) continue;
                const int fade = std::max (1, static_cast<int> (cut.fadeMs * 0.001f * kInternalRate));
                for (int p = 0; p < kPads; ++p)
                    if (cut.pieces.test (static_cast<dp::Piece> (p)) && (p != h.pad || cut.cutsItself))
                        bank_.choke (p, fade);
            }
            for (int p = 0; p < kPads; ++p)
                if (h.chokeMask.test (static_cast<dp::Piece> (p))) bank_.choke (p);
            // A brush or mallet stroke: the pad's sound for it, else its own sound.
            const PadVoice* stick = h.stick >= 0 && h.stick < kStickVoices
                ? &voicing.sticks[static_cast<std::size_t> (h.pad)][static_cast<std::size_t> (h.stick)]
                : nullptr;
            const bool ownStick = stick != nullptr && stick->hasVoice;
            const auto& voice = ownStick ? *stick : voicing.pads[static_cast<std::size_t> (h.pad)];
            if (internalOn && voice.hasVoice && routeMask.test (static_cast<dp::Piece> (h.pad)))
            {
                // The card's Tune, Decay, Tone over the patch: a copy on the stack, no allocation.
                const Shape& s = shape_[static_cast<std::size_t> (h.pad)];
                VoiceParams params = voice.params;
                params.sample.strike = strikes_[static_cast<std::size_t> (h.pad)]++; // a round robin's step
                params.speed = voice.params.speed * tuneSpeed (s.tune); // the kit's tune, then the card's
                params.tilt = s.tone;
                setDecayStretch (params, decayStretch (s.decay));
                bank_.trigger (h.pad, h.velocity, params);
            }
        }
        if (to > done) renderTo (done - from, to - from);
        // The shared reverb's return joins its output before that output's effects.
        if (shared && used[shared_.output])
        {
            sharedReverb_.process (sharedL_.data(), sharedR_.data(), sharedWetL_.data(), sharedWetR_.data(), len);
            if (! sharedReverb_.silent())
                for (int i = 0; i < len; ++i)
                {
                    dl[shared_.output][i] += shared_.level * sharedWetL_[(std::size_t) i];
                    dr[shared_.output][i] += shared_.level * sharedWetR_[(std::size_t) i];
                }
        }
        for (int o = 0; o < outputs; ++o)
        {
            if (! used[o]) continue;
            masters_[(std::size_t) o].process (dl[o], dr[o], sl[o], sr[o], len);
            std::copy_n (dl[o], len, outL[o] + from);
            std::copy_n (dr[o], len, outR[o] + from);
        }
    }
}

} // namespace dp::synth
