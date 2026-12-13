// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "dp_model/def.hpp"
#include "dp_model/output_layout.hpp"
#include "dp_model/piece_mask.hpp"
#include "dp_rt/bar_cache.hpp"
#include "dp_rt/rt_snapshot.hpp"
#include "dp_synth/pad_mix.hpp"
#include "dp_synth/sound_board.hpp"

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <memory>
#include <optional>

namespace dp::plug
{
/** The two players of an instance: the drums and the percussion. */
enum class LayerId
{
    Drums = 0,
    Percussion = 1
};

/** The shipped Soundless persona's id: the percussion with no player, and a part it rests in. */
inline constexpr const char* kSoundlessId = "vt50bkqj";
/** The shipped "Percussion (Latin / hand)" kit's id: the percussion's kit when its player suggests none. */
inline constexpr const char* kPercussionKitId = "zfq1qh92";

/**
 * Everything one player of the instance owns: its persona, its kit and MIDI map, the composition
 * worker that plays it, and its internal sound (its pads' mix, Solo and Mute, its SoundBoard).
 * The structure, the style, the tempo and the triggers are the instance's, shared by both.
 */
struct Layer
{
    using KitSnapshot = dp::RtSnapshot<dp::KitDef>;
    using BridgeSnapshot = dp::RtSnapshot<dp::BridgeDef>;
    using VoicingSnapshot = dp::RtSnapshot<dp::synth::Voicing>;
    using PadMixSnapshot = dp::RtSnapshot<dp::synth::PadMixState>;

    // The player and what it plays (UI thread; the worker has copies).
    dp::PersonaDef persona_;
    juce::String loadedPersona;
    juce::String missingPersona_; // an id the project names that this machine lacks: saved back unchanged
    juce::String songMood_;       // a mood id of persona_ (empty: none)
    juce::String loadedPercussionStyle; // the project's choice of percussion style; empty = none chosen
    std::optional<dp::PercussionStyleDef> percussionStyleDef_; // the one in effect, as the worker plays it

    // The kit in effect (loaded kit + retouches), read per block wait-free by the audio thread.
    KitSnapshot kit_;
    dp::KitDef baseKit_; // the kit as loaded
    juce::String loadedKit;
    std::atomic<unsigned> kitRevision_{ 0 };
    BridgeSnapshot bridge_;
    juce::String loadedBridge;
    juce::String missingBridge_;

    // The internal sound. voicing_ (what each pad plays) is published with the kit and read
    // wait-free; board_ is touched by the audio thread only.
    VoicingSnapshot voicing_;
    dp::synth::SoundBoard board_;
    PadMixSnapshot padMix_;
    dp::PieceMask internalMask_ = dp::PieceMask::all(); // audio thread only: pads that play the internal sound
    dp::PieceMask midiMask_ = dp::PieceMask::all();     // audio thread only: pads that send MIDI
    dp::AtomicPieceMask soloMask_, muteMask_;            // bit = Piece ordinal
    // Pieces struck recently (audio -> UI, the pads flash) and pads clicked (UI -> audio).
    dp::AtomicPieceMask hitMask_;
    dp::AtomicPieceMask auditionMask_;

    // Lock-free bar cache: a worker composes bars off the audio thread. Made once with the
    // processor and never replaced: the audio thread reads it without a lock.
    std::unique_ptr<dp::ComposeWorker> worker_;
    // The user's notes (the Bar Lab), UI thread; the worker has a copy. Saved with the project.
    dp::BarEdits barEdits_;

    // Its output layout (where its pads play among the 16 outputs, each output's effects): the one
    // chosen (empty: every pad on output 1), as loaded and as retouched; the audio thread reads it
    // resolved, per pad and per output.
    juce::String loadedLayout, missingLayout_;
    dp::OutputLayoutDef baseLayout_ = dp::allOnOneLayout();
    dp::OutputLayoutDef layout_ = dp::allOnOneLayout();
    std::atomic<int> firstOutput_{ 1 }; // 1..16: where its layout's output 1 lands
    struct Routing
    {
        std::array<std::uint8_t, static_cast<std::size_t> (dp::kNumPieces)> output{}; // 0-based
        std::array<float, static_cast<std::size_t> (dp::kNumPieces)> shared{};
        std::array<std::uint8_t, static_cast<std::size_t> (dp::kNumPieces)> midiChannel{}; // 0: the layer's
        std::array<bool, dp::kNumOutputs> named{};                                       // the layout sets it
        std::array<dp::LayoutOutput, dp::kNumOutputs> outputs{};
        dp::synth::SoundBoard::SharedReverb room{}; // the shared reverb
    };
    dp::RtSnapshot<Routing> routing_;

    // The MIDI channel it plays on, 1..16; 0 = its MIDI map's (the drums, by default).
    std::atomic<std::uint8_t> channel_{ 0 };
    std::atomic<bool> soloed_{ false }; // listening only, not saved
    std::atomic<float> accents_{ 1.0f }; // the percussion's Accents (the drums keep the processor's), 0..2

    // What each bar was played with (its automatable values), so the .mid export plays it the same.
    // shortcut: a bar played while the host moves a value may keep a mix of two blocks' values;
    // store them as one packed word if that ever shows.
    struct PlayedBar
    {
        std::atomic<bool> set{ false };
        std::atomic<float> power{ 0.0f }, percLimit{ 0.0f }, powerMin{ 0.0f }, powerMax{ 1.0f }, simplify{ 0.0f };
    };
    static constexpr std::size_t kMaxPlayedBars = 2048;
    std::array<PlayedBar, kMaxPlayedBars> played_{};
    std::uint64_t lastNoted_{ ~0ull }; // audio thread: the bar noted last

    /** Audio thread: bar `bar` plays with `p`. */
    void notePlayed (std::uint64_t bar, const dp::ComposeParams& p) noexcept
    {
        if (bar >= kMaxPlayedBars) return;
        auto& r = played_[(std::size_t) bar];
        r.power.store (p.power, std::memory_order_relaxed);
        r.percLimit.store (p.percLimit, std::memory_order_relaxed);
        r.powerMin.store (p.powerMin, std::memory_order_relaxed);
        r.powerMax.store (p.powerMax, std::memory_order_relaxed);
        r.simplify.store (p.simplify, std::memory_order_relaxed);
        r.set.store (true, std::memory_order_release);
    }

    /** @return `p` with bar `bar`'s played values, when it was played. Any thread. */
    dp::ComposeParams playedParams (std::uint64_t bar, dp::ComposeParams p) const noexcept
    {
        if (bar >= kMaxPlayedBars) return p;
        const auto& r = played_[(std::size_t) bar];
        if (! r.set.load (std::memory_order_acquire)) return p;
        p.power = r.power.load (std::memory_order_relaxed);
        p.percLimit = r.percLimit.load (std::memory_order_relaxed);
        p.powerMin = r.powerMin.load (std::memory_order_relaxed);
        p.powerMax = r.powerMax.load (std::memory_order_relaxed);
        p.simplify = r.simplify.load (std::memory_order_relaxed);
        return p;
    }
};
} // namespace dp::plug
