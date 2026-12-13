// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Any style in any meter: the grouping a host meter takes, and a style's lanes
// re-laid on it by the role of each tick (which group, where in the group).

#include <catch2/catch_test_macros.hpp>

#include "dp_compose/compose.hpp"
#include "dp_compose/fill.hpp"
#include "dp_compose/meter_fit.hpp"
#include "dp_model/io.hpp"

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <tuple>

using namespace dp;

namespace
{
using G = std::vector<std::uint8_t>;

/**
 * A 4/4 rock beat on a 16th grid: kick on 1 and 3, snare on 2 and 4, 8th hats.
 * @return the style.
 */
StyleDef rock()
{
    StyleDef s;
    s.id = "rk";
    s.timeSignature = { 4, 4 };
    s.subdivision = 16;
    const auto lane = [] (Piece p, const std::vector<int>& on) {
        Lane l;
        l.piece = p;
        l.limb = limbDefault (p);
        l.weights.assign (16, 0.0f);
        for (int t : on) l.weights[(std::size_t) t] = 1.0f;
        l.velocity = { 90, 100 };
        return l;
    };
    s.lanes = { lane (Piece::Kick, { 0, 8 }), lane (Piece::Snare, { 4, 12 }),
                lane (Piece::ClosedHat, { 0, 2, 4, 6, 8, 10, 12, 14 }) };
    return s;
}

/**
 * The ticks of a lane that always play.
 * @param s a style.
 * @param p the lane's piece.
 * @return its ticks with weight 1.
 */
std::vector<int> onTicks (const StyleDef& s, Piece p)
{
    std::vector<int> out;
    for (const auto& l : s.lanes)
        if (l.piece == p)
            for (std::size_t t = 0; t < l.weights.size(); ++t)
                if (l.weights[t] >= 0.99f) out.push_back ((int) t);
    return out;
}

StyleDef shipped (const std::string& stem)
{
    std::ifstream f (std::string (DP_ASSETS_XML_DIR) + "/styles/" + stem + ".xml");
    std::stringstream ss;
    ss << f.rdbuf();
    return std::get<StyleDef> (loadStyleXml (ss.str()));
}
} // namespace

TEST_CASE ("the grouping of a meter: compound in threes, odd in twos and a closing three, the style's when it fits",
           "[meterfit]")
{
    CHECK (meterGrouping (9, 8, nullptr) == G{ 3, 3, 3 });
    CHECK (meterGrouping (6, 8, nullptr) == G{ 3, 3 });
    CHECK (meterGrouping (12, 8, nullptr) == G{ 3, 3, 3, 3 });
    CHECK (meterGrouping (15, 16, nullptr) == G{ 3, 3, 3, 3, 3 });
    CHECK (meterGrouping (7, 8, nullptr) == G{ 2, 2, 3 });
    CHECK (meterGrouping (11, 8, nullptr) == G{ 2, 2, 2, 2, 3 });
    CHECK (meterGrouping (8, 8, nullptr) == G{ 2, 2, 2, 2 });
    CHECK (meterGrouping (3, 8, nullptr) == G{ 3 });
    CHECK (meterGrouping (1, 8, nullptr) == G{ 1 });
    CHECK (meterGrouping (5, 4, nullptr) == G{ 2, 3 }); // an odd x/4 groups its beats
    CHECK (meterGrouping (4, 4, nullptr).empty());      // a plain x/4: every beat its own
    const G prog{ 2, 2, 2, 3 };
    CHECK (meterGrouping (9, 8, &prog) == prog);        // the style's own grouping wins when it fits
    CHECK (meterGrouping (7, 8, &prog) == G{ 2, 2, 3 }); // ...and is ignored when it does not
}

TEST_CASE ("a 4/4 rock beat in 9/8: kick on the first group, snare on the second, the hats every eighth", "[meterfit]")
{
    const auto fit = fitStyleToMeter (rock(), 9, 8);
    REQUIRE (fit.has_value());
    CHECK (fit->timeSignature == std::make_pair<std::uint8_t, std::uint8_t> (9, 8));
    CHECK (barTicks (*fit) == 18); // 9 eighths of 2 sixteenths
    CHECK (styleSupportsMeter (*fit, 9, 8));
    // 3+3+3: the first group plays the bar's downbeat beat, the second the
    // backbeat, the third the third beat; a group's third eighth repeats its "and".
    CHECK (onTicks (*fit, Piece::Kick) == std::vector<int>{ 0, 12 });
    CHECK (onTicks (*fit, Piece::Snare) == std::vector<int>{ 6 });
    CHECK (onTicks (*fit, Piece::ClosedHat) == std::vector<int>{ 0, 2, 4, 6, 8, 10, 12, 14, 16 });
    for (const auto& l : fit->lanes)
    {
        CHECK (l.weights.size() == 18);
        CHECK (l.velocity == std::make_pair<std::uint8_t, std::uint8_t> (90, 100));
    }
}

