// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_compose/compose.hpp"
#include "dp_compose/fill.hpp"
#include "dp_model/io.hpp"

#include <algorithm>
#include <set>
#include <cmath>
#include <filesystem>
#include <map>
#include <fstream>
#include <sstream>

using namespace dp;

namespace
{
std::string slurp (const std::string& p)
{
    std::ifstream f (p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
std::string dir()
{
#ifdef DP_ASSETS_XML_DIR
    return DP_ASSETS_XML_DIR;
#else
    return "assets-xml";
#endif
}
} // namespace

TEST_CASE ("fill power profiles ramp in the right direction", "[fill]")
{
    using P = FillPowerProfile;
    REQUIRE (profileGain (P::Constant, 0.0f, 0) == profileGain (P::Constant, 1.0f, 1));
    REQUIRE (profileGain (P::RampDown, 0.0f, 0) > profileGain (P::RampDown, 1.0f, 15));
    REQUIRE (profileGain (P::RampDown, 1.0f, 15) < 0.0f);
    REQUIRE (profileGain (P::RampDownHard, 1.0f, 15) < profileGain (P::RampDown, 1.0f, 15));
    REQUIRE (profileGain (P::RampUp, 0.0f, 0) < 0.0f);
    REQUIRE (std::abs (profileGain (P::RampUp, 1.0f, 15)) < 0.01f);
    REQUIRE (profileGain (P::Accented, 0.0f, 0) > profileGain (P::Accented, 0.25f, 1));
}

TEST_CASE ("a fill is deterministic and non-empty for a real style", "[fill]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/basic_rock.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/bolt.xml")));
    auto a = composeFill (st, pe, 0.7f, 99, FillPowerProfile::Constant, FillDials{}).events;
    auto b = composeFill (st, pe, 0.7f, 99, FillPowerProfile::Constant, FillDials{}).events;
    REQUIRE (! a.empty());
    REQUIRE (a.size() == b.size());
    // Resolves with a crash on the next downbeat.
    REQUIRE (composeFill (st, pe, 0.7f, 99, FillPowerProfile::Constant, FillDials{}).landing.has_value());
}

TEST_CASE ("a sparse one-beat fill is never silence: it plays at least its first beat", "[fill]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/brush_ballad.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/simply.xml")));
    FillDials d = pe.fillDefaults; // sparse, simple
    d.lengthBeats = 1;
    d.lengthVary = 0.0f;
    int empty = 0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed)
    {
        const auto f = composeFill (st, pe, 0.5f, seed, FillPowerProfile::Constant, d);
        empty +=
            std::none_of (f.events.begin(), f.events.end(), [&f] (const Event& e) { return e.tick == f.startTick; });
    }
    CHECK (empty == 0);
    FillDials none = d;
    none.densityScale = 0.0f;
    CHECK (composeFill (st, pe, 0.5f, 1, FillPowerProfile::Constant, none).events.empty()); // density 0: none
}

TEST_CASE ("a fill can lean on the hi-hat, and end on the cymbal the drummer picks", "[fill][focus]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/hard_rock.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/marge.xml")));
    const auto hats = [&] (float focus) {
        FillDials d;
        d.hatFocus = focus;
        int n = 0;
        for (std::uint64_t seed = 1; seed <= 20; ++seed)
            for (const auto& e : composeFill (st, pe, 0.8f, seed, FillPowerProfile::Constant, d).events)
                n += e.piece == Piece::ClosedHat;
        return n;
    };
    CHECK (hats (0.8f) > hats (0.0f) + 20);
    // Without hat focus the fill is the one it always was (no draw is spent on it).
    FillDials plain;
    CHECK (composeFill (st, pe, 0.8f, 3, FillPowerProfile::Constant, plain).events.size()
           == composeFill (st, pe, 0.8f, 3, FillPowerProfile::Constant, FillDials{}).events.size());

    // The end crash: the style's crash, the cymbal picked, or the crash when the pick cannot sound.
    FillDials d;
    d.endCrash = 1.0f;
    CHECK (composeFill (st, pe, 0.8f, 3, FillPowerProfile::Constant, d).landing->piece == Piece::Crash1);
    d.endCymbal = EndCymbal::Crash2;
    CHECK (composeFill (st, pe, 0.8f, 3, FillPowerProfile::Constant, d).landing->piece == Piece::Crash2);
    d.endCymbal = EndCymbal::China;
    REQUIRE (playerCapacity (st, pe).count (Piece::China)); // in Hard Rock's reach
    CHECK (composeFill (st, pe, 0.8f, 3, FillPowerProfile::Constant, d).landing->piece == Piece::China);
    auto basic = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/basic_rock.xml")));
    REQUIRE_FALSE (playerCapacity (basic, pe).count (Piece::China));
    CHECK (composeFill (basic, pe, 0.8f, 3, FillPowerProfile::Constant, d).landing->piece == Piece::Crash1);
}

