// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_compose/playability.hpp"

#include <catch2/catch_approx.hpp>

#include <algorithm>

using namespace dp;

namespace
{
Event ev (std::uint16_t tick, Limb limb, Piece piece, std::uint8_t prio)
{
    Event e;
    e.tick = tick;
    e.limb = limb;
    e.piece = piece;
    e.velocity = 100;
    e.priority = prio;
    return e;
}
} // namespace

TEST_CASE ("hand percussion on the Percussion limb is one player per piece", "[playability][limbs]")
{
    std::vector<Event> events{
        ev (0, Limb::Percussion, Piece::Claves, 2),
        ev (0, Limb::Percussion, Piece::CongaHigh, 2),
        ev (0, Limb::Percussion, Piece::Maracas, 1),
        ev (0, Limb::Percussion, Piece::Maracas, 3), // the same shaker twice: one note
        ev (0, Limb::RightHand, Piece::Cowbell, 5),
        ev (0, Limb::RightHand, Piece::ClosedHat, 1), // the drummer's hand still plays one stroke
    };
    resolvePlayability (events);
    auto count = [&] (Piece p) {
        return std::count_if (events.begin(), events.end(), [p] (const Event& e) { return e.piece == p; });
    };
    CHECK (count (Piece::Claves) == 1);
    CHECK (count (Piece::CongaHigh) == 1);
    CHECK (count (Piece::Maracas) == 1);
    CHECK (count (Piece::Cowbell) == 1);
    CHECK (count (Piece::ClosedHat) == 0);
    CHECK (std::string (toString (Limb::Percussion)) == "Percussion");
    CHECK (limbFromString ("Percussion") == Limb::Percussion);
}

TEST_CASE ("playability invariants", "[playability]")
{
    std::vector<Event> events{
        // Two strikes on the SAME limb at the same tick -> one must go.
        ev (0, Limb::RightHand, Piece::ClosedHat, 1),
        ev (0, Limb::RightHand, Piece::Ride, 5),
        // Four different limbs at the same tick -> all kept, spread apart.
        ev (4, Limb::LeftHand, Piece::Snare, 3),
        ev (4, Limb::RightHand, Piece::ClosedHat, 2),
        ev (4, Limb::LeftFoot, Piece::PedalHat, 1),
        ev (4, Limb::RightFoot, Piece::Kick, 4),
    };
    resolvePlayability (events);

    REQUIRE (maxSimultaneous (events) <= 4);

    // RightHand conflict at tick 0 kept only the higher priority (Ride).
    int at0 = 0;
    Piece kept0{};
    for (auto& e : events)
        if (e.tick == 0)
        {
            ++at0;
            kept0 = e.piece;
        }
    REQUIRE (at0 == 1);
    REQUIRE (kept0 == Piece::Ride);

    // Co-tick events at tick 4 have distinct micro-timing (>= 1ms apart).
    std::vector<float> at4;
    for (auto& e : events)
        if (e.tick == 4) at4.push_back (e.microTimingMs);
    std::sort (at4.begin(), at4.end());
    for (std::size_t i = 1; i < at4.size(); ++i) REQUIRE (at4[i] - at4[i - 1] >= kMinSeparationMs - 1e-4f);
}

TEST_CASE ("One drum is struck once per tick, whichever hand", "[playability]")
{
    // Two hands on the floor tom at the same tick are one MIDI note: keep the
    // higher priority stroke.
    std::vector<Event> events{ ev (14, Limb::LeftHand, Piece::FloorTom, 3),
                               ev (14, Limb::RightHand, Piece::FloorTom, 6), ev (14, Limb::RightFoot, Piece::Kick, 4) };
    resolvePlayability (events);
    REQUIRE (events.size() == 2);
    const auto tom =
        std::find_if (events.begin(), events.end(), [] (const Event& e) { return e.piece == Piece::FloorTom; });
    REQUIRE (tom != events.end());
    REQUIRE (tom->limb == Limb::RightHand);
}

