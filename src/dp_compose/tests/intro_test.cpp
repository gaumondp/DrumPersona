// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Intro builder: a count-in that follows the host meter, a
// crescendo snare roll into the song, a ride intro body.
#include "dp_compose/intro.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>

using namespace dp;

namespace
{
std::vector<std::uint16_t> ticksOf (const std::vector<Event>& ev)
{
    std::vector<std::uint16_t> t;
    for (const auto& e : ev) t.push_back (e.tick);
    return t;
}
} // namespace

TEST_CASE ("count-in pulses follow the meter", "[intro]")
{
    using V = std::vector<std::uint16_t>;
    // x/4: one click per quarter (16th grid).
    CHECK (countInPulses (4, 4, 16, nullptr)->ticks == V{ 0, 4, 8, 12 });
    CHECK (countInPulses (3, 4, 16, nullptr)->ticks == V{ 0, 4, 8 });
    CHECK (countInPulses (5, 4, 16, nullptr)->ticks == V{ 0, 4, 8, 12, 16 });
    // compound x/8: one click per dotted quarter.
    CHECK (countInPulses (6, 8, 16, nullptr)->ticks == V{ 0, 6 });
    CHECK (countInPulses (12, 8, 16, nullptr)->ticks == V{ 0, 6, 12, 18 });
    // asymmetric x/8: one click per group (default 2+2+3, or the given grouping).
    CHECK (countInPulses (7, 8, 16, nullptr)->ticks == V{ 0, 4, 8 });
    const std::vector<std::uint8_t> g322{ 3, 2, 2 };
    CHECK (countInPulses (7, 8, 16, &g322)->ticks == V{ 0, 6, 10 });
    CHECK (countInPulses (4, 4, 16, nullptr)->ticksPerBar == 16);
    // The groups the drummer plays (meterGrouping): a style's 2+2+2+3 in 9/8,
    // twos and a closing three in 17/8, threes in 15/16.
    const std::vector<std::uint8_t> g2223{ 2, 2, 2, 3 };
    CHECK (countInPulses (9, 8, 16, &g2223)->ticks == V{ 0, 4, 8, 12 });
    CHECK (countInPulses (17, 8, 16, nullptr)->ticks == V{ 0, 4, 8, 12, 16, 20, 24, 28 });
    CHECK (countInPulses (15, 16, 16, nullptr)->ticks == V{ 0, 3, 6, 9, 12 });
}

TEST_CASE ("a sticks count-in clicks every pulse and nothing else", "[intro]")
{
    const auto p = *countInPulses (5, 4, 16, nullptr);
    const auto ev = countInEvents (p, CountIn::Sticks, 0.7f);
    CHECK (ticksOf (ev) == p.ticks);
    for (const auto& e : ev) CHECK (e.piece == Piece::Sticks);
    CHECK (countInEvents (p, CountIn::Hihat, 0.7f).front().piece == Piece::ClosedHat);
    CHECK (countInEvents (p, CountIn::None, 0.7f).empty());
}

TEST_CASE ("the roll pickup is a crescendo on alternating hands over the last pulse", "[intro]")
{
    std::vector<Event> bar;
    for (std::uint16_t t = 0; t < 16; t += 2)
    {
        Event e;
        e.tick = t;
        e.piece = Piece::ClosedHat;
        e.limb = Limb::RightHand;
        e.velocity = 70;
        bar.push_back (e);
    }
    addRollPickup (bar, 12, 16, Piece::Snare, 0.7f);
    std::vector<const Event*> roll;
    for (const auto& e : bar)
        if (e.piece == Piece::Snare) roll.push_back (&e);
    REQUIRE (roll.size() == 4); // every 16th of the last beat
    for (std::size_t i = 1; i < roll.size(); ++i)
    {
        CHECK (roll[i]->velocity > roll[i - 1]->velocity); // crescendo
        CHECK (roll[i]->limb != roll[i - 1]->limb);         // hand to hand
    }
    for (const auto& e : bar) CHECK ((e.piece == Piece::Snare || e.tick < 12)); // the roll owns its beat
}

TEST_CASE ("a ride intro moves the hats to the ride and drops the backbeat", "[intro]")
{
    std::vector<Event> bar;
    auto add = [&] (std::uint16_t t, Piece p, Limb l) {
        Event e;
        e.tick = t;
        e.piece = p;
        e.limb = l;
        e.velocity = 80;
        bar.push_back (e);
    };
    add (0, Piece::Kick, Limb::RightFoot);
    add (0, Piece::ClosedHat, Limb::RightHand);
    add (4, Piece::Snare, Limb::LeftHand);
    add (4, Piece::ClosedHat, Limb::RightHand);
    add (6, Piece::HalfOpenHat, Limb::RightHand); // a chatty hat's half-open slip: on the ride too
    applyRideBody (bar, { Piece::Kick, Piece::ClosedHat, Piece::Snare, Piece::Ride });
    std::set<Piece> pieces;
    for (const auto& e : bar) pieces.insert (e.piece);
    CHECK (pieces == std::set<Piece>{ Piece::Kick, Piece::Ride });

    // No ride in the style: the hats stay (never a voice the style lacks).
    std::vector<Event> noRide{ bar.front() };
    noRide.front().piece = Piece::ClosedHat;
    applyRideBody (noRide, { Piece::ClosedHat });
    CHECK (noRide.front().piece == Piece::ClosedHat);
}

