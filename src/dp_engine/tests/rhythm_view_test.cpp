// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_compose/compose.hpp"
#include "dp_compose/meter_fit.hpp"
#include "dp_engine/rhythm_view.hpp"

#include <algorithm>

using namespace dp;

namespace
{
Event hit (std::uint16_t tick, Piece piece)
{
    Event e;
    e.tick = tick;
    e.piece = piece;
    e.limb = limbDefault (piece);
    e.velocity = 90;
    return e;
}
StyleDef styleWith (std::initializer_list<Piece> pieces)
{
    StyleDef s;
    for (const auto p : pieces)
    {
        Lane l;
        l.piece = p;
        s.lanes.push_back (l);
    }
    return s;
}
KitDef kitOf (std::initializer_list<Piece> pieces)
{
    KitDef k;
    for (const auto p : pieces) k.pieces.push_back ({ p, 36 });
    return k;
}
} // namespace

// --- padResolution -----------------------------------------------------------

TEST_CASE ("padResolution: the smallest points-per-beat that holds every hit", "[rhythm_view]")
{
    CHECK (padResolution ({ 0, 4, 8, 12 }, 4) == 1);          // on the beats of a 16th grid
    CHECK (padResolution ({ 0, 2, 4, 6 }, 4) == 2);           // eighths
    CHECK (padResolution ({ 0, 1, 2, 3, 4 }, 4) == 4);        // sixteenths
    CHECK (padResolution ({ 0, 3, 6 }, 3) == 1);              // ternary beat, hits on the beats
    CHECK (padResolution ({ 0, 1, 2 }, 3) == 3);              // triplets
    CHECK (padResolution ({ 0, 2, 6 }, 6) == 3);              // 6 ticks per beat, thirds
}

TEST_CASE ("padResolution: no hit is the floor (1), an unknown beat size gives none", "[rhythm_view]")
{
    CHECK (padResolution ({}, 4) == 1);
    CHECK (padResolution ({ 0, 1 }, 0) == 0); // ticks do not divide into beats: no guide points
}

// --- buildBarView ------------------------------------------------------------

TEST_CASE ("buildBarView: hits land on their beat, per pad, in kit order", "[rhythm_view]")
{
    Bar bar;
    bar.groove = { hit (0, Piece::Kick), hit (8, Piece::Snare), hit (4, Piece::ClosedHat), hit (12, Piece::ClosedHat) };
    const auto v = buildBarView (bar, 4, 4, 16, nullptr, { Piece::ClosedHat, Piece::Kick, Piece::Snare });
    REQUIRE (v.beats == 4);
    REQUIRE (v.pads.size() == 3);
    CHECK (v.pads[0].piece == Piece::ClosedHat);
    CHECK (v.pads[0].beats == std::vector<float>{ 1.0f, 3.0f });
    CHECK (v.pads[0].resolution == 1);
    CHECK (v.pads[1].beats == std::vector<float>{ 0.0f });
    CHECK (v.pads[2].beats == std::vector<float>{ 2.0f });
}

TEST_CASE ("buildBarView: the locked hits count, a hit on no listed pad is ignored", "[rhythm_view]")
{
    Bar bar;
    bar.groove = { hit (0, Piece::Kick), hit (4, Piece::Crash1) };
    bar.locked = { hit (8, Piece::Kick) };
    const auto v = buildBarView (bar, 4, 4, 16, nullptr, { Piece::Kick });
    REQUIRE (v.pads.size() == 1);
    CHECK (v.pads[0].beats == std::vector<float>{ 0.0f, 2.0f });
}

TEST_CASE ("buildBarView: a pad with no hit stays, empty, at the floor resolution", "[rhythm_view]")
{
    const auto v = buildBarView (Bar{}, 4, 4, 16, nullptr, { Piece::Ride });
    REQUIRE (v.pads.size() == 1);
    CHECK (v.pads[0].beats.empty());
    CHECK (v.pads[0].resolution == 1);
}

TEST_CASE ("buildBarView: an odd meter uses the style grouping, else the default one", "[rhythm_view]")
{
    const std::vector<std::uint8_t> twoTwoThree{ 2, 2, 3 };
    const auto v = buildBarView (Bar{}, 7, 8, 14, &twoTwoThree, {});
    CHECK (v.beats == 7);
    CHECK (v.groupStart == std::vector<bool>{ true, false, true, false, true, false, false });
    // A 7/8 grouping cannot group a 5/4 bar: the default 2+3 applies.
    const auto five = buildBarView (Bar{}, 5, 4, 20, &twoTwoThree, {});
    CHECK (five.groupStart == std::vector<bool>{ true, false, true, false, false });
    // An even meter has no grouping: no corner is marked.
    const auto four = buildBarView (Bar{}, 4, 4, 16, nullptr, {});
    CHECK (four.groupStart == std::vector<bool>{ false, false, false, false });
}

