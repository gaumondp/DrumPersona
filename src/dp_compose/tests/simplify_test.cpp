// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_compose/simplify.hpp"

#include <algorithm>

using namespace dp;

namespace
{
const std::vector<std::uint16_t> kPulses = { 0, 4, 8, 12 }; // 4/4 on sixteenths

Event hit (std::uint16_t tick, Piece piece, std::uint8_t vel, Limb limb = Limb::RightHand)
{
    Event e;
    e.tick = tick;
    e.piece = piece;
    e.velocity = vel;
    e.limb = limb;
    return e;
}

/** A busy 4/4 rock bar on 16ths (4 ticks a beat): hats on every 16th, kicks, backbeat, ghosts, a tom. */
std::vector<Event> busyBar()
{
    std::vector<Event> b;
    for (std::uint16_t t = 0; t < 16; ++t) b.push_back (hit (t, Piece::ClosedHat, 70));
    for (const std::uint16_t t : { 0, 6, 8, 11 }) b.push_back (hit (t, Piece::Kick, 100, Limb::RightFoot));
    for (const std::uint16_t t : { 4, 12 }) b.push_back (hit (t, Piece::Snare, 110, Limb::LeftHand));
    for (const std::uint16_t t : { 7, 14 }) b.push_back (hit (t, Piece::Snare, 40, Limb::LeftHand)); // ghosts
    b.push_back (hit (15, Piece::HighTom, 90, Limb::LeftHand));
    b.push_back (hit (0, Piece::Crash1, 105));
    return b;
}

bool contains (const std::vector<Event>& v, const Event& e)
{
    return std::any_of (v.begin(), v.end(), [&e] (const Event& x) {
        return x.tick == e.tick && x.piece == e.piece && x.limb == e.limb && x.velocity == e.velocity;
    });
}
} // namespace

TEST_CASE ("Simplify only takes notes away, more as it rises, and keeps every velocity", "[simplify]")
{
    const auto full = busyBar();
    auto none = full;
    simplifyBar (none, kPulses, 2, 0.0f, 42, false);
    CHECK (none.size() == full.size()); // 0: the drummer as it plays

    std::vector<Event> previous = full;
    for (const float s : { 0.1f, 0.25f, 0.4f, 0.5f, 0.6f, 0.75f, 0.9f, 1.0f })
    {
        auto bar = full;
        simplifyBar (bar, kPulses, 2, s, 42, false);
        INFO ("simplify " << s);
        CHECK (bar.size() <= previous.size());
        for (const auto& e : bar)
        {
            CHECK (contains (previous, e)); // a subset of the less simple bar, velocities untouched
        }
        previous = bar;
    }
    // At the top: only the essentials (kick on 1, backbeat, the hat on the beats, the crash on 1).
    std::vector<std::pair<std::uint16_t, Piece>> left;
    for (const auto& e : previous) left.emplace_back (e.tick, e.piece);
    std::sort (left.begin(), left.end());
    const std::vector<std::pair<std::uint16_t, Piece>> essentials = {
        { 0, Piece::Kick },      { 0, Piece::ClosedHat }, { 0, Piece::Crash1 }, { 4, Piece::Snare },
        { 4, Piece::ClosedHat }, { 8, Piece::ClosedHat }, { 12, Piece::Snare }, { 12, Piece::ClosedHat },
    };
    auto want = essentials;
    std::sort (want.begin(), want.end());
    CHECK (left == want);
}

TEST_CASE ("Simplify keeps the time where the drummer keeps it, a hi-hat sent to the floor tom too", "[simplify]")
{
    std::vector<Event> bar;
    for (std::uint16_t t = 0; t < 16; ++t) bar.push_back (hit (t, Piece::FloorTom, 70)); // right hand
    bar.push_back (hit (6, Piece::HighTom, 80, Limb::LeftHand));                       // a fill-in: goes
    simplifyBar (bar, kPulses, 2, 1.0f, 11, false);
    std::vector<std::uint16_t> ticks;
    for (const auto& e : bar) ticks.push_back (e.tick);
    CHECK (ticks == std::vector<std::uint16_t>{ 0, 4, 8, 12 });
}

TEST_CASE ("Simplify on a percussionist keeps its pulse on the beats", "[simplify]")
{
    std::vector<Event> bar;
    for (std::uint16_t t = 0; t < 16; ++t) bar.push_back (hit (t, Piece::Maracas, 70));
    bar.push_back (hit (2, Piece::CongaHigh, 90));
    simplifyBar (bar, kPulses, 2, 1.0f, 7, true);
    REQUIRE (bar.size() == 4);
    for (const auto& e : bar) CHECK (e.tick % 4 == 0);
}

TEST_CASE ("Simplify in an odd meter keeps the groups' pulses, not every eighth", "[simplify]")
{
    // 7/8 as 2+2+3 on sixteenths: pulses on 0, 4 and 8; a percussion playing every eighth.
    std::vector<Event> bar;
    for (std::uint16_t t = 0; t < 14; t += 2) bar.push_back (hit (t, Piece::Maracas, 70));
    simplifyBar (bar, { 0, 4, 8 }, 2, 1.0f, 3, true);
    std::vector<std::uint16_t> ticks;
    for (const auto& e : bar) ticks.push_back (e.tick);
    CHECK (ticks == std::vector<std::uint16_t>{ 0, 4, 8 });
}