TEST_CASE ("A flam grace survives playability and stays pinned ahead of its stroke", "[playability][flam]")
{
    Event main = ev (4, Limb::LeftHand, Piece::Snare, 3);
    main.microTimingMs = 7.0f;                       // some feel already applied
    Event grace = main;
    grace.articulation = Articulation::Grace;
    grace.velocity = 60;
    grace.microTimingMs = -40.0f;                     // jitter pulled it off its lead
    Event orphan = ev (8, Limb::LeftHand, Piece::Snare, 3);
    orphan.articulation = Articulation::Grace;        // its main stroke is gone
    std::vector<Event> events{ main, grace, orphan, ev (4, Limb::RightHand, Piece::ClosedHat, 2) };
    resolvePlayability (events);

    const auto findMain = std::find_if (events.begin(), events.end(), [] (const Event& e) {
        return e.piece == Piece::Snare && e.articulation != Articulation::Grace;
    });
    const auto findGrace = std::find_if (events.begin(), events.end(),
                                         [] (const Event& e) { return e.articulation == Articulation::Grace; });
    REQUIRE (findMain != events.end());
    REQUIRE (findGrace != events.end());              // same limb + tick, still kept
    REQUIRE (findGrace->tick == 4);                   // the orphan at tick 8 is gone
    REQUIRE (std::count_if (events.begin(), events.end(),
                            [] (const Event& e) { return e.articulation == Articulation::Grace; })
             == 1);
    REQUIRE (findMain->microTimingMs - findGrace->microTimingMs == Catch::Approx (kFlamLeadMs));
    // A grace is part of its stroke: it does not count as a 5th limb.
    REQUIRE (maxSimultaneous (events) == 2);
}

TEST_CASE ("timing jitter never squeezes one limb's strokes together", "[playability][limb]")
{
    // Heard as a lurching double kick: two 16th kicks, the first pulled late
    // (+14 ms), the second pushed early (-13 ms), 55 ms apart at 180 BPM.
    Event a = ev (0, Limb::RightFoot, Piece::Kick, 9);
    a.microTimingMs = 14.0f;
    Event b = ev (1, Limb::RightFoot, Piece::Kick, 9);
    b.microTimingMs = -13.0f;
    Event c = ev (3, Limb::RightFoot, Piece::Kick, 9);
    c.microTimingMs = -40.0f; // two ticks after b: up to 2 x the limit
    Event hat = ev (1, Limb::RightHand, Piece::ClosedHat, 4);
    hat.microTimingMs = -13.0f; // another limb: untouched
    Event grace = ev (1, Limb::RightFoot, Piece::Kick, 9);
    grace.articulation = Articulation::Grace;
    grace.microTimingMs = -13.0f - kFlamLeadMs;
    std::vector<Event> bar{ c, hat, b, a, grace };

    limitLimbJitter (bar);

    const auto at = [&] (std::uint16_t t, Limb l, bool g = false) {
        return std::find_if (bar.begin(), bar.end(),
                             [&] (const Event& e) {
                                 return e.tick == t && e.limb == l && (e.articulation == Articulation::Grace) == g;
                             })
            ->microTimingMs;
    };
    CHECK (at (0, Limb::RightFoot) == 14.0f);                            // the first keeps its feel
    CHECK (at (1, Limb::RightFoot) == 14.0f - kMaxLimbSqueezeMsPerTick);  // pulled back to the limit
    CHECK (at (3, Limb::RightFoot) == at (1, Limb::RightFoot) - 2 * kMaxLimbSqueezeMsPerTick);
    CHECK (at (1, Limb::RightHand) == -13.0f);
    CHECK (at (1, Limb::RightFoot, true) == at (1, Limb::RightFoot) - kFlamLeadMs); // the grace follows

    // Across the bar line: maracas on the last 16th (+17 ms), side stick on
    // the next downbeat (-16 ms), same hand. The previous bar is a reference.
    Event last = ev (15, Limb::LeftHand, Piece::Maracas, 4);
    last.microTimingMs = 17.0f;
    Event down = ev (0, Limb::LeftHand, Piece::SideStick, 4);
    down.microTimingMs = -16.0f;
    const std::vector<Event> previous{ last };
    std::vector<Event> next{ down };
    limitLimbJitter (next, &previous, 16);
    CHECK (next[0].microTimingMs == 17.0f - kMaxLimbSqueezeMsPerTick);
    CHECK (previous[0].microTimingMs == 17.0f);
}

