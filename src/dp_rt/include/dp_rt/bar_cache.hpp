// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Realtime plumbing (L4): a lock-free bar cache filled by a worker
// thread so the audio thread only ever READS pre-composed bars -- it never
// allocates or composes. Worker -> audio through an immutable snapshot
// (RtSnapshot, wait-free read), fitted to our deterministic bar-by-index model:
// a whole window of bars is published at once, rather than a per-event ring
// buffer.

#include "dp_compose/compose.hpp"
#include "dp_model/bar.hpp"
#include "dp_model/bar_edits.hpp"
#include "dp_model/def.hpp"
#include "dp_rt/rt_snapshot.hpp"
#include "dp_model/song_structure.hpp"
#include "dp_time/time_map.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace dp
{

// Inputs that, when changed, require recomposing the cached bars. Compared as a
// cheap fingerprint so the worker only recomposes on a real change.
struct ComposeParams
{
    float power{ 0.7f };
    float percLimit{ 1.0f };
    // Global Timing slider (one of the three
    // host-automatable targets). -1..+1, 0 = neutral. Negative pushes every hit
    // AHEAD of the beat (rushed), positive behind (laid back); scaled to +-20 ms
    // and added to each event's micro-timing in the RT read path (a cheap
    // per-event offset, so it does NOT trigger a recompose). Automatable.
    float timing{ 0.0f };
    // The host (DAW) time signature in effect (v1: meter follows the DAW). The
    // worker composes on it when the style supports it, else on a neutral grid.
    std::uint8_t sigNum{ 4 };
    std::uint8_t sigDen{ 4 };
    // Accents (complexity), the global setting: scales every drummer's accent
    // doses (0 = none, 1 = the drummer's own, 2 = twice). A part may override
    // it. A composition setting, NOT host-automatable.
    float accents{ 1.0f };
    // The host tempo (whole BPM: a steady tempo never recomposes). A limb drops
    // the strokes it cannot sustain at it, and feel never squeezes it under
    // human speed. 0 = unknown: the bars do not depend on the tempo.
    // shortcut: one tempo for the whole song (the host's now); a song whose map
    // has a much faster bar composes that bar at this tempo -- use the TimeMap's
    // tempo per bar if a song with a big tempo change ever plays too busy.
    float bpm{ 0.0f };
    // Velocity min and max (the mixer's main output, host-automatable), as Powers: the kit is
    // never played softer than at powerMin nor harder than at powerMax, while the drummer still
    // decides with the real Power (each bar's, its part's offset included). A locked part keeps
    // its notes as locked. 0 and 1: no bound. Crossed bounds: the max wins.
    float powerMin{ 0.0f };
    float powerMax{ 1.0f };
    // Simplify (host-automatable): 0 = the drummer as it plays .. 1 = the essentials only. It
    // only takes notes away, never a velocity; a part may set its own; a locked part keeps its notes.
    float simplify{ 0.0f };
    // Exact comparison is the intent: any change at all must trigger a recompose.
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wfloat-equal"
#endif
    bool operator== (const ComposeParams& o) const noexcept
    {
        return power == o.power && percLimit == o.percLimit && timing == o.timing && sigNum == o.sigNum
            && sigDen == o.sigDen && accents == o.accents && bpm == o.bpm && powerMin == o.powerMin
            && powerMax == o.powerMax && simplify == o.simplify;
    }
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
};

// An immutable, pre-composed window of bars starting at bar index `baseBar`.
// Produced by the worker, read lock-free by the audio thread.
struct BarCache
{
    std::uint64_t baseBar{ 0 };
    std::vector<Bar> bars;          // bars[i] == absolute bar (baseBar + i)
    ComposeParams params;
    std::size_t meterVersion{ 0 }; // the TimeMap meter version these bars were composed for

    const Bar* bar (std::uint64_t absoluteBar) const noexcept
    {
        if (absoluteBar < baseBar) return nullptr;
        const std::uint64_t i = absoluteBar - baseBar;
        return i < bars.size() ? &bars[i] : nullptr;
    }
};

// A worker that keeps a rolling window of `windowBars` composed bars around the
// transport position, recomposing when the params or the needed window move.
// The audio thread calls currentCache() (lock-free) and reads a bar; it never
// composes. The worker owns the style/persona and the engine RNG seeding.
class ComposeWorker
{
public:
    ComposeWorker (StyleDef style, PersonaDef persona, std::size_t windowBars = 8);
    // With a song structure: each bar is composed in its part's section
    // (composeBarInSection). An empty structure falls back to the plain style.
    ComposeWorker (StyleDef style, PersonaDef persona, SongStructure structure, std::size_t windowBars = 8);
    ~ComposeWorker();

    // Non-realtime threads (UI, tests): the current published cache (may be
    // null before the first publish), as a shared copy.
    std::shared_ptr<const BarCache> currentCache() const { return cache_.load(); }

    // Audio thread only: a wait-free read scope on the published cache (no
    // lock, no free on this thread). One per block; do not nest.
    RtSnapshot<BarCache>::RealtimeRead realtimeCache() noexcept { return RtSnapshot<BarCache>::RealtimeRead (cache_); }

    // Audio thread (the ONE caller): ask the worker to keep the window centred
    // near `bar` and to use `params`. Wait-free: no lock, no wake call -- it
    // writes a seqlock the worker polls (at most kRequestPoll later).
    void request (std::uint64_t bar, ComposeParams params) noexcept;

    /**
     * The song's learned meter map (owned by the caller, outliving the worker).
     * A bar the map knows is composed in ITS meter; others in the request's
     * (the host's current) meter. nullptr = no map.
     * @param map the map, written by the audio thread, read here.
     */
    void setTimeMap (const TimeMap* map) noexcept { timeMap_.store (map, std::memory_order_release); }

    // UI thread: swap the style/persona (and optionally structure). Thread-safe:
    // the audio thread only reads the published cache (atomic), never these
    // fields -- they are guarded by the worker's own mutex and a forced
    // recompose follows. Lets a style/drummer/structure picker change live.
    void reconfigure (StyleDef style, PersonaDef persona);
    void reconfigureStructure (SongStructure structure);

    // UI thread: supply the resolved per-part override definitions (by asset
    // id). When a Part names a styleOverride/personaOverride, the worker
    // composes that bar with the override instead of the global style/drummer.
    // The processor (which owns the asset library) resolves ids to defs and
    // hands the maps here; the worker never touches the library itself.
    // `percussion`: the percussion styles the parts name (Part::percussionStyleOverride), which
    // a part's percussionist plays instead of the song's (setPercussionStyle).
    void setOverrides (std::map<std::string, StyleDef> styles, std::map<std::string, PersonaDef> personas,
                       std::map<std::string, PercussionStyleDef> percussion = {});

    // UI thread: the song's mood (a mood id of the global drummer; empty = none). Every part
    // plays it unless it names its own (dp::withPartMoods). A change recomposes the window.
    void setSongMood (std::string id);

    /**
     * UI thread: the percussion style a percussionist plays (the global drummer and every part's
     * percussionist); a drummer ignores it. std::nullopt: none (a percussionist plays nothing of
     * its own). A change recomposes the window.
     * @param style the percussion style.
     */
    void setPercussionStyle (std::optional<PercussionStyleDef> style);

    /**
     * UI thread: the user's notes (the Bar Lab). The worker plays each bar's (resolveEdits, by
     * its part, bar and repeat in the song it composes) over the composed bar, through the kit,
     * so they survive recomposition. A change recomposes the window.
     * @param edits the layer's edits.
     */
    void setBarEdits (BarEdits edits);

    // UI thread: the kit in effect. Every composed bar goes through it
    // (applyKitRouting): muted pieces go silent, redirected ones move, absent
    // ones get their stand-in. nullptr = no kit (every piece plays). A change
    // recomposes the window, like a style change.
    void setKit (std::shared_ptr<const KitDef> kit);

    // Compose `count` bars from `baseBar` with EXACTLY the playback path
    // (sections, part overrides, fills, pocket, perc limit, Timing, bar edits,
    // flam anchoring). Thread-safe (snapshots its inputs under the lock), off
    // the audio thread only. The worker's own window uses it; .mid export uses
    // it too, so an export is what playback plays.
    std::shared_ptr<const BarCache> composeBars (std::uint64_t baseBar, std::size_t count, ComposeParams params) const;

    /**
     * The bars of part `partIndex` as the drummer plays them, before the kit,
     * the percussion limit, the Timing slider and the bar edits: what a part
     * lock freezes. Off the audio thread only.
     * @param partIndex the part.
     * @param params the composition params in effect (power, accents, meter).
     * @return one FrozenBar per played bar of the part (reps included); empty
     *         for a part that does not exist.
     */
    std::vector<FrozenBar> composePartForLock (std::size_t partIndex, ComposeParams params) const;

    /**
     * Offline rendering only (a bounce: no deadline, so it may compose and
     * allocate): make sure the window holding `bar` is composed now, so a
     * render faster than real time never outruns the worker. Must not be
     * called while holding a realtimeCache() read.
     * @param bar the bar about to play.
     * @param params the composition params of this block.
     */
    void ensureComposed (std::uint64_t bar, ComposeParams params);

    // Deterministic per-bar seed (same bar index -> same bar).
    static std::uint64_t barSeed (std::uint64_t barIndex) noexcept { return 0x9E3779B97F4A7C15ULL * (barIndex + 1); }

private:
    void run();
    // composeBars' body; `performance` stops before the kit, perc limit, Timing,
    // bar edits and the bar-line jitter bound (composePartForLock).
    std::shared_ptr<const BarCache> compose (std::uint64_t baseBar, std::size_t count, ComposeParams params,
                                             bool performance) const;
    // The params bar `barIndex` composes with: the host's, in the meter the
    // learned map knows for that bar.
    static ComposeParams paramsAt (std::uint64_t barIndex, ComposeParams hostParams, const TimeMap* map) noexcept;
    // Whether cache `c` already holds `bar` and the next one, composed with `params`.
    bool covers (const BarCache* c, std::uint64_t bar, const ComposeParams& params) const;

    StyleDef style_;
    PersonaDef persona_;
    std::string songMood_;
    SongStructure structure_;
    std::map<std::string, StyleDef> overrideStyles_;
    std::map<std::string, PersonaDef> overridePersonas_;
    std::optional<PercussionStyleDef> percussionStyle_;
    std::map<std::string, PercussionStyleDef> overridePercussion_; // a part's own, by id
    BarEdits barEdits_;
    std::shared_ptr<const KitDef> kit_;
    std::size_t windowBars_;

    RtSnapshot<BarCache> cache_; // published by the worker; audio reads it wait-free

    // UI -> worker channel (reconfigure, overrides, bar edits): mutex + wake.
    mutable std::mutex m_;
    std::condition_variable cv_;

    // Audio -> worker request channel: a single-writer seqlock on atomics (H.
    // Boehm, "Can seqlocks get along with programming language memory
    // models?", 2012). The audio thread never locks or wakes anyone; the worker
    // notices a new request within kRequestPoll while requests keep coming, and
    // backs off to kIdlePoll when they stop (a stopped transport sends none:
    // no 1000 wakes/s per idle instance). A bar is long next to 16 ms, and the
    // cache composes ahead, so the backoff never makes playback late.
    struct Request
    {
        std::uint64_t bar{ 0 };
        ComposeParams params{};
    };
    static_assert (std::is_trivially_copyable_v<Request>);
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    static constexpr std::size_t kRequestWords = (sizeof (Request) + 7) / 8;
    static constexpr std::chrono::milliseconds kRequestPoll{ 1 };
    static constexpr std::chrono::milliseconds kIdlePoll{ 16 };

    void writeRequest (const Request& r) noexcept;            // audio thread only
    std::pair<std::uint64_t, Request> readRequest() const noexcept; // worker: (generation, request)

    std::atomic<const TimeMap*> timeMap_{ nullptr };
    std::atomic<std::uint64_t> reqSeq_{ 0 }; // even = stable, odd = being written
    std::array<std::atomic<std::uint64_t>, kRequestWords> reqWords_{};
    Request lastReq_{};       // audio thread only: skip unchanged requests
    bool hasLastReq_{ false }; // audio thread only
    bool dirty_{ true };
    bool forceRecompose_{ false };
    bool stop_{ false };
    std::thread thread_;
};

} // namespace dp