TEST_CASE ("a simpler fill is shorter, sparser and leaves the toms to the snare", "[fill][simplify]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/synth_pop_80s.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/boris.xml"))); // a tom player
    const auto ticks = barTicks (st);
    const auto isTom = [] (Piece p) {
        return p == Piece::HighTom || p == Piece::HighMidTom || p == Piece::LowTom || p == Piece::LowMidTom
            || p == Piece::FloorTom || p == Piece::LowFloorTom;
    };
    const auto measure = [&] (float simplify) {
        FillDials d = pe.fillDefaults;
        d.simplify = simplify;
        int toms = 0, notes = 0;
        std::size_t voices = 0; // the most toms one fill plays
        std::uint16_t earliest = ticks;
        for (std::uint64_t seed = 1; seed <= 30; ++seed)
        {
            const auto f = composeFill (st, pe, 1.0f, seed, FillPowerProfile::Constant, d);
            earliest = std::min (earliest, f.startTick);
            notes += (int) f.events.size();
            std::set<Piece> tomVoices;
            for (const auto& e : f.events)
                if (isTom (e.piece))
                {
                    ++toms;
                    tomVoices.insert (e.piece);
                }
            voices = std::max (voices, tomVoices.size());
        }
        return std::tuple{ toms, notes, voices, earliest };
    };
    const auto [toms0, notes0, voices0, start0] = measure (0.0f);
    const auto [toms5, notes5, voices5, start5] = measure (0.5f);
    CHECK (start5 >= ticks - ticks / 4); // one beat at the most
    CHECK (start0 < start5);
    CHECK (voices5 <= 1); // one tom
    CHECK (toms5 * 3 <= toms0);
    CHECK (notes5 < notes0);
    CHECK (toms5 > 0); // still a fill, not the snare alone
    (void) voices0;
}

TEST_CASE ("fill Stop drops the tail, Random tom direction stays deterministic", "[fill]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/modern_metal.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/bolt.xml")));

    FillDials d;
    d.stop = 0.25f; // cut last quarter
    auto stopped = composeFill (st, pe, 0.7f, 7, FillPowerProfile::Constant, d).events;
    const std::uint16_t ticks = std::max<std::uint16_t> (st.subdivision, 1);
    const std::uint16_t keepUntil = static_cast<std::uint16_t> (std::round (ticks * 0.75f));
    for (auto& e : stopped) REQUIRE (e.tick < keepUntil);

    FillDials r;
    r.tomDirection = TomDirection::Random;
    auto a = composeFill (st, pe, 0.7f, 7, FillPowerProfile::Constant, r).events;
    auto b = composeFill (st, pe, 0.7f, 7, FillPowerProfile::Constant, r).events;
    REQUIRE (a.size() == b.size()); // same seed -> same Random choice
}