TEST_CASE ("at a fast tempo a limb drops to what it can sustain: the off-beats go, the beats stay",
           "[playability][tempo]")
{
    const auto hats = [] {
        std::vector<Event> bar;
        for (std::uint16_t t = 0; t < 16; ++t) bar.push_back (ev (t, Limb::RightHand, Piece::ClosedHat, 4));
        return bar;
    };
    const auto ticks = [] (const std::vector<Event>& bar, Piece p) {
        std::vector<std::uint16_t> out;
        for (const auto& e : bar)
            if (e.piece == p) out.push_back (e.tick);
        std::sort (out.begin(), out.end());
        return out;
    };

    // 120 BPM (16ths 125 ms apart), or no tempo known: nothing changes.
    for (const float ms : { 125.0f, 0.0f })
    {
        auto bar = hats();
        limitToTempo (bar, ms, 4);
        CHECK (bar.size() == 16);
    }
    // 250 BPM (60 ms): 16th hats become 8ths, on the beat and the "and".
    auto fast = hats();
    limitToTempo (fast, 60.0f, 4);
    CHECK (ticks (fast, Piece::ClosedHat) == std::vector<std::uint16_t>{ 0, 2, 4, 6, 8, 10, 12, 14 });

    // A foot needs more room than a hand; doubles and grace notes rebound and stay.
    std::vector<Event> bar{ ev (0, Limb::RightFoot, Piece::Kick, 9), ev (1, Limb::RightFoot, Piece::Kick, 9),
                            ev (4, Limb::LeftHand, Piece::Snare, 6), ev (5, Limb::LeftHand, Piece::Snare, 5) };
    bar[3].articulation = Articulation::Double;
    Event grace = ev (4, Limb::LeftHand, Piece::Snare, 6);
    grace.articulation = Articulation::Grace;
    bar.push_back (grace);
    limitToTempo (bar, 72.0f, 4); // 208 BPM: a hand keeps 72 ms, a foot does not
    CHECK (ticks (bar, Piece::Kick) == std::vector<std::uint16_t>{ 0 });
    CHECK (std::count_if (bar.begin(), bar.end(), [] (const Event& e) { return e.piece == Piece::Snare; }) == 3);

    // Across the bar line, the next downbeat wins over this bar's last stroke.
    std::vector<Event> end{ ev (8, Limb::RightFoot, Piece::Kick, 9), ev (15, Limb::RightFoot, Piece::Kick, 9) };
    const std::vector<Event> nextBar{ ev (0, Limb::RightFoot, Piece::Kick, 9) };
    limitToTempo (end, 50.0f, 4, &nextBar, 16); // 300 BPM
    CHECK (ticks (end, Piece::Kick) == std::vector<std::uint16_t>{ 8 });

    // Two percussionists are two players: their strokes never thin each other.
    std::vector<Event> perc{ ev (0, Limb::Percussion, Piece::Claves, 2), ev (1, Limb::Percussion, Piece::Maracas, 2) };
    limitToTempo (perc, 60.0f, 4);
    CHECK (perc.size() == 2);
}

TEST_CASE ("with the tempo known, feel never squeezes a limb under human speed", "[playability][tempo]")
{
    // 200 BPM, 16ths 75 ms apart: a kick late then a kick early would land 59 ms apart.
    Event a = ev (0, Limb::RightFoot, Piece::Kick, 9);
    a.microTimingMs = 2.0f;
    Event b = ev (1, Limb::RightFoot, Piece::Kick, 9);
    b.microTimingMs = -13.0f;
    std::vector<Event> bar{ a, b };
    limitLimbJitter (bar, nullptr, 0, 75.0f);
    const float gap = 75.0f + bar[1].microTimingMs - bar[0].microTimingMs;
    CHECK (gap >= kMinFootGapMs);
    CHECK (bar[0].microTimingMs == 2.0f); // only the stroke pulled too early moves
}

TEST_CASE ("a swung last stroke gives way to the next bar's downbeat on the same limb", "[playability][tempo]")
{
    // 200 bpm on a 16th grid: 75 ms a cell. The hand's last 16th swung 30 ms late lands 45 ms
    // before the next bar's downbeat on the same hand: under human speed.
    auto last = ev (15, Limb::RightHand, Piece::ClosedHat, 4);
    last.microTimingMs = 30.0f;
    std::vector<Event> bar{ ev (0, Limb::RightHand, Piece::ClosedHat, 4), last };
    const std::vector<Event> next{ ev (0, Limb::RightHand, Piece::Crash1, 7) };
    auto alone = bar;
    keepHumanGaps (alone, 75.0f, 4); // the bar by itself: nothing to drop
    CHECK (alone.size() == 2);
    keepHumanGaps (bar, 75.0f, 4, &next, 16);
    REQUIRE (bar.size() == 1);
    CHECK (bar[0].tick == 0); // the downbeat across the line wins
    // Another limb, or a gap a hand can play: kept.
    std::vector<Event> foot{ ev (0, Limb::RightHand, Piece::ClosedHat, 4), last };
    const std::vector<Event> kick{ ev (0, Limb::RightFoot, Piece::Kick, 9) };
    keepHumanGaps (foot, 75.0f, 4, &kick, 16);
    CHECK (foot.size() == 2);
}
