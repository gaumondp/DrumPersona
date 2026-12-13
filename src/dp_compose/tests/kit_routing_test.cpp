// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A composed bar goes through the kit: pads that play stay, muted pieces go
// silent, redirected pieces move to their pad, and a piece the kit lacks gets
// the engine's stand-in. Then one stroke per limb per
// tick still holds.

#include "dp_compose/compose.hpp"
#include "dp_compose/playability.hpp"
#include "dp_model/kit_edit.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>

using namespace dp;

namespace
{
Event hit (std::uint16_t tick, Piece p, std::uint8_t vel = 100, std::uint8_t prio = 5)
{
    Event e;
    e.tick = tick;
    e.piece = p;
    e.limb = limbDefault (p);
    e.velocity = vel;
    e.priority = prio;
    return e;
}

KitDef kitOf (std::initializer_list<Piece> pieces)
{
    KitDef k;
    k.id = "t";
    for (auto p : pieces) k.pieces.push_back (KitPiece (p, gmNote (p)));
    return k;
}

int countOf (const std::vector<Event>& ev, Piece p)
{
    return (int) std::count_if (ev.begin(), ev.end(), [&] (const Event& e) { return e.piece == p; });
}
} // namespace

TEST_CASE ("no cymbals: the time on the cowbell and a tom, the crashes on the floor tom with the kick", "[nocymbals]")
{
    const std::vector<std::uint16_t> pulses{ 0, 4, 8, 12 };
    const std::set<Piece> kit{ Piece::Kick,     Piece::Snare,   Piece::SideStick, Piece::HighMidTom,
                               Piece::FloorTom, Piece::Cowbell, Piece::ClosedHat, Piece::Crash1 };
    std::vector<Event> bar{ hit (0, Piece::Crash1), hit (0, Piece::Kick),      hit (2, Piece::ClosedHat, 70),
                            hit (4, Piece::Snare),  hit (4, Piece::OpenHat),   hit (6, Piece::Ride, 60),
                            hit (8, Piece::China),  hit (10, Piece::PedalHat), hit (12, Piece::RideBell) };
    applyNoCymbals (bar, pulses, kit);
    for (const auto& e : bar)
    {
        INFO ("tick " << e.tick << " " << toString (e.piece));
        for (const Piece c :
             { Piece::ClosedHat, Piece::HalfOpenHat, Piece::OpenHat, Piece::PedalHat, Piece::Ride, Piece::Ride2,
               Piece::RideBell, Piece::Crash1, Piece::Crash2, Piece::China, Piece::Splash })
            CHECK (e.piece != c);
    }
    const auto at = [&] (std::uint16_t t, Piece p) {
        return std::any_of (bar.begin(), bar.end(), [&] (const Event& e) { return e.tick == t && e.piece == p; });
    };
    CHECK (at (0, Piece::FloorTom)); // the crash: floor tom...
    CHECK (at (0, Piece::Kick));     // ...and the kick, once
    CHECK (countOf (bar, Piece::Kick) == 2); // tick 0, and the China's at 8
    CHECK (at (8, Piece::FloorTom));
    CHECK (at (8, Piece::Kick));
    CHECK (at (2, Piece::HighMidTom)); // off the beat: the highest tom
    CHECK (at (4, Piece::Cowbell));    // on the beat: the cowbell
    CHECK (at (6, Piece::HighMidTom));
    CHECK (at (12, Piece::Cowbell));
    CHECK (at (4, Piece::Snare)); // the drums stay
    const auto stick = std::find_if (bar.begin(), bar.end(), [] (const Event& e) { return e.tick == 10; });
    REQUIRE (stick != bar.end());
    CHECK (stick->piece == Piece::SideStick); // the hi-hat foot, soft
    CHECK (stick->velocity <= 50);

    // No cowbell in the kit: every time stroke on the tom.
    std::vector<Event> plain{ hit (4, Piece::ClosedHat), hit (6, Piece::ClosedHat) };
    applyNoCymbals (plain, pulses, { Piece::Kick, Piece::Snare, Piece::LowTom });
    CHECK (countOf (plain, Piece::LowTom) == 2);
}