TEST_CASE ("fill Set A dials have measurable effect (length, kick, doubles, simple)", "[fill]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/basic_rock.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/bolt.xml")));
    const std::uint16_t ticks = std::max<std::uint16_t> (st.subdivision, 1);
    const std::uint8_t beats = st.timeSignature.first; // 4 for 4/4

    // Length: 1 beat keeps only the last quarter of the bar (plus/minus vary=0).
    FillDials len;
    len.lengthBeats = 1;
    auto shortFill = composeFill (st, pe, 0.7f, 11, FillPowerProfile::Constant, len).events;
    const std::uint16_t startTick =
        static_cast<std::uint16_t> (std::round (ticks - 1.0f * (float) ticks / (float) beats));
    for (auto& e : shortFill) REQUIRE (e.tick >= startTick);

    // Kick singles: adds RightFoot kicks that a bare fill of the same seed lacks.
    FillDials base;
    FillDials kick;
    kick.kickSingles = 1.0f;
    auto bare = composeFill (st, pe, 0.7f, 11, FillPowerProfile::Constant, base).events;
    auto withKick = composeFill (st, pe, 0.7f, 11, FillPowerProfile::Constant, kick).events;
    auto countKicks = [] (const std::vector<Event>& v) {
        int n = 0;
        for (auto& e : v)
            if (e.piece == Piece::Kick) ++n;
        return n;
    };
    REQUIRE (countKicks (withKick) > countKicks (bare));

    // Double strokes: adds events (echoes) vs the same seed without them.
    FillDials dbl;
    dbl.doubleStrokes = 1.0f;
    auto withDbl = composeFill (st, pe, 0.7f, 11, FillPowerProfile::Constant, dbl).events;
    REQUIRE (withDbl.size() > bare.size());

    // Simple thins the fill: fewer events at full simplicity.
    FillDials simp;
    simp.simplify = 1.0f;
    auto simpler = composeFill (st, pe, 0.7f, 11, FillPowerProfile::Constant, simp).events;
    REQUIRE (simpler.size() <= bare.size());
}

TEST_CASE ("fill Set B ending ornaments (end crash, chimes, hat ending, early)", "[fill]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/basic_rock.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/bolt.xml")));
    const std::uint16_t ticks = std::max<std::uint16_t> (st.subdivision, 1);
    auto hasCrashAt0 = [] (const std::vector<Event>& v) {
        for (auto& e : v)
            if (e.tick == 0 && (e.piece == Piece::Crash1 || e.piece == Piece::Crash2)) return true;
        return false;
    };

    // End crash default (1.0): the fill lands on a crash, on the NEXT bar's downbeat (its landing),
    // never on its own first tick; 0.0 removes it.
    FillDials on; // endCrash defaults to 1.0
    const auto landed = composeFill (st, pe, 0.7f, 5, FillPowerProfile::Constant, on);
    REQUIRE (landed.landing.has_value());
    CHECK ((landed.landing->piece == Piece::Crash1 || landed.landing->piece == Piece::Crash2));
    CHECK (landed.landing->tick == 0);
    CHECK_FALSE (hasCrashAt0 (landed.events));
    FillDials off;
    off.endCrash = 0.0f;
    REQUIRE_FALSE (composeFill (st, pe, 0.7f, 5, FillPowerProfile::Constant, off).landing.has_value());

    // Chimes always-on adds a Triangle near the bar end -- only in a style that
    // voices a triangle (a dial never forces a voice the style lacks).
    FillDials ch;
    ch.chimes = 1.0f;
    auto hasTriangle = [] (const std::vector<Event>& v) {
        for (auto& e : v)
            if (e.piece == Piece::Triangle) return true;
        return false;
    };
    REQUIRE (! hasTriangle (composeFill (st, pe, 0.7f, 5, FillPowerProfile::Constant, ch).events));
    StyleDef withBell = st;
    withBell.fillRules.pieces.push_back (Piece::Triangle);
    REQUIRE (hasTriangle (composeFill (withBell, pe, 0.7f, 5, FillPowerProfile::Constant, ch).events));

    // Hat ending always-on adds an OpenHat before the end.
    FillDials he;
    he.hatEnding = 1.0f;
    auto withHe = composeFill (st, pe, 0.7f, 5, FillPowerProfile::Constant, he).events;
    bool openHat = false;
    for (auto& e : withHe)
        if (e.piece == Piece::OpenHat && e.tick > 0 && e.tick < ticks) openHat = true;
    REQUIRE (openHat);

    // Early always-on: no non-downbeat event in the last beat region.
    FillDials er;
    er.early = 1.0f;
    er.endCrash = 0.0f;
    auto early = composeFill (st, pe, 0.7f, 5, FillPowerProfile::Constant, er).events;
    const auto lastBeatStart = static_cast<std::uint16_t> (ticks - ticks / st.timeSignature.first);
    for (auto& e : early)
        if (e.tick != 0) REQUIRE (e.tick < lastBeatStart);
}

