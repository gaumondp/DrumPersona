// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// RtSnapshot: an immutable value published by non-realtime threads and read
// wait-free by ONE realtime thread (farbot NonRealtimeMutatable algorithm).
#include "dp_rt/rt_snapshot.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

using dp::RtSnapshot;

namespace
{
// Two fields that must always agree: a torn or freed read shows up as a mismatch.
struct Pair
{
    int a{ 0 }, b{ 0 };
    std::thread::id* freedOn{ nullptr }; // where the destructor ran (if tracked)
    ~Pair()
    {
        if (freedOn != nullptr) *freedOn = std::this_thread::get_id();
    }
};
} // namespace

TEST_CASE ("an empty snapshot reads null on both sides", "[rt][snapshot]")
{
    RtSnapshot<Pair> s;
    CHECK (s.load() == nullptr);
    RtSnapshot<Pair>::RealtimeRead r (s);
    CHECK (r.get() == nullptr);
}

TEST_CASE ("both sides read what was last published", "[rt][snapshot]")
{
    RtSnapshot<Pair> s;
    s.publish (std::make_shared<const Pair> (Pair{ 1, 1, nullptr }));
    s.publish (std::make_shared<const Pair> (Pair{ 2, 2, nullptr }));
    REQUIRE (s.load() != nullptr);
    CHECK (s.load()->a == 2);
    {
        RtSnapshot<Pair>::RealtimeRead r (s);
        REQUIRE (r.get() != nullptr);
        CHECK (r.get()->a == 2);
    }
    s.publish (nullptr); // clearing is a publish too
    CHECK (s.load() == nullptr);
}

TEST_CASE ("a publish waits until the realtime reader lets go", "[rt][snapshot]")
{
    RtSnapshot<Pair> s;
    s.publish (std::make_shared<const Pair> (Pair{ 1, 1, nullptr }));
    std::atomic<bool> published{ false };
    std::thread writer;
    {
        RtSnapshot<Pair>::RealtimeRead r (s);
        writer = std::thread ([&] {
            s.publish (std::make_shared<const Pair> (Pair{ 2, 2, nullptr }));
            published = true;
        });
        std::this_thread::sleep_for (std::chrono::milliseconds (50));
        CHECK_FALSE (published.load()); // the object the reader holds is still alive
        CHECK (r.get()->a == 1);
    }
    writer.join();
    CHECK (published.load());
    CHECK (s.load()->a == 2);
}

TEST_CASE ("the realtime thread never frees an object", "[rt][snapshot]")
{
    RtSnapshot<Pair> s;
    std::thread::id freedOn;
    s.publish (std::make_shared<const Pair> (Pair{ 1, 1, &freedOn }));

    std::thread::id readerId;
    std::thread reader ([&] {
        readerId = std::this_thread::get_id();
        RtSnapshot<Pair>::RealtimeRead r (s);
        std::this_thread::sleep_for (std::chrono::milliseconds (20)); // writer replaces meanwhile
    });
    std::this_thread::sleep_for (std::chrono::milliseconds (5));
    s.publish (std::make_shared<const Pair> (Pair{ 2, 2, nullptr })); // old one freed HERE
    reader.join();
    CHECK (freedOn == std::this_thread::get_id());
    CHECK (freedOn != readerId);
}

TEST_CASE ("concurrent publishes never give the reader a torn or dead object", "[rt][snapshot]")
{
    RtSnapshot<Pair> s;
    s.publish (std::make_shared<const Pair> (Pair{ 0, 0, nullptr }));
    std::atomic<bool> stop{ false };
    std::atomic<int> bad{ 0 }, reads{ 0 };

    std::thread reader ([&] {
        while (! stop.load())
        {
            RtSnapshot<Pair>::RealtimeRead r (s);
            if (const auto* p = r.get(); p == nullptr || p->a != p->b) ++bad;
            ++reads;
        }
    });
    // Publish only once the reader runs: on a loaded machine the thread may not
    // be scheduled before all the publishes are done, and the test would race nothing.
    while (reads.load() == 0) std::this_thread::yield();
    for (int i = 1; i <= 20000; ++i) s.publish (std::make_shared<const Pair> (Pair{ i, i, nullptr }));
    stop = true;
    reader.join();
    CHECK (bad.load() == 0);
    CHECK (reads.load() > 0);
    CHECK (s.load()->a == 20000);
}