TEST_CASE ("a kit that plays every piece of the bar leaves it untouched", "[kit][routing]")
{
    std::vector<Event> ev{ hit (0, Piece::Kick), hit (4, Piece::Snare), hit (2, Piece::ClosedHat) };
    const auto before = ev;
    applyKitRouting (ev, kitOf ({ Piece::Kick, Piece::Snare, Piece::ClosedHat }));
    REQUIRE (ev.size() == before.size());
    for (std::size_t i = 0; i < ev.size(); ++i)
    {
        CHECK (ev[i].tick == before[i].tick);
        CHECK (ev[i].piece == before[i].piece);
    }
}

TEST_CASE ("a muted piece goes silent", "[kit][routing]")
{
    auto k = kitOf ({ Piece::Kick, Piece::Snare });
    mutePad (k, Piece::Kick2);
    std::vector<Event> ev{ hit (0, Piece::Kick), hit (2, Piece::Kick2), hit (4, Piece::Snare) };
    applyKitRouting (ev, k);
    CHECK (countOf (ev, Piece::Kick2) == 0);
    CHECK (ev.size() == 2);
}

TEST_CASE ("a redirected piece plays on its pad, with that pad's limb", "[kit][routing]")
{
    auto k = kitOf ({ Piece::Kick, Piece::Snare });
    std::vector<Piece> reset;
    REQUIRE (redirectPad (k, Piece::HighTom, Piece::Snare, reset));
    std::vector<Event> ev{ hit (6, Piece::HighTom) };
    applyKitRouting (ev, k);
    REQUIRE (ev.size() == 1);
    CHECK (ev[0].piece == Piece::Snare);
    CHECK (ev[0].limb == limbDefault (Piece::Snare));
}

TEST_CASE ("a redirect never stacks two strokes on one limb at one tick", "[kit][routing]")
{
    // The 2nd kick and the kick land on the same tick, the same foot.
    auto k = kitOf ({ Piece::Kick, Piece::Snare });
    std::vector<Piece> reset;
    REQUIRE (redirectPad (k, Piece::Kick2, Piece::Kick, reset));
    std::vector<Event> ev{ hit (0, Piece::Kick, 100, 8), hit (0, Piece::Kick2, 90, 5), hit (8, Piece::Kick2, 90, 5) };
    applyKitRouting (ev, k);
    CHECK (countOf (ev, Piece::Kick2) == 0);
    int atZero = 0;
    for (const auto& e : ev)
        if (e.tick == 0 && e.limb == Limb::RightFoot) ++atZero;
    CHECK (atZero == 1);
    CHECK (ev.size() == 2); // tick 0 once, tick 8
}

TEST_CASE ("an absent piece gets its stand-in", "[kit][routing]")
{
    SECTION ("a tom the kit lacks moves to the nearest tom it has")
    {
        std::vector<Event> ev{ hit (0, Piece::HighTom) };
        applyKitRouting (ev, kitOf ({ Piece::Kick, Piece::FloorTom }));
        REQUIRE (ev.size() == 1);
        CHECK (ev[0].piece == Piece::FloorTom);
    }
    SECTION ("no hi-hat: the ride; no ride either: the lowest tom")
    {
        std::vector<Event> a{ hit (0, Piece::ClosedHat) };
        applyKitRouting (a, kitOf ({ Piece::Kick, Piece::Ride, Piece::HighTom }));
        REQUIRE (a.size() == 1);
        CHECK (a[0].piece == Piece::Ride);

        std::vector<Event> b{ hit (0, Piece::ClosedHat) };
        applyKitRouting (b, kitOf ({ Piece::Kick, Piece::HighTom, Piece::FloorTom }));
        REQUIRE (b.size() == 1);
        CHECK (b[0].piece == Piece::FloorTom);
    }
    SECTION ("the 2nd kick without a route plays the kick")
    {
        std::vector<Event> ev{ hit (3, Piece::Kick2) };
        applyKitRouting (ev, kitOf ({ Piece::Kick, Piece::Snare }));
        REQUIRE (ev.size() == 1);
        CHECK (ev[0].piece == Piece::Kick);
    }
    SECTION ("a count-in on a kit with no sticks clicks on the rimshot, else the snare")
    {
        std::vector<Event> a{ hit (0, Piece::Sticks) };
        applyKitRouting (a, kitOf ({ Piece::Kick, Piece::Snare, Piece::SnareRimshot }));
        REQUIRE (a.size() == 1);
        CHECK (a[0].piece == Piece::SnareRimshot);

        std::vector<Event> b{ hit (0, Piece::Sticks) };
        applyKitRouting (b, kitOf ({ Piece::Kick, Piece::Snare }));
        REQUIRE (b.size() == 1);
        CHECK (b[0].piece == Piece::Snare);

        std::vector<Event> c{ hit (0, Piece::Sticks) };
        applyKitRouting (c, kitOf ({ Piece::Kick, Piece::SnareRimshot, Piece::Sticks }));
        REQUIRE (c.size() == 1);
        CHECK (c[0].piece == Piece::Sticks); // the kit's own sticks first
    }
    SECTION ("percussion with no relative in the kit is dropped")
    {
        std::vector<Event> ev{ hit (0, Piece::Cowbell), hit (4, Piece::Snare) };
        applyKitRouting (ev, kitOf ({ Piece::Kick, Piece::Snare }));
        REQUIRE (ev.size() == 1);
        CHECK (ev[0].piece == Piece::Snare);
    }
}

