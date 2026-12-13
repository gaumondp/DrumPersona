// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// RtSnapshot<T>: an immutable value published by non-realtime threads (UI,
// compose worker) and read by ONE realtime thread (processBlock) wait-free --
// no lock, no allocation, no free on the audio thread (AGENTS.md hard rule 2).
//
// It replaces std::atomic_load / atomic_store on a shared_ptr, which libc++
// implements with a mutex (__get_sp_mut), and whose last reference could be
// dropped -- i.e. the object freed -- on the audio thread.
//
// Algorithm: farbot's NonRealtimeMutatable (Fabian Renn-Giles & Dave Rowland,
// "Real-time 101", ADC 2019; https://github.com/hogliux/farbot, MIT), adapted
// to immutable shared_ptr snapshots:
//   * the realtime reader takes the live slot with exchange(nullptr) and puts
//     it back when done (two atomic ops, wait-free);
//   * a publisher spins on compare_exchange until the slot is back (so it never
//     swaps an object out from under the reader), then frees the old slot on
//     ITS thread. Publishers serialise on a mutex the reader never touches.
// A null value is allowed: the slot always exists, only its value may be empty.

#include <atomic>
#include <cassert>
#include <memory>
#include <mutex>
#include <thread>

namespace dp
{

template <typename T> class RtSnapshot
{
    struct Slot
    { std::shared_ptr<const T> value; };

public:
    RtSnapshot() : owned_ (std::make_unique<Slot>()), live_ (owned_.get()) {}

    ~RtSnapshot()
    {
        // Never destroy while the realtime thread holds the slot.
        while (live_.load (std::memory_order_acquire) == nullptr) std::this_thread::yield();
    }

    RtSnapshot (const RtSnapshot&) = delete;
    RtSnapshot& operator= (const RtSnapshot&) = delete;

    /**
     * Publish `value` (non-realtime thread). Waits, if needed, until the
     * realtime reader has released the current slot, then frees it here.
     * @param value the new snapshot (may be null).
     */
    void publish (std::shared_ptr<const T> value)
    {
        auto next = std::make_unique<Slot>();
        next->value = std::move (value);
        std::lock_guard<std::mutex> lk (m_);
        Slot* expected = owned_.get();
        while (
            ! live_.compare_exchange_weak (expected, next.get(), std::memory_order_acq_rel, std::memory_order_relaxed))
        {
            expected = owned_.get(); // nullptr seen: the reader holds it -- wait
            std::this_thread::yield();
        }
        owned_ = std::move (next); // the old slot (and maybe its value) dies on this thread
    }

    /**
     * The current snapshot, for a non-realtime thread.
     * @return a shared copy (keeps the value alive as long as the caller wants).
     */
    std::shared_ptr<const T> load() const
    {
        std::lock_guard<std::mutex> lk (m_);
        return owned_->value;
    }

    /** Realtime-thread read scope: get() stays valid until it is destroyed.
        Only ONE realtime thread may read, and scopes must not nest. */
    class RealtimeRead
    {
    public:
        /** @param s the snapshot to read */
        explicit RealtimeRead (RtSnapshot& s) noexcept
            : s_ (s), slot_ (s.live_.exchange (nullptr, std::memory_order_acquire))
        { assert (slot_ != nullptr && "RtSnapshot: one realtime reader, no nested reads"); }
        ~RealtimeRead() { s_.live_.store (slot_, std::memory_order_release); }

        RealtimeRead (const RealtimeRead&) = delete;
        RealtimeRead& operator= (const RealtimeRead&) = delete;

        /** @return the value, or nullptr when none is published (or, in a
            release build, on a forbidden nested read: no value beats a crash) */
        const T* get() const noexcept { return slot_ != nullptr ? slot_->value.get() : nullptr; }
        const T* operator->() const noexcept { return get(); }
        /** @return the value (only when non-null) */
        const T& operator*() const noexcept { return *get(); }
        explicit operator bool() const noexcept { return get() != nullptr; }

    private:
        RtSnapshot& s_;
        Slot* slot_;
    };

private:
    std::unique_ptr<Slot> owned_; // guarded by m_ (writers); the reader only sees live_
    std::atomic<Slot*> live_;     // == owned_.get(), or nullptr while the reader holds it
    mutable std::mutex m_;
};

} // namespace dp