TEST_CASE ("a style in its own meter is left exactly as written", "[meterfit]")
{
    const auto st = rock();
    const auto same = fitStyleToMeter (st, 4, 4);
    REQUIRE (same.has_value());
    for (std::size_t i = 0; i < st.lanes.size(); ++i) CHECK (same->lanes[i].weights == st.lanes[i].weights);
}

TEST_CASE ("an odd-meter style plays in other odd meters, its closing group learned", "[meterfit]")
{
    const auto st = shipped ("odd_7_8");
    for (const auto& [num, den] : std::vector<std::pair<int, int>>{
             { 5, 8 }, { 9, 8 }, { 11, 8 }, { 13, 8 }, { 15, 16 }, { 5, 4 }, { 4, 4 }, { 6, 8 }, { 7, 4 } })
    {
        INFO (num << "/" << den);
        const auto fit = fitStyleToMeter (st, (std::uint8_t) num, (std::uint8_t) den);
        REQUIRE (fit.has_value());
        // Every voice of the style keeps playing, with a real pattern (not one hit).
        for (const auto& l : fit->lanes)
        {
            INFO (toString (l.piece));
            float sum = 0.0f;
            for (float w : l.weights) sum += w;
            CHECK (sum >= 1.0f);
        }
        // It composes: kick and snare on more than one tick over a few bars.
        std::set<int> kicks, snares;
        for (std::uint64_t seed = 1; seed <= 4; ++seed)
            for (const auto& e : composeBar (*fit, PersonaDef{}, 0.8f, seed).groove)
            {
                if (e.piece == Piece::Kick) kicks.insert (e.tick);
                if (e.piece == Piece::Snare) snares.insert (e.tick);
            }
        CHECK (kicks.size() >= 2);
        CHECK (snares.size() >= 1);
    }
}

TEST_CASE ("a triplet style keeps its triplet cells in a compound meter", "[meterfit]")
{
    const auto st = shipped ("blues_shuffle");
    const auto fit = fitStyleToMeter (st, 6, 8);
    REQUIRE (fit.has_value());
    CHECK (barTicks (*fit) % 6 == 0); // whole ticks per eighth
    for (const auto& l : fit->lanes)
    {
        float sum = 0.0f;
        for (float w : l.weights) sum += w;
        INFO (toString (l.piece));
        CHECK (sum > 0.0f);
    }
}