TEST_CASE ("an empty kit plays nothing", "[kit][routing]")
{
    std::vector<Event> ev{ hit (0, Piece::Kick), hit (4, Piece::Snare) };
    applyKitRouting (ev, KitDef{});
    CHECK (ev.empty());
}

TEST_CASE ("instrument families group what a drummer treats as one instrument", "[kit][routing]")
{
    CHECK (familyOf (Piece::Kick2) == std::vector<Piece>{ Piece::Kick, Piece::Kick2 });
    const auto toms = familyOf (Piece::LowTom);
    CHECK (toms.size() == 10); // the four rototoms above the six toms, high to low
    CHECK (toms.front() == Piece::Rototom1);
    CHECK (toms[4] == Piece::HighTom);
    CHECK (toms.back() == Piece::LowFloorTom);
    CHECK (familyOf (Piece::SideStick).size() == 4); // 2nd snare, snare, rimshot, side stick
    CHECK (familyOf (Piece::OpenHat).size() == 4);   // closed, half open, open, foot
    CHECK (familyOf (Piece::Ride) == std::vector<Piece>{ Piece::Ride2, Piece::Ride, Piece::RideBell });
    CHECK (familyOf (Piece::BrushSweep).empty()); // no stick stroke stands in for a sweep
    CHECK (familyOf (Piece::Cowbell).empty()); // percussion has none
}

TEST_CASE ("the 2nd kick and snare take every kick and snare stroke, only when the kit has them", "[kit][second]")
{
    const auto bar = [] {
        std::vector<Event> b{ hit (0, Piece::Kick),         hit (1, Piece::Kick2),     hit (4, Piece::Snare),
                              hit (6, Piece::SnareRimshot), hit (8, Piece::SideStick), hit (0, Piece::ClosedHat) };
        b[1].limb = Limb::LeftFoot; // a double-kick stroke
        b[3].limb = Limb::LeftHand;
        return b;
    };
    const auto pieces = [] (const std::vector<Event>& ev) {
        std::vector<Piece> out;
        for (const auto& e : ev) out.push_back (e.piece);
        return out;
    };

    auto both = bar();
    applySecondKickSnare (both, nullptr); // no kit: every piece plays
    CHECK (pieces (both)
           == std::vector<Piece>{ Piece::Kick2, Piece::Kick2, Piece::Snare2, Piece::Snare2, Piece::Snare2,
                                  Piece::ClosedHat });
    CHECK (both[0].limb == Limb::RightFoot); // each stroke keeps its limb
    CHECK (both[1].limb == Limb::LeftFoot);
    CHECK (both[2].limb == Limb::LeftHand);

    // A kit with a 2nd kick but no 2nd snare: the snare strokes stay as they were.
    const auto k =
        kitOf ({ Piece::Kick, Piece::Kick2, Piece::Snare, Piece::SnareRimshot, Piece::SideStick, Piece::ClosedHat });
    auto kickOnly = bar();
    applySecondKickSnare (kickOnly, &k);
    CHECK (pieces (kickOnly)
           == std::vector<Piece>{ Piece::Kick2, Piece::Kick2, Piece::Snare, Piece::SnareRimshot, Piece::SideStick,
                                  Piece::ClosedHat });

    // A kit without either: nothing changes.
    const auto plain = kitOf ({ Piece::Kick, Piece::Snare, Piece::SnareRimshot, Piece::SideStick, Piece::ClosedHat });
    auto none = bar();
    applySecondKickSnare (none, &plain);
    CHECK (pieces (none) == pieces (bar()));
}

