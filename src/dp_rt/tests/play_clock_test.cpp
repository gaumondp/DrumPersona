// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_rt/play_clock.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <thread>

using Catch::Approx;
using dp::PlayClock;
using dp::PlayPoint;

TEST_CASE ("a published play point reads back whole", "[rt][playclock]")
{
    PlayClock clock;
    CHECK (clock.read().bar == 0); // nothing published yet
    clock.publish (PlayPoint{ 7, 0.25, 0.5, 10.0, 0.01 });
    const auto p = clock.read();
    CHECK (p.bar == 7);
    CHECK (p.phase == 0.25);
    CHECK (p.barsPerSecond == 0.5);
    CHECK (p.atSeconds == 10.0);
    CHECK (p.horizonSeconds == 0.01);
}

TEST_CASE ("between two blocks the playhead moves on with the clock, as far as the next block and no further",
           "[rt][playclock]")
{
    // A bar every 2 s (0.5 bars/s); the block started at t = 10 s and lasts 10 ms.
    const PlayPoint p{ 1, 0.25, 0.5, 10.0, 0.010 };
    CHECK (dp::phaseAt (p, 10.000) == Approx (0.25));
    CHECK (dp::phaseAt (p, 10.004) == Approx (0.25 + 0.004 * 0.5));
    CHECK (dp::phaseAt (p, 10.010) == Approx (0.25 + 0.010 * 0.5));
    // The next block is late (a busy host): hold where it would start, never run past it.
    CHECK (dp::phaseAt (p, 10.500) == Approx (0.25 + 0.010 * 0.5));
    // A clock read from before the block (two clocks never agree to the microsecond): the block's start.
    CHECK (dp::phaseAt (p, 9.990) == Approx (0.25));
}

TEST_CASE ("a lead moves the playhead ahead, to meet a screen that shows it late", "[rt][playclock]")
{
    const PlayPoint p{ 1, 0.25, 0.5, 10.0, 0.010 };
    CHECK (dp::phaseAt (p, 10.004, 0.020) == Approx (0.25 + (0.004 + 0.020) * 0.5));
    // It stays continuous where the next block takes over: its start (0.255) plus the same lead.
    const PlayPoint next{ 1, 0.255, 0.5, 10.010, 0.010 };
    CHECK (dp::phaseAt (p, 10.010, 0.020) == Approx (dp::phaseAt (next, 10.010, 0.020)));
}

TEST_CASE ("past the end of the bar the playhead is in the next one, at the right place", "[rt][playclock]")
{
    // The block starts at 0.99 of bar 3; at 0.5 bars/s, 40 ms later is 0.01 into bar 4.
    const PlayPoint p{ 3, 0.99, 0.5, 10.0, 0.050 };
    const auto at = dp::positionAt (p, 10.040);
    CHECK (at.bar == 4);
    CHECK (at.phase == Approx (0.01));
    // A lead that reaches into the next bar does the same, so beat 1 lights on time.
    const auto led = dp::positionAt (p, 10.000, 0.040);
    CHECK (led.bar == 4);
    CHECK (led.phase == Approx (0.01));
    // Inside the bar.
    const auto in = dp::positionAt (p, 10.010);
    CHECK (in.bar == 3);
    CHECK (in.phase == Approx (0.995));
}

TEST_CASE ("a negative offset draws behind the block, in the previous bar when it reaches back that far",
           "[rt][playclock]")
{
    // A host that renders ahead of what is heard (REAPER's anticipative processing) publishes blocks
    // early: the visualizer is moved back to meet the sound.
    const PlayPoint p{ 3, 0.10, 0.5, 10.0, 0.010 };
    const auto back = dp::positionAt (p, 10.0, -0.040); // 0.02 of a bar back
    CHECK (back.bar == 3);
    CHECK (back.phase == Approx (0.08));
    const auto prev = dp::positionAt (p, 10.0, -0.400); // 0.2 back: into bar 2
    CHECK (prev.bar == 2);
    CHECK (prev.phase == Approx (0.90));
    // Never more than one bar back (the bars before it are not kept), never before bar 0.
    CHECK (dp::positionAt (p, 10.0, -5.0).bar == 2);
    const PlayPoint first{ 0, 0.05, 0.5, 10.0, 0.010 };
    CHECK (dp::positionAt (first, 10.0, -0.4).bar == 0);
    CHECK (dp::positionAt (first, 10.0, -0.4).phase == Approx (0.0));
}

TEST_CASE ("in a view of bars, the playhead is in one of them with its phase, or outside", "[rt][playclock][view]")
{
    using dp::PlayPos;
    // Three bars from bar 4: bars 4, 5 and 6.
    const auto in = dp::playheadInView (PlayPos{ 5, 0.25 }, 4, 3);
    REQUIRE (in.has_value());
    CHECK (in->view == 1);
    CHECK (in->phase == Approx (0.25));
    CHECK (dp::playheadInView (PlayPos{ 4, 0.0 }, 4, 3)->view == 0);
    CHECK (dp::playheadInView (PlayPos{ 6, 0.99 }, 4, 3)->view == 2);
    CHECK_FALSE (dp::playheadInView (PlayPos{ 3, 0.9 }, 4, 3).has_value()); // before the view
    CHECK_FALSE (dp::playheadInView (PlayPos{ 7, 0.0 }, 4, 3).has_value()); // after it
    CHECK_FALSE (dp::playheadInView (PlayPos{ 4, 0.5 }, 4, 0).has_value()); // nothing shown
}

TEST_CASE ("a view pages to the playing bar only when the playhead leaves it", "[rt][playclock][view]")
{
    CHECK (dp::pageFirstBar (4, 4, 3) == 4); // inside: it stays
    CHECK (dp::pageFirstBar (5, 4, 3) == 4);
    CHECK (dp::pageFirstBar (6, 4, 3) == 4); // the last bar of the view is still inside
    CHECK (dp::pageFirstBar (7, 4, 3) == 7); // it ran past the view: the view starts at the playing bar
    CHECK (dp::pageFirstBar (2, 4, 3) == 2); // the song looped back
    CHECK (dp::pageFirstBar (9, 4, 1) == 9); // one bar at a time: it follows every bar
    CHECK (dp::pageFirstBar (9, 4, 0) == 9); // nothing shown: start at the playing bar
}

TEST_CASE ("with no tempo the playhead stays where it was published", "[rt][playclock]")
{
    const PlayPoint p{ 1, 0.4, 0.0, 10.0, 0.010 };
    CHECK (dp::phaseAt (p, 10.005, 0.020) == Approx (0.4));
}

TEST_CASE ("a reader on another thread never sees half of a point", "[rt][playclock][stress]")
{
    // Every field of point i is a function of i: a torn read would break the relations.
    PlayClock clock;
    std::atomic<bool> stop{ false };
    std::thread audio ([&] {
        for (std::uint64_t i = 1; i <= 200000 && ! stop.load(); ++i)
            clock.publish (PlayPoint{ i, (double) i * 1e-6, (double) i * 2.0, (double) i * 3.0, (double) i * 4.0 });
        stop.store (true);
    });
    std::uint64_t reads = 0, bad = 0;
    while (! stop.load())
    {
        const auto p = clock.read();
        if (p.bar == 0) continue;
        ++reads;
        const bool whole = p.phase == (double) p.bar * 1e-6 && p.barsPerSecond == (double) p.bar * 2.0
            && p.atSeconds == (double) p.bar * 3.0 && p.horizonSeconds == (double) p.bar * 4.0;
        if (! whole) ++bad;
    }
    audio.join();
    CHECK (bad == 0);
    CHECK (reads > 0);
}