TEST_CASE ("every shipped style fits every supported meter", "[meterfit]")
{
    namespace fs = std::filesystem;
    int fitted = 0;
    for (const auto& e : fs::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/styles"))
    {
        const auto st = shipped (e.path().stem().string());
        for (const int den : { 2, 4, 8, 16 })
            for (int num = 1; num <= kMaxMeterNumerator; ++num)
            {
                if (! meterIsSupported ((std::uint8_t) num, (std::uint8_t) den)) continue;
                INFO (e.path().stem().string() << " in " << num << "/" << den);
                const auto fit = fitStyleToMeter (st, (std::uint8_t) num, (std::uint8_t) den);
                REQUIRE (fit.has_value());
                CHECK (barTicks (*fit) == fit->lanes.front().weights.size());
                ++fitted;
            }
    }
    CHECK (fitted > 50 * 60);
}

TEST_CASE ("in x/8 a one-beat fill covers the last group, not a lone eighth", "[meterfit][fill]")
{
    const auto fit = fitStyleToMeter (shipped ("basic_rock"), 6, 8);
    REQUIRE (fit.has_value());
    PersonaDef p;
    FillDials d;
    d.lengthBeats = 1; // the last felt beat: a dotted quarter in 6/8
    int filled = 0;
    for (std::uint64_t seed = 1; seed <= 8; ++seed)
    {
        const auto f = composeFill (*fit, p, 0.8f, seed, FillPowerProfile::Constant, d);
        CHECK (f.startTick == 6); // 12 ticks, 3+3 eighths of 2 sixteenths
        filled += ! f.events.empty();
    }
    // As often as the same one-beat fill in the style's own 4/4.
    int native = 0;
    for (std::uint64_t seed = 1; seed <= 8; ++seed)
        native += ! composeFill (shipped ("basic_rock"), p, 0.8f, seed, FillPowerProfile::Constant, d).events.empty();
    CHECK (filled >= native - 1);
    CHECK (filled >= 6);
}

TEST_CASE ("a half-time backbeat (the one drop on beat 3) lands on the second group of a two-group meter", "[meterfit]")
{
    const auto st = shipped ("reggae"); // kick and side stick on beat 3 only
    for (const auto& [num, den, drop] : std::vector<std::tuple<int, int, int>>{ { 6, 8, 6 }, { 2, 4, 4 } })
    {
        INFO (num << "/" << den);
        const auto fit = fitStyleToMeter (st, (std::uint8_t) num, (std::uint8_t) den);
        REQUIRE (fit.has_value());
        CHECK (onTicks (*fit, Piece::Kick) == std::vector<int>{ drop });
        CHECK (onTicks (*fit, Piece::SideStick) == std::vector<int>{ drop });
    }
    // A plain backbeat keeps the second group for its own snare, and beat 3's
    // kick becomes the pickup on six (rock 6/8: kick 1 and 6, snare 4).
    const auto r = fitStyleToMeter (rock(), 6, 8);
    REQUIRE (r.has_value());
    CHECK (onTicks (*r, Piece::Kick) == std::vector<int>{ 0, 10 });
    CHECK (onTicks (*r, Piece::Snare) == std::vector<int>{ 6 });
    // A waltz's third beat (its Lilt kick) is not lost in 6/8 either.
    const auto waltz = fitStyleToMeter (shipped ("jazz_waltz"), 6, 8);
    REQUIRE (waltz.has_value());
    bool lilt = false;
    for (const auto& l : waltz->lanes)
        if (l.piece == Piece::Kick)
            for (const auto& v : l.variants)
                if (v.name == "Lilt")
                    for (std::size_t t = 1; t < v.weights.size(); ++t) lilt = lilt || v.weights[t] > 0.5f;
    CHECK (lilt);
}

TEST_CASE ("in x/16 a pulse is a sixteenth: the hats keep their speed, the groups take the beats' roles", "[meterfit]")
{
    const auto fit = fitStyleToMeter (rock(), 15, 16); // 3+3+3+3+3 sixteenths
    REQUIRE (fit.has_value());
    CHECK (barTicks (*fit) == 15);
    CHECK (onTicks (*fit, Piece::ClosedHat)
           == std::vector<int>{ 0, 2, 3, 5, 6, 8, 9, 11, 12, 14 }); // eighths per group
    CHECK (onTicks (*fit, Piece::Kick) == std::vector<int>{ 0, 6, 12 });
    CHECK (onTicks (*fit, Piece::Snare) == std::vector<int>{ 3, 9 });
}

TEST_CASE ("in x/16 a one-beat fill spans a quarter note's worth of groups", "[meterfit][fill]")
{
    const auto fit = fitStyleToMeter (shipped ("basic_rock"), 17, 16); // 2+2+2+2+2+2+2+3
    REQUIRE (fit.has_value());
    FillDials d;
    d.lengthBeats = 1;
    // The last two groups (2+3 sixteenths, one tick each), not a lone dotted eighth.
    CHECK (composeFill (*fit, PersonaDef{}, 0.8f, 1, FillPowerProfile::Constant, d).startTick == 12);
}

TEST_CASE ("the hi-hat foot counts the felt beats: groups in x/8 and x/16, never every short pulse", "[meterfit][fill]")
{
    const auto ticksOf = [] (const StyleDef& s, HihatFoot foot) {
        std::vector<Event> ev;
        applyHihatFoot (ev, foot, (std::uint16_t) barTicks (s), s, 100.0f);
        std::vector<int> t;
        for (const auto& e : ev) t.push_back (e.tick);
        return t;
    };
    const auto meter = [] (int num, int den) {
        auto s = *fitStyleToMeter (rock(), (std::uint8_t) num, (std::uint8_t) den);
        return s;
    };
    CHECK (ticksOf (rock(), HihatFoot::Quarter) == std::vector<int>{ 0, 4, 8, 12 }); // 4/4 as before
    CHECK (ticksOf (rock(), HihatFoot::Backbeat) == std::vector<int>{ 4, 12 });
    CHECK (ticksOf (meter (6, 8), HihatFoot::Quarter) == std::vector<int>{ 0, 6 });                // 3+3
    CHECK (ticksOf (meter (6, 8), HihatFoot::Eighth) == std::vector<int>{ 0, 2, 4, 6, 8, 10 });     // each eighth
    CHECK (ticksOf (meter (7, 8), HihatFoot::Backbeat) == std::vector<int>{ 4 });                   // 2+2+3: group 2
    CHECK (ticksOf (meter (15, 16), HihatFoot::Quarter) == std::vector<int>{ 0, 3, 6, 9, 12 });     // 3+3+3+3+3
    CHECK (ticksOf (meter (15, 16), HihatFoot::Eighth) == std::vector<int>{ 0, 2, 3, 5, 6, 8, 9, 11, 12, 14 });
}

TEST_CASE ("a snare the style plays at home never vanishes in another meter", "[meterfit]")
{
    // 11/8 as 3+3+3+2 eighths, the snare on each three-group's last eighth: a place 4/4's
    // two-pulse beats do not have. It lands on the host bar's backbeats instead of nowhere.
    StyleDef s;
    s.id = "odd";
    s.timeSignature = { 11, 8 };
    s.subdivision = 16;
    s.beatGrouping = std::vector<std::uint8_t>{ 3, 3, 3, 2 };
    Lane snare;
    snare.piece = Piece::Snare;
    snare.limb = Limb::LeftHand;
    snare.weights.assign (22, 0.0f);
    for (const int t : { 4, 10, 16 }) snare.weights[(std::size_t) t] = 1.0f;
    snare.velocity = { 90, 110 };
    s.lanes = { snare };
    const auto fitted = fitStyleToMeter (s, 4, 4);
    REQUIRE (fitted);
    const auto& w = fitted->lanes[0].weights;
    REQUIRE (w.size() == 16);
    CHECK (w[4] == 1.0f); // beat 2
    CHECK (w[12] == 1.0f); // beat 4
}