TEST_CASE ("a kit without the 2nd snare plays it on the snare; a tom stand-in stays on the snare", "[kit][second]")
{
    CHECK (substitutePiece (Piece::Snare2, { Piece::Snare, Piece::SnareRimshot, Piece::SideStick }) == Piece::Snare);
    CHECK (substitutePiece (Piece::HighTom, { Piece::Snare2, Piece::Snare }) == Piece::Snare);
}

TEST_CASE ("a kit without the half-open hat, the 2nd ride, the rototoms or the brushes plays their nearest piece",
           "[kit][routing][pieces]")
{
    const std::set<Piece> drums{ Piece::Kick,      Piece::Snare,    Piece::SnareRimshot, Piece::SideStick,
                                 Piece::ClosedHat, Piece::OpenHat,  Piece::PedalHat,     Piece::HighTom,
                                 Piece::LowTom,    Piece::FloorTom, Piece::Ride,         Piece::RideBell,
                                 Piece::Snare2 };
    CHECK (substitutePiece (Piece::HalfOpenHat, drums) == Piece::OpenHat); // open, not shut
    CHECK (substitutePiece (Piece::Ride2, drums) == Piece::Ride);          // the ride, not its bell
    for (const auto roto : { Piece::Rototom1, Piece::Rototom2, Piece::Rototom3, Piece::Rototom4 })
        CHECK (substitutePiece (roto, drums) == Piece::HighTom); // the highest tom
    CHECK_FALSE (substitutePiece (Piece::BrushSweep, drums).has_value()); // a sweep is no stick stroke: dropped
    // A kit that has them plays them, the rototoms in order.
    CHECK (substitutePiece (Piece::Rototom3, { Piece::Rototom1, Piece::Rototom4 }) == Piece::Rototom4);
    // A tom of a rototom-only kit falls to the lowest rototom, a tom's nearest.
    CHECK (substitutePiece (Piece::HighTom, { Piece::Rototom1, Piece::Rototom2 }) == Piece::Rototom2);
}

TEST_CASE ("a style that plays the hi-hat can half-open it; the brush sweep is a snare's", "[kit][pieces]")
{
    StyleDef style;
    Lane hat;
    hat.piece = Piece::ClosedHat;
    style.lanes = { hat };
    CHECK (styleCapacity (style).count (Piece::HalfOpenHat) == 1);
    CHECK (limbDefault (Piece::BrushSweep) == Limb::LeftHand);
    CHECK (limbDefault (Piece::HalfOpenHat) == Limb::RightHand);
}

TEST_CASE ("a hand-drum sound the kit lacks plays the nearest sound of the same drum", "[kit][routing][slots]")
{
    const auto routed = [] (Piece from, std::initializer_list<Piece> kit) -> std::optional<Piece> {
        std::vector<Event> ev{ hit (0, from) };
        applyKitRouting (ev, kitOf (kit));
        if (ev.empty()) return std::nullopt;
        return ev[0].piece;
    };
    // Slap -> Open -> Bass
    CHECK (routed (Piece::HandDrum1Slap, { Piece::HandDrum1Open, Piece::HandDrum1Bass }) == Piece::HandDrum1Open);
    CHECK (routed (Piece::HandDrum1Slap, { Piece::HandDrum1Bass, Piece::HandDrum1Mute }) == Piece::HandDrum1Bass);
    // Mute -> Slap -> Open -> Bass
    CHECK (routed (Piece::HandDrum1Mute, { Piece::HandDrum1Slap, Piece::HandDrum1Open }) == Piece::HandDrum1Slap);
    CHECK (routed (Piece::HandDrum1Mute, { Piece::HandDrum1Open, Piece::HandDrum1Bass }) == Piece::HandDrum1Open);
    CHECK (routed (Piece::HandDrum1Mute, { Piece::HandDrum1Bass }) == Piece::HandDrum1Bass);
    // Open -> Bass, Bass -> Open
    CHECK (routed (Piece::HandDrum1Open, { Piece::HandDrum1Bass, Piece::HandDrum1Slap }) == Piece::HandDrum1Bass);
    CHECK (routed (Piece::HandDrum1Bass, { Piece::HandDrum1Open, Piece::HandDrum1Slap }) == Piece::HandDrum1Open);
}