TEST_CASE ("buildBarView: the groups shown are the ones playback lays the style on", "[rhythm_view]")
{
    // A compound x/8 is felt in threes, as meterGrouping plays it.
    CHECK (buildBarView (Bar{}, 9, 8, 18, nullptr, {}).groupStart
           == std::vector<bool>{ true, false, false, true, false, false, true, false, false });
    CHECK (buildBarView (Bar{}, 6, 8, 12, nullptr, {}).groupStart
           == std::vector<bool>{ true, false, false, true, false, false });
    for (const auto& [num, den] : std::vector<std::pair<int, int>>{ { 9, 8 }, { 11, 8 }, { 15, 16 }, { 7, 4 } })
    {
        INFO (num << "/" << den);
        std::vector<bool> expected ((std::size_t) num, false);
        std::size_t at = 0;
        for (const auto g : meterGrouping ((std::uint8_t) num, (std::uint8_t) den, nullptr))
        {
            expected[at] = true;
            at += g;
        }
        CHECK (buildBarView (Bar{}, (std::uint8_t) num, (std::uint8_t) den, (std::uint16_t) (num * 2), nullptr, {})
                   .groupStart
               == expected);
    }
}

TEST_CASE ("buildBarView: a ternary grid (3 ticks per beat) places and guides on thirds", "[rhythm_view]")
{
    Bar bar;
    bar.groove = { hit (0, Piece::ClosedHat), hit (1, Piece::ClosedHat), hit (2, Piece::ClosedHat) };
    const auto v = buildBarView (bar, 7, 4, 21, nullptr, { Piece::ClosedHat });
    REQUIRE (v.pads.size() == 1);
    CHECK (v.pads[0].resolution == 3);
    CHECK (v.pads[0].beats[1] == 1.0f / 3.0f);
}

TEST_CASE ("buildBarView: ticks that do not split into beats still place hits, without guides", "[rhythm_view]")
{
    Bar bar;
    bar.groove = { hit (5, Piece::Kick) };
    const auto v = buildBarView (bar, 3, 4, 10, nullptr, { Piece::Kick }); // 10 / 3 is not whole
    REQUIRE (v.pads.size() == 1);
    CHECK (v.pads[0].resolution == 0);
    CHECK (v.pads[0].beats[0] == 1.5f);
}

// --- showsPlayhead -----------------------------------------------------------

TEST_CASE ("showsPlayhead: only a pad with hits in a sounding bar, while the host plays", "[rhythm_view]")
{
    PadView withHits;
    withHits.beats = { 0.0f };
    const PadView silent;
    CHECK (showsPlayhead (withHits, true, true));
    CHECK_FALSE (showsPlayhead (silent, true, true));     // nothing planned on this pad: it must not seem to run
    CHECK_FALSE (showsPlayhead (withHits, false, true));  // stopped
    CHECK_FALSE (showsPlayhead (withHits, true, false));  // no bar has sounded yet
}

// --- fitCards ----------------------------------------------------------------

TEST_CASE ("fitCards: four to a row when everything fits, nothing to scroll", "[rhythm_view][layout]")
{
    const auto g = fitCards (8, 720, 520, 22, 8, 90, 4);
    CHECK (g.cols == 4);
    CHECK (g.cardW == (720 - 8 * 5) / 4);
    CHECK_FALSE (g.scrolls);
    CHECK (g.totalH <= 520);
}

TEST_CASE ("fitCards: more cards than four rows can hold shrink the cards into more columns", "[rhythm_view][layout]")
{
    const auto g = fitCards (12, 720, 520, 22, 8, 90, 4);
    CHECK (g.cols > 4);
    CHECK_FALSE (g.scrolls);
    CHECK (g.totalH <= 520);
    CHECK (g.cardW >= 90);
}

TEST_CASE ("fitCards: fewer cards than the default columns use only what they need", "[rhythm_view][layout]")
{
    CHECK (fitCards (2, 720, 520, 22, 8, 90, 4).cols == 2);
    CHECK (fitCards (0, 720, 520, 22, 8, 90, 4).cols == 1);
}