TEST_CASE ("fill Set C structure (build-up, groove type, stop modes, hihat foot)", "[fill]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/basic_rock.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/bolt.xml")));
    const std::uint16_t ticks = std::max<std::uint16_t> (st.subdivision, 1);

    // Build-up (toms+kick): produces kicks and is deterministic.
    FillDials bu;
    bu.fillType = FillType::BuildTomKick;
    bu.endCrash = 0.0f;
    auto a = composeFill (st, pe, 0.7f, 3, FillPowerProfile::Constant, bu).events;
    auto b = composeFill (st, pe, 0.7f, 3, FillPowerProfile::Constant, bu).events;
    REQUIRE (! a.empty());
    REQUIRE (a.size() == b.size());
    bool hasKick = false;
    for (auto& e : a)
        if (e.piece == Piece::Kick) hasKick = true;
    REQUIRE (hasKick);

    // Groove type: no hats in the fill roll.
    FillDials gr;
    gr.fillType = FillType::Groove;
    gr.endCrash = 0.0f;
    auto groove = composeFill (st, pe, 0.7f, 3, FillPowerProfile::Constant, gr).events;
    for (auto& e : groove) REQUIRE (e.piece != Piece::ClosedHat);

    // HH foot (quarter): adds LeftFoot pedal-hat chicks.
    FillDials hf;
    hf.hihatFoot = HihatFoot::Quarter;
    auto withFoot = composeFill (st, pe, 0.7f, 3, FillPowerProfile::Constant, hf).events;
    bool pedal = false;
    for (auto& e : withFoot)
        if (e.piece == Piece::PedalHat && e.limb == Limb::LeftFoot) pedal = true;
    REQUIRE (pedal);

    // Stop mode LastBeat: nothing (except downbeat) in the last beat.
    FillDials sm;
    sm.stopMode = StopMode::LastBeat;
    sm.endCrash = 0.0f;
    auto stopped = composeFill (st, pe, 0.7f, 3, FillPowerProfile::Constant, sm).events;
    const auto cut = static_cast<std::uint16_t> (ticks - ticks / st.timeSignature.first);
    for (auto& e : stopped)
        if (e.tick != 0) REQUIRE (e.tick < cut);
}

TEST_CASE ("fills escalate with the drummer's energy above a full-groove power", "[fill][power]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/hard_rock.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/bolt.xml")));
    FillDials d;
    d.endCrash = 0.0f;
    d.kickSingles = 0.2f;
    auto strokes = [&] (float energy, float power) {
        PersonaDef p = pe;
        p.energy = energy;
        long n = 0;
        for (std::uint64_t seed = 0; seed < 64; ++seed)
            n += (long) composeFill (st, p, power, seed, FillPowerProfile::Constant, d).events.size();
        return n;
    };
    // Up to a full groove, energy changes nothing.
    REQUIRE (strokes (1.0f, 0.6f) == strokes (0.0f, 0.6f));
    // Energy 0: same fill, only louder, from 0.6 to 1.0.
    REQUIRE (strokes (0.0f, 1.0f) == strokes (0.0f, 0.6f));
    // Energy 1: a busier fill at full power.
    REQUIRE (strokes (1.0f, 1.0f) > strokes (1.0f, 0.6f));
}