TEST_CASE ("a hand drum the kit lacks plays on the drum numbered below it", "[kit][routing][slots]")
{
    std::vector<Event> a{ hit (0, Piece::HandDrum3Open) };
    applyKitRouting (a, kitOf ({ Piece::HandDrum1Open, Piece::HandDrum2Open }));
    REQUIRE (a.size() == 1);
    CHECK (a[0].piece == Piece::HandDrum2Open);

    std::vector<Event> b{ hit (0, Piece::HandDrum4Slap) };
    applyKitRouting (b, kitOf ({ Piece::HandDrum1Bass, Piece::HandDrum1Open }));
    REQUIRE (b.size() == 1);
    CHECK (b[0].piece == Piece::HandDrum1Open); // drum 1, nearest sound to a slap

    std::vector<Event> c{ hit (0, Piece::HandDrum1Open) };
    applyKitRouting (c, kitOf ({ Piece::HandDrum2Open, Piece::Kick })); // a higher drum is not a stand-in
    CHECK (c.empty());
}

TEST_CASE ("on a General MIDI kit with no slot, the hand drums play congas, bongo and timbale", "[kit][routing][slots]")
{
    const auto gm =
        kitOf ({ Piece::Kick, Piece::Snare, Piece::CongaHigh, Piece::CongaLow, Piece::Bongo, Piece::Timbale });
    const auto routed = [&] (Piece from) -> std::optional<Piece> {
        std::vector<Event> ev{ hit (0, from) };
        applyKitRouting (ev, gm);
        if (ev.empty()) return std::nullopt;
        return ev[0].piece;
    };
    CHECK (routed (Piece::HandDrum1Bass) == Piece::CongaLow);
    CHECK (routed (Piece::HandDrum1Open) == Piece::CongaHigh);
    CHECK (routed (Piece::HandDrum1Slap) == Piece::CongaHigh);
    CHECK (routed (Piece::HandDrum1Mute) == Piece::CongaHigh);
    CHECK (routed (Piece::HandDrum2Slap) == Piece::Bongo);
    CHECK (routed (Piece::HandDrum3Bass) == Piece::Timbale);
    CHECK (routed (Piece::HandDrum4Open) == Piece::CongaLow);
    CHECK_FALSE (routed (Piece::Perc1Main).has_value()); // the percussion slots have no GM stand-in

    // A kit with only some of them: the hand drums take the ones it has.
    std::vector<Event> ev{ hit (0, Piece::HandDrum1Open), hit (4, Piece::HandDrum3Bass) };
    applyKitRouting (ev, kitOf ({ Piece::Kick, Piece::Bongo }));
    REQUIRE (ev.size() == 2);
    CHECK (ev[0].piece == Piece::Bongo);
    CHECK (ev[1].piece == Piece::Bongo);
    std::vector<Event> none{ hit (0, Piece::HandDrum1Open) };
    applyKitRouting (none, kitOf ({ Piece::Kick, Piece::Snare })); // a drum kit: nothing to play it on
    CHECK (none.empty());
}

