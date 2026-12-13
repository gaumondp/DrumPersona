// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// One bit per piece (bit i = Piece ordinal i), for up to 128 pieces: the plain value, and
// the lock-free one the audio thread shares with the UI (hits, audition, solo, mute). Two
// 64-bit words, because the drum pieces and the percussion slots together pass 64.
// Header-only, no allocation, no lock.

#include "dp_model/domain.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace dp
{

struct PieceMask
{
    static constexpr int kBits = 128;
    std::array<std::uint64_t, 2> words{};

    /**
     * Every bit set.
     * @return the full mask.
     */
    static constexpr PieceMask all() noexcept { return PieceMask{ { ~std::uint64_t{ 0 }, ~std::uint64_t{ 0 } } }; }

    /**
     * Set or clear one piece.
     * @param p the piece.
     * @param on true to set, false to clear.
     */
    constexpr void set (Piece p, bool on = true) noexcept
    {
        const auto i = static_cast<std::size_t> (p);
        if (i >= (std::size_t) kBits) return;
        const auto bit = std::uint64_t{ 1 } << (i % 64);
        if (on)
            words[i / 64] |= bit;
        else
            words[i / 64] &= ~bit;
    }

    /**
     * @param p the piece.
     * @return whether its bit is set.
     */
    constexpr bool test (Piece p) const noexcept
    {
        const auto i = static_cast<std::size_t> (p);
        return i < (std::size_t) kBits && ((words[i / 64] >> (i % 64)) & 1u) != 0;
    }

    /** @return whether any bit is set. */
    constexpr bool any() const noexcept { return (words[0] | words[1]) != 0; }

    /** @return how many bits are set. */
    constexpr int count() const noexcept { return bitsIn (words[0]) + bitsIn (words[1]); }

    friend constexpr PieceMask operator& (PieceMask a, PieceMask b) noexcept
    { return PieceMask{ { a.words[0] & b.words[0], a.words[1] & b.words[1] } }; }
    friend constexpr PieceMask operator| (PieceMask a, PieceMask b) noexcept
    { return PieceMask{ { a.words[0] | b.words[0], a.words[1] | b.words[1] } }; }
    friend constexpr PieceMask operator~(PieceMask a) noexcept { return PieceMask{ { ~a.words[0], ~a.words[1] } }; }
    friend constexpr bool operator== (PieceMask a, PieceMask b) noexcept
    { return a.words[0] == b.words[0] && a.words[1] == b.words[1]; }
    friend constexpr bool operator!= (PieceMask a, PieceMask b) noexcept { return ! (a == b); }

private:
    /**
     * The set bits of a word (C++17 has no std::popcount).
     * @param w the word.
     * @return how many bits are set.
     */
    static constexpr int bitsIn (std::uint64_t w) noexcept
    {
        int n = 0;
        for (; w != 0; w &= w - 1) ++n;
        return n;
    }
};

static_assert (kNumPieces <= PieceMask::kBits, "PieceMask holds one bit per piece");

// The mask shared between the audio thread and the UI. Each word is its own atomic: a bit is
// set, cleared or taken without a lock, and no bit set by one side is ever lost. A load reads
// the two words one after the other, so a change landing between them may show in one word
// before the other: harmless for what it carries (hit lights, auditions, solo and mute,
// which apply at the next block anyway).
class AtomicPieceMask
{
public:
    static constexpr bool kLockFree = std::atomic<std::uint64_t>::is_always_lock_free;
    static_assert (kLockFree, "the audio thread must never wait on this mask");

    /**
     * Set or clear one piece.
     * @param p the piece.
     * @param on true to set, false to clear.
     */
    void set (Piece p, bool on = true) noexcept
    {
        const auto i = static_cast<std::size_t> (p);
        if (i >= (std::size_t) PieceMask::kBits) return;
        const auto bit = std::uint64_t{ 1 } << (i % 64);
        if (on)
            words_[i / 64].fetch_or (bit, std::memory_order_relaxed);
        else
            words_[i / 64].fetch_and (~bit, std::memory_order_relaxed);
    }

    /**
     * @param p the piece.
     * @return whether its bit is set now.
     */
    bool test (Piece p) const noexcept
    {
        const auto i = static_cast<std::size_t> (p);
        return i < (std::size_t) PieceMask::kBits
            && ((words_[i / 64].load (std::memory_order_relaxed) >> (i % 64)) & 1u) != 0;
    }

    /** @return the bits now. */
    PieceMask load() const noexcept
    { return PieceMask{ { words_[0].load (std::memory_order_relaxed), words_[1].load (std::memory_order_relaxed) } }; }

    /**
     * Take every bit and clear them (each word in one atomic step, so none is lost).
     * @return the bits that were set.
     */
    PieceMask exchangeClear() noexcept
    {
        return PieceMask{ { words_[0].exchange (0, std::memory_order_relaxed),
                            words_[1].exchange (0, std::memory_order_relaxed) } };
    }

    /** Clear every bit. */
    void clear() noexcept
    {
        words_[0].store (0, std::memory_order_relaxed);
        words_[1].store (0, std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<std::uint64_t>, 2> words_{};
};

} // namespace dp