TEST_CASE ("fill zero dials never add their voice (zero == never)", "[fill]")
{
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/basic_rock.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/bolt.xml")));

    // All-additive dials at zero + endCrash off = only the base roll (kick/
    // snare/tom/hat from the style), no crash, no triangle, no pedal hat, no
    // ghosts, no added kicks. Probabilistic dials use `rng < dial`, which is
    // false at 0 for every draw, so this must hold across many seeds.
    FillDials z;
    z.endCrash = 0.0f; // the one dial whose default is 1.0
    for (std::uint64_t seed = 0; seed < 64; ++seed)
    {
        auto out = composeFill (st, pe, 0.7f, seed, FillPowerProfile::Constant, z).events;
        for (const auto& e : out)
        {
            REQUIRE (e.piece != Piece::Crash1);
            REQUIRE (e.piece != Piece::Crash2);
            REQUIRE (e.piece != Piece::Triangle);   // chimes = 0
            REQUIRE (e.piece != Piece::PedalHat);    // hihatFoot = Off
            REQUIRE (e.piece != Piece::OpenHat);     // hatEnding / openHatIntro = 0
            // No doubleStrokes echo: every event sits on an integer tick with
            // non-negative micro (the -20ms echo marker is never present at 0).
            REQUIRE (e.microTimingMs >= 0.0f);
        }
    }

    // kickDoubles alone (without kickSingles) is inert: the whole kick block is
    // gated by kickSingles > 0, so a lone kickDoubles can never fire.
    FillDials kd;
    kd.kickDoubles = 1.0f;
    kd.endCrash = 0.0f;
    auto noSingles = composeFill (st, pe, 0.7f, 9, FillPowerProfile::Constant, kd).events;
    FillDials base;
    base.endCrash = 0.0f;
    auto bare = composeFill (st, pe, 0.7f, 9, FillPowerProfile::Constant, base).events;
    REQUIRE (noSingles.size() == bare.size());
}

TEST_CASE ("a fill starts on its first beat, and a Groove fill keeps the hat hand free", "[fill][groove]")
{
    // The Dada / prog 5/4 bar that sounded wrong: a 1-beat Groove fill whose
    // random strokes skipped beat 5 itself (snare-tom-snare on the e-&-a) and
    // put a tom on the right hand, cutting the groove's hat (manual:
    // the length is in beats;: the hat plays throughout a Groove fill).
    auto st = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/prog_5_4.xml")));
    auto pe = std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/dada.xml")));
    const auto isHand = [] (Limb l) {
        return l == Limb::LeftHand || l == Limb::RightHand;
    };
    for (std::uint64_t seed = 1; seed <= 200; ++seed)
    {
        INFO ("seed " << seed);
        const auto f = composeFill (st, pe, 1.0f, seed, pe.fillDefaults.powerProfile, pe.fillDefaults);
        if (f.events.empty()) continue;
        REQUIRE (f.startTick > 0); // lengthBeats = 1: the last beat only
        CHECK (std::any_of (f.events.begin(), f.events.end(),
                            [&] (const Event& e) { return e.tick == f.startTick && isHand (e.limb); }));
        for (const auto& e : f.events) CHECK (e.limb != Limb::RightHand);
    }
}