TEST_CASE ("a percussion slot's alternate sound falls to its main one, a missing slot to the one below",
           "[kit][routing][slots]")
{
    std::vector<Event> a{ hit (0, Piece::Perc2Alt) };
    applyKitRouting (a, kitOf ({ Piece::Perc2Main }));
    REQUIRE (a.size() == 1);
    CHECK (a[0].piece == Piece::Perc2Main);

    std::vector<Event> b{ hit (0, Piece::Perc3Main) };
    applyKitRouting (b, kitOf ({ Piece::Perc1Main, Piece::Perc1Alt }));
    REQUIRE (b.size() == 1);
    CHECK (b[0].piece == Piece::Perc1Main);

    std::vector<Event> c{ hit (0, Piece::Perc3Alt) };
    applyKitRouting (c, kitOf ({ Piece::Perc1Main, Piece::Perc1Alt }));
    REQUIRE (c.size() == 1);
    CHECK (c[0].piece == Piece::Perc1Alt); // the same sound on the slot below
}

TEST_CASE ("a brush or mallet stroke the kit cannot sound apart plays as the plain stroke, at its own velocity",
           "[kit][articulation]")
{
    auto withBrush = kitOf ({ Piece::Snare, Piece::HighTom });
    withBrush.pieces[0].articulations = { { Articulation::Brush, 70, {} } };
    auto brushed = hit (0, Piece::Snare, 80);
    brushed.articulation = Articulation::Brush;
    auto mallet = hit (4, Piece::HighTom, 80);
    mallet.articulation = Articulation::Mallet;
    std::vector<Event> ev{ brushed, mallet };
    applyKitRouting (ev, withBrush);
    REQUIRE (ev.size() == 2);
    // The snare sounds its brush: kept as it is.
    CHECK (ev[0].articulation == Articulation::Brush);
    CHECK (ev[0].velocity == 80);
    // The tom has no mallet sound: a plain stroke. Its velocity is the style's (a brush or a
    // mallet style writes its own soft levels): never lowered a second time.
    CHECK (ev[1].articulation == Articulation::Single);
    CHECK (ev[1].velocity == 80);

    // A stroke moved to a stand-in pad is weighed on that pad: no brush there either.
    std::vector<Event> moved{ brushed };
    applyKitRouting (moved, kitOf ({ Piece::Snare2 }));
    REQUIRE (moved.size() == 1);
    CHECK (moved[0].piece == Piece::Snare2);
    CHECK (moved[0].articulation == Articulation::Single);
    CHECK (moved[0].velocity == 80);
}

TEST_CASE ("with brushes or mallets, the hands strike the drums and cymbals with them", "[sticks][articulation]")
{
    auto flam = hit (8, Piece::Snare, 90);
    flam.articulation = Articulation::Flam;
    auto grace = hit (8, Piece::Snare, 40);
    grace.articulation = Articulation::Grace;
    const std::vector<Event> bar{ hit (0, Piece::Kick),
                                  hit (0, Piece::Ride),
                                  flam,
                                  grace,
                                  hit (4, Piece::HighTom),
                                  hit (4, Piece::PedalHat),
                                  hit (12, Piece::Cowbell),
                                  hit (12, Piece::Crash1),
                                  hit (2, Piece::ClosedHat) };
    auto brushed = bar;
    applySticks (brushed, Articulation::Brush);
    const auto artOf = [&] (std::size_t i) {
        return brushed[i].articulation;
    };
    CHECK (artOf (0) == Articulation::Single); // the kick: a foot
    CHECK (artOf (1) == Articulation::Brush);  // the ride
    CHECK (artOf (2) == Articulation::Brush);  // the flam's stroke
    CHECK (artOf (3) == Articulation::Grace);  // its grace note stays one
    CHECK (artOf (4) == Articulation::Brush);  // a tom
    CHECK (artOf (5) == Articulation::Single); // the hat foot
    CHECK (artOf (6) == Articulation::Single); // a percussion is no drum
    CHECK (artOf (7) == Articulation::Brush);  // a crash
    CHECK (artOf (8) == Articulation::Brush);  // the hat, by hand
    for (std::size_t i = 0; i < bar.size(); ++i)
    {
        CHECK (brushed[i].tick == bar[i].tick);
        CHECK (brushed[i].velocity == bar[i].velocity);
    }
    auto sticks = bar;
    applySticks (sticks, Articulation::Single); // with sticks: nothing changes
    for (std::size_t i = 0; i < bar.size(); ++i) CHECK (sticks[i].articulation == bar[i].articulation);
}