TEST_CASE ("a simpler song plays a simpler Intro pickup, a drummer of sparse fills too", "[intro]")
{
    // The drummer's own at 0, then down the ladder as Simplify rises.
    CHECK (introPickupFor (IntroPickup::Roll, 0.0f, 1.0f) == IntroPickup::Roll);
    CHECK (introPickupFor (IntroPickup::Roll, 0.3f, 1.0f) == IntroPickup::Flam);
    CHECK (introPickupFor (IntroPickup::Toms, 0.3f, 1.0f) == IntroPickup::OpenHat);
    CHECK (introPickupFor (IntroPickup::Roll, 0.6f, 1.0f) == IntroPickup::Hit);
    CHECK (introPickupFor (IntroPickup::Flam, 0.6f, 1.0f) == IntroPickup::Hit);
    CHECK (introPickupFor (IntroPickup::Roll, 1.0f, 1.0f) == IntroPickup::None);
    CHECK (introPickupFor (IntroPickup::Hit, 0.3f, 1.0f) == IntroPickup::Hit); // never up the ladder
    // Fill density: none, no gesture; sparse, a small one.
    CHECK (introPickupFor (IntroPickup::Roll, 0.0f, 0.0f) == IntroPickup::None);
    CHECK (introPickupFor (IntroPickup::Roll, 0.0f, 0.3f) == IntroPickup::Hit);
    CHECK (introPickupFor (IntroPickup::Roll, 0.0f, 0.6f) == IntroPickup::Roll);
}

TEST_CASE ("each Intro pickup plays its gesture over the last pulse, the feet left as they are", "[intro]")
{
    const std::set<Piece> kit = { Piece::Kick,    Piece::Snare,     Piece::ClosedHat, Piece::OpenHat,
                                  Piece::HighTom, Piece::LowMidTom, Piece::FloorTom };
    const auto groove = [] {
        std::vector<Event> bar;
        for (std::uint16_t t = 0; t < 16; t += 2)
        {
            Event h;
            h.tick = t;
            h.piece = Piece::ClosedHat;
            h.limb = Limb::RightHand;
            h.velocity = 70;
            bar.push_back (h);
        }
        Event k;
        k.tick = 14;
        k.piece = Piece::Kick;
        k.limb = Limb::RightFoot;
        k.velocity = 90;
        bar.push_back (k);
        return bar;
    };
    const auto handsFrom12 = [] (const std::vector<Event>& bar) {
        std::vector<Event> out;
        for (const auto& e : bar)
            if (e.tick >= 12 && e.limb != Limb::RightFoot && e.limb != Limb::LeftFoot) out.push_back (e);
        return out;
    };
    {
        auto bar = groove();
        addPickup (bar, IntroPickup::Hit, 12, 16, kit, 0.7f);
        const auto h = handsFrom12 (bar);
        REQUIRE (h.size() == 1);
        CHECK ((h[0].piece == Piece::Snare && h[0].tick == 12));
        CHECK (std::any_of (bar.begin(), bar.end(), [] (const Event& e) { return e.piece == Piece::Kick; }));
    }
    {
        auto bar = groove();
        addPickup (bar, IntroPickup::Flam, 12, 16, kit, 0.7f);
        const auto h = handsFrom12 (bar);
        REQUIRE (h.size() == 2);
        CHECK (std::count_if (h.begin(), h.end(), [] (const Event& e) { return e.articulation == Articulation::Grace; })
               == 1);
    }
    {
        auto bar = groove();
        addPickup (bar, IntroPickup::Toms, 12, 16, kit, 0.7f);
        const auto h = handsFrom12 (bar);
        REQUIRE (h.size() == 4);
        CHECK (h.front().piece == Piece::HighTom);
        CHECK (h.back().piece == Piece::FloorTom); // down the toms
    }
    {
        auto bar = groove();
        addPickup (bar, IntroPickup::OpenHat, 12, 16, kit, 0.7f);
        const auto h = handsFrom12 (bar);
        CHECK (std::any_of (h.begin(), h.end(),
                            [] (const Event& e) { return e.piece == Piece::OpenHat && e.tick == 14; }));
    }
    {
        auto bar = groove();
        addPickup (bar, IntroPickup::Toms, 12, 16, { Piece::Kick, Piece::Snare }, 0.7f); // no toms: the roll
        const auto h = handsFrom12 (bar);
        CHECK (h.size() == 4);
        CHECK (std::all_of (h.begin(), h.end(), [] (const Event& e) { return e.piece == Piece::Snare; }));
    }
    {
        auto bar = groove();
        const auto before = bar.size();
        addPickup (bar, IntroPickup::None, 12, 16, kit, 0.7f);
        CHECK (bar.size() == before);
    }
}

TEST_CASE ("a simpler song ends more simply; a fade stays a fade", "[intro]")
{
    CHECK (endingFor (Ending::Big, 0.0f, 1.0f) == Ending::Big);
    CHECK (endingFor (Ending::Big, 0.5f, 1.0f) == Ending::Crash);
    CHECK (endingFor (Ending::Big, 0.0f, 0.3f) == Ending::Crash); // sparse fills: no long ending
    CHECK (endingFor (Ending::Crash, 0.9f, 1.0f) == Ending::Hit);
    CHECK (endingFor (Ending::Stop, 0.95f, 1.0f) == Ending::Hit);
    CHECK (endingFor (Ending::Fade, 1.0f, 1.0f) == Ending::Fade);
}