TEST_CASE ("library sweep: every fill strikes its first beat, a Groove fill never takes the hat hand",
           "[fill][groove][library]")
{
    // The same two heard errors, over the whole shipped library: every style x
    // every drummer x every fill type x lengths x seeds. A failure names the
    // combo so it can be rendered and fixed, never just listened for.
    namespace fs = std::filesystem;
    std::vector<std::pair<std::string, StyleDef>> styles;
    std::vector<std::pair<std::string, PersonaDef>> drummers;
    for (const auto& e : fs::directory_iterator (dir() + "/styles"))
        if (auto r = loadStyleXml (slurp (e.path().string())); std::holds_alternative<StyleDef> (r))
            styles.emplace_back (e.path().stem().string(), std::get<StyleDef> (r));
    for (const auto& e : fs::directory_iterator (dir() + "/personas"))
        if (auto r = loadPersonaXml (slurp (e.path().string())); std::holds_alternative<PersonaDef> (r))
            drummers.emplace_back (e.path().stem().string(), std::get<PersonaDef> (r));
    REQUIRE (styles.size() >= 50);
    REQUIRE (drummers.size() >= 30);

    const auto isHand = [] (Limb l) {
        return l == Limb::LeftHand || l == Limb::RightHand;
    };
    const auto isCymbal = [] (Piece p) {
        return p == Piece::Crash1 || p == Piece::Crash2 || p == Piece::China || p == Piece::Splash || p == Piece::Ride
            || p == Piece::RideBell || p == Piece::ClosedHat || p == Piece::OpenHat || p == Piece::Triangle;
    };
    std::vector<std::string> fails;
    std::size_t fills = 0;
    for (const auto& [sn, st] : styles)
        for (const auto& [pn, pe] : drummers)
            for (const FillType type : { FillType::FreeForm, FillType::Groove, FillType::GrooveFree, FillType::BuildTom,
                                         FillType::BuildTomKick, FillType::BuildSnareTom })
                for (const std::uint8_t beats : { 0, 1, 2 })
                    for (std::uint64_t seed = 1; seed <= 4; ++seed)
                    {
                        FillDials d = pe.fillDefaults;
                        d.fillType = type;
                        d.lengthBeats = beats;
                        const auto f = composeFill (st, pe, 1.0f, seed, d.powerProfile, d);
                        if (f.events.empty()) continue;
                        ++fills;
                        std::ostringstream id;
                        id << sn << " x " << pn << " type " << (int) type << " beats " << (int) beats << " seed "
                           << seed;
                        if (std::none_of (f.events.begin(), f.events.end(), [&] (const Event& e) {
                                return e.tick == f.startTick && (isHand (e.limb) || e.limb == Limb::Percussion);
                            }))
                        {
                            std::string evs;
                            for (const auto& e : f.events)
                                evs += " " + std::to_string (e.tick) + std::string (toString (e.piece)).substr (0, 5);
                            fails.push_back (id.str() + ": first beat (tick " + std::to_string (f.startTick)
                                             + ") not struck |" + evs);
                        }
                        if (type == FillType::Groove)
                            for (const auto& e : f.events)
                                if (e.limb == Limb::RightHand && ! isCymbal (e.piece))
                                {
                                    fails.push_back (id.str() + ": Groove fill puts " + std::string (toString (e.piece))
                                                     + " on the hat hand");
                                    break;
                                }
                    }
    // One line per (style, fill type, failure kind): the count and a first example.
    std::map<std::string, std::pair<int, std::string>> groups;
    for (const auto& f : fails)
    {
        const auto sp = f.find (" x "), ty = f.find (" type "), col = f.find (": ");
        auto& g = groups[f.substr (0, sp) + f.substr (ty, 7) + f.substr (col)];
        if (g.first++ == 0) g.second = f.substr (0, col);
    }
    INFO ("fills checked: " << fills << ", failures: " << fails.size());
    for (const auto& [k, g] : groups) UNSCOPED_INFO (g.first << "x  " << k << "   e.g. " << g.second);
    CHECK (fails.empty());
}

TEST_CASE ("a tom drummer's fills widen to the toms the style tolerates as the power rises", "[fill][reach]")
{
    auto prog = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/prog_5_4.xml")));
    auto rock = std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/basic_rock.xml")));
    // Jerry rolling his toms (his "Tom rolls" mood: a four-tom melodic line).
    const auto tom = applyMoods (std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/jerry.xml"))),
                                 "ss4tyxhv", std::nullopt);
    const auto tomsIn = [&] (const StyleDef& s, float power) {
        std::set<Piece> used;
        for (std::uint64_t seed = 0; seed < 64; ++seed)
            for (const auto& e : composeFill (s, tom, power, seed, FillPowerProfile::Constant, tom.fillDefaults).events)
                if (familyOf (e.piece) == familyOf (Piece::HighTom)) used.insert (e.piece);
        return used;
    };
    // Below a full groove: the drummer's own toms (his tom pattern's four).
    CHECK (tomsIn (prog, 0.5f).size() == 4);
    // Full power on a prog style (reach: six toms): all six.
    CHECK (tomsIn (prog, 1.0f).size() == 6);
    // Basic rock tolerates fewer: the widening never leaves the style.
    const auto cap = styleCapacity (rock);
    for (Piece p : tomsIn (rock, 1.0f)) CHECK (cap.count (p));
}