TEST_CASE ("fitCards: a window too small for the readable size scrolls, at that size", "[rhythm_view][layout]")
{
    const auto g = fitCards (36, 400, 200, 22, 8, 90, 4);
    CHECK (g.scrolls);
    CHECK (g.cardW >= 90);
    CHECK (g.totalH > 200);
    CHECK (g.cols * g.cardW + (g.cols + 1) * 8 <= 400); // still fits across
}

TEST_CASE ("fitCards: a wide, short window picks more columns rather than scroll", "[rhythm_view][layout]")
{
    const auto g = fitCards (16, 1400, 300, 22, 8, 90, 4);
    CHECK_FALSE (g.scrolls);
    CHECK (g.totalH <= 300);
}

// --- visiblePads -------------------------------------------------------------

TEST_CASE ("visiblePads: the union of the styles, in kit order, only what the kit plays", "[rhythm_view]")
{
    const auto kit = kitOf ({ Piece::Kick, Piece::Snare, Piece::ClosedHat, Piece::Ride });
    const auto rock = styleWith ({ Piece::Kick, Piece::Snare, Piece::ClosedHat });
    const auto jazz = styleWith ({ Piece::Ride });
    const auto pads = visiblePads ({ rock, jazz }, kit, false);
    CHECK (pads == std::vector<Piece>{ Piece::Kick, Piece::Snare, Piece::ClosedHat, Piece::Ride });
}

TEST_CASE ("visiblePads: a pad no style can voice is not shown", "[rhythm_view]")
{
    const auto kit = kitOf ({ Piece::Kick, Piece::Snare, Piece::Cowbell });
    const auto pads = visiblePads ({ styleWith ({ Piece::Kick, Piece::Snare }) }, kit, false);
    CHECK (pads == std::vector<Piece>{ Piece::Kick, Piece::Snare });
}

TEST_CASE ("visiblePads: a percussionist shows its percussion pads whatever the style", "[rhythm_view][percussion]")
{
    const auto kit = kitOf ({ Piece::Kick, Piece::Snare, Piece::Claves, Piece::Cowbell });
    const auto style = styleWith ({ Piece::Kick, Piece::Snare });
    const auto pads = visiblePads ({ style }, kit, false, true);
    CHECK (std::find (pads.begin(), pads.end(), Piece::Claves) != pads.end());
    CHECK (std::find (pads.begin(), pads.end(), Piece::Cowbell) != pads.end());
}

TEST_CASE ("visiblePads: the drummer's crash shows, on the kit's stand-in when it has none", "[rhythm_view]")
{
    // Every style lets the drummer crash (gestureCapacity); a kit with no
    // crash lands it on the ride, so that pad is listed.
    const auto style = styleWith ({ Piece::Kick, Piece::Snare });
    CHECK (visiblePads ({ style }, kitOf ({ Piece::Kick, Piece::Snare, Piece::Crash1 }), false)
           == std::vector<Piece>{ Piece::Kick, Piece::Snare, Piece::Crash1 });
    CHECK (visiblePads ({ style }, kitOf ({ Piece::Kick, Piece::Snare, Piece::Ride }), false)
           == std::vector<Piece>{ Piece::Kick, Piece::Snare, Piece::Ride });
}

TEST_CASE ("visiblePads: a piece the kit lacks shows up on its stand-in pad", "[rhythm_view]")
{
    // The style plays the ride; the kit has no ride, so the routing moves it
    // (to the hi-hat or a tom); the stand-in is what the visualizer must list. (No snare: the
    // count-in's sticks would show on it.)
    const auto kit = kitOf ({ Piece::Kick, Piece::ClosedHat });
    const auto pads = visiblePads ({ styleWith ({ Piece::Ride }) }, kit, false);
    CHECK (pads.size() == 1);
    CHECK (pads[0] != Piece::Ride);
}

TEST_CASE ("visiblePads: the second kick and snare appear when a part uses them", "[rhythm_view]")
{
    const auto kit = kitOf ({ Piece::Kick, Piece::Kick2, Piece::Snare, Piece::Snare2 });
    const auto style = styleWith ({ Piece::Kick, Piece::Snare });
    CHECK (visiblePads ({ style }, kit, false) == std::vector<Piece>{ Piece::Kick, Piece::Snare });
    CHECK (visiblePads ({ style }, kit, true)
           == std::vector<Piece>{
               Piece::Kick, Piece::Kick2, Piece::Snare,
               Piece::Snare2 }); // the part's drums are the second ones, the first stay for the other parts
}
