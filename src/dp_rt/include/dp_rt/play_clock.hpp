// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Where the playhead is, for a screen that refreshes between two audio blocks (L4, no JUCE).
//
// The audio thread knows the playhead once per block (a block of 1024 samples at 48 kHz is 21 ms).
// A screen that only reads that value shows it in steps, and on average half a block late. The audio
// thread therefore also publishes WHEN the block started (a clock both threads read) and how fast the
// bar goes, and the screen moves the playhead on from there. It never goes past where the next block
// starts: a block that is late holds the playhead, it does not run it ahead of the sound.

#include <algorithm>
#include <cmath>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <type_traits>

namespace dp
{

/** The playhead at the start of an audio block. */
struct PlayPoint
{
    std::uint64_t bar{ 0 };        ///< the bar the block is in (0 until the first block)
    double phase{ 0.0 };           ///< the playhead inside that bar at the block's start, 0..1
    double barsPerSecond{ 0.0 };   ///< how fast the bar goes (0 when the tempo is unknown)
    double atSeconds{ 0.0 };       ///< when the block started, on a clock the screen also reads
    double horizonSeconds{ 0.0 };  ///< the block's length: the playhead is never moved on further than this
};

static_assert (std::is_trivially_copyable_v<PlayPoint>);

/** The last phase drawn inside a bar: the next bar starts with the next block, not before. */
inline constexpr double kLastPhase = 0.9999;

/**
 * Where to draw the playhead.
 * @param p the last published block.
 * @param nowSeconds the screen's clock, the one `atSeconds` was taken on.
 * @param leadSeconds how far ahead of the sound to draw (a screen shows a frame some time after it is drawn).
 * @return the phase in the bar, at most kLastPhase.
 */
inline double phaseAt (const PlayPoint& p, double nowSeconds, double leadSeconds = 0.0) noexcept
{
    const double since = std::clamp (nowSeconds - p.atSeconds, 0.0, std::max (0.0, p.horizonSeconds));
    const double phase = p.phase + (since + leadSeconds) * p.barsPerSecond;
    return std::clamp (phase, std::min (p.phase, kLastPhase), kLastPhase);
}

/** A place in the song: a bar and the playhead inside it. */
struct PlayPos
{
    std::uint64_t bar{ 0 };
    double phase{ 0.0 }; ///< 0..1
};

/**
 * Where to draw the playhead, the bar included: a block that ends in the next bar, or a lead that
 * reaches into it, puts the playhead in the next bar (so its first beat lights on time).
 * @param p the last published block.
 * @param nowSeconds the screen's clock, the one `atSeconds` was taken on.
 * @param leadSeconds how far ahead of the sound to draw (negative: behind it, for a host that renders early).
 * @return the bar and the phase in it.
 */
inline PlayPos positionAt (const PlayPoint& p, double nowSeconds, double leadSeconds = 0.0) noexcept
{
    const double since = std::clamp (nowSeconds - p.atSeconds, 0.0, std::max (0.0, p.horizonSeconds));
    // Behind the block by at most one bar (the bar cache keeps one bar behind the playhead), and
    // never before the song's first bar.
    const double lowest = p.bar == 0 ? 0.0 : -1.0 + 1e-9;
    const double at = std::max (lowest, p.phase + (since + leadSeconds) * p.barsPerSecond);
    const double whole = std::floor (at);
    return PlayPos{ (std::uint64_t) ((std::int64_t) p.bar + (std::int64_t) whole), at - whole };
}

/** The playhead in a view of consecutive bars: which of them, and where in it. */
struct ViewPlayhead
{
    std::size_t view{ 0 };
    double phase{ 0.0 }; ///< 0..1
};

/**
 * @param at where the playhead is.
 * @param firstBar the first bar of the view.
 * @param count how many consecutive bars the view shows.
 * @return the playhead in the view, or nothing when it is before the view, past it, or the view is empty.
 */
inline std::optional<ViewPlayhead> playheadInView (const PlayPos& at, std::uint64_t firstBar,
                                                   std::size_t count) noexcept
{
    if (at.bar < firstBar || at.bar - firstBar >= (std::uint64_t) count) return std::nullopt;
    return ViewPlayhead{ (std::size_t) (at.bar - firstBar), at.phase };
}

/**
 * The first bar of a view that follows the playhead, as a DAW pages: the view stays while the
 * playing bar is in it, and starts at the playing bar when the playhead leaves it (past the last
 * bar, or back before the first when the song loops).
 * @param playingBar the bar that plays.
 * @param firstBar the first bar shown now.
 * @param count how many consecutive bars the view shows.
 * @return the first bar to show.
 */
inline std::uint64_t pageFirstBar (std::uint64_t playingBar, std::uint64_t firstBar, std::size_t count) noexcept
{ return playingBar >= firstBar && playingBar - firstBar < (std::uint64_t) count ? firstBar : playingBar; }

/**
 * One writer (the audio thread), one reader (the screen): a seqlock on atomics (H. Boehm, "Can
 * seqlocks get along with programming language memory models?", 2012), the same as the bar
 * cache's request channel. The writer never waits and never allocates.
 */
class PlayClock
{
public:
    /** Audio thread only. @param p the block that is starting. */
    void publish (const PlayPoint& p) noexcept
    {
        std::array<std::uint64_t, kWords> words{};
        std::memcpy (words.data(), &p, sizeof p);
        const auto seq = seq_.load (std::memory_order_relaxed);
        seq_.store (seq + 1, std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_release);
        for (std::size_t i = 0; i < kWords; ++i) words_[i].store (words[i], std::memory_order_relaxed);
        seq_.store (seq + 2, std::memory_order_release);
    }

    /** @return the last block published, whole (the default point before the first). */
    PlayPoint read() const noexcept
    {
        for (;;)
        {
            const auto before = seq_.load (std::memory_order_acquire);
            if ((before & 1U) != 0) continue; // being written
            std::array<std::uint64_t, kWords> words{};
            for (std::size_t i = 0; i < kWords; ++i) words[i] = words_[i].load (std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_acquire);
            if (seq_.load (std::memory_order_relaxed) != before) continue;
            PlayPoint p;
            std::memcpy (static_cast<void*> (&p), words.data(), sizeof p);
            return p;
        }
    }

private:
    static constexpr std::size_t kWords = (sizeof (PlayPoint) + 7) / 8;
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);

    std::atomic<std::uint64_t> seq_{ 0 }; // even = stable, odd = being written
    std::array<std::atomic<std::uint64_t>, kWords> words_{};
};

} // namespace dp
