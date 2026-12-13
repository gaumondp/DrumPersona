// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The rock, metal and prog styles by era: each style plays the signature its name promises
// (where its kick and snare fall, what keeps time), measured on its own groove (a drummer with no
// habit of its own) over many bars, and the library is grouped into the families the style picker
// shows.

#include "dp_compose/compose.hpp"
#include "dp_model/io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>

using namespace dp;
namespace fs = std::filesystem;

namespace
{
fs::path dir()
{
#ifdef DP_ASSETS_XML_DIR
    return DP_ASSETS_XML_DIR;
#else
    return "assets-xml";
#endif
}
StyleDef style (const std::string& stem)
{
    std::ifstream f (dir() / "styles" / (stem + ".xml"));
    std::ostringstream s;
    s << f.rdbuf();
    auto r = loadStyleXml (s.str());
    REQUIRE (std::holds_alternative<StyleDef> (r));
    return std::get<StyleDef> (r);
}

/** The style's own groove over many bars: a drummer with no habit, at a full-groove power. */
std::vector<Bar> bars (const StyleDef& st, float power = 0.8f, int n = 64)
{
    PersonaDef plain;
    plain.id = "plain";
    plain.displayName = "Plain";
    std::vector<Bar> out;
    for (int seed = 0; seed < n; ++seed) out.push_back (composeBar (st, plain, power, (std::uint64_t) seed * 7919 + 1));
    return out;
}

bool has (const Bar& b, Piece p, int tick)
{
    for (const auto& e : b.groove)
        // A snare ghost note is not the backbeat.
        if (e.piece == p && e.tick == tick && (p != Piece::Snare || e.velocity >= 60)) return true;
    return false;
}
/** The share of bars where every one of `ticks` holds `p`. */
double share (const std::vector<Bar>& bs, Piece p, std::set<int> ticks)
{
    int ok = 0;
    for (const auto& b : bs)
    {
        bool all = true;
        for (int t : ticks) all = all && has (b, p, t);
        ok += all ? 1 : 0;
    }
    return (double) ok / (double) bs.size();
}
/** Mean strokes of `pred` per bar. */
double perBar (const std::vector<Bar>& bs, const std::function<bool (const Event&)>& pred)
{
    double n = 0;
    for (const auto& b : bs)
        for (const auto& e : b.groove) n += pred (e) ? 1 : 0;
    return n / (double) bs.size();
}
bool hat (const Event& e) { return e.piece == Piece::ClosedHat || e.piece == Piece::OpenHat; }
bool ride (const Event& e) { return e.piece == Piece::Ride || e.piece == Piece::RideBell; }
} // namespace

TEST_CASE ("the rock, metal and prog families by era", "[styles][era]")
{
    std::map<std::string, std::string> family;
    for (const auto& f : fs::directory_iterator (dir() / "styles"))
        if (f.path().extension() == ".xml") family[f.path().stem().string()] = style (f.path().stem().string()).family;
    const std::map<std::string, std::set<std::string>> expected = {
        { "Rock 50s-60s",
          { "rockabilly", "surf_rock", "train_beat", "eighth_rock", "clave_tom_beat", "psychedelic_toms" } },
        { "Rock 70s",
          { "basic_rock", "hard_rock", "punk", "ride_rock", "half_time_rock", "motorik", "soft_rock_16ths",
            "glam_stomp" } },
        { "Rock 80s & New Wave",
          { "arena_rock", "post_punk", "gloom_waltz", "synth_pop_80s", "dbeat", "power_ballad_12_8" } },
        { "Rock 90s-today",
          { "grunge", "indie", "jangle_drive", "open_hat_rush", "snare_bounce", "wash_ballad", "tribal_toms",
            "pop_punk_two_beat", "post_rock_build" } },
        { "Metal",
          { "modern_metal", "metal_blast_beat", "metal_gallop", "thrash_skank", "groove_metal", "nu_metal",
            "stoner_doom", "djent" } },
        { "Prog",
          { "prog_5_4", "prog_9_8", "odd_7_8", "math_rock", "prog_7_4", "prog_5_8", "prog_6_8_pastoral",
            "prog_11_8" } },
        { "Polyrhythms",
          { "three_over_four", "triplet_half_time", "four_over_three", "hemiola_6_8", "afro_bell_12_8" } },
    };
    for (const auto& [fam, stems] : expected)
        for (const auto& s : stems)
        {
            INFO (s);
            REQUIRE (family.count (s));
            CHECK (family[s] == fam);
        }
    for (const auto& [stem, fam] : family)
    {
        INFO (stem);
        CHECK (fam != "Alternative & Post-Punk"); // folded into the eras
        CHECK (fam != "Metal & Prog");            // two families now
        CHECK (fam != "Rock");                    // every rock style has its era
    }
}

namespace
{
/** Where a style's voices fall: per role (kick, backbeat, closed hat, open hat, ride, toms,
    hand percussion), the share of bars with a stroke on each cell, over many bars. */
std::vector<double> profile (const StyleDef& st)
{
    const auto role = [] (Piece p) -> int {
        switch (p)
        {
            case Piece::Kick:
            case Piece::Kick2:        return 0;
            case Piece::Snare:
            case Piece::SnareRimshot:
            case Piece::SideStick:    return 1;
            case Piece::ClosedHat:
            case Piece::PedalHat:     return 2;
            case Piece::OpenHat:      return 3;
            case Piece::Ride:
            case Piece::RideBell:     return 4;
            case Piece::HighTom:
            case Piece::HighMidTom:
            case Piece::LowMidTom:
            case Piece::LowTom:
            case Piece::FloorTom:
            case Piece::LowFloorTom:  return 5;
            case Piece::HandClap:
            case Piece::Tambourine:
            case Piece::Cowbell:      return 6;
            default:                  return -1;
        }
    };
    const auto bs = bars (st, 0.8f, 96);
    const std::size_t cells = barTicks (st);
    std::vector<double> v (7 * cells, 0.0);
    for (const auto& b : bs)
    {
        std::set<std::pair<int, int>> seen;
        for (const auto& e : b.groove)
            if (const int r = role (e.piece); r >= 0 && e.tick < cells) // its ghost notes too
                seen.insert ({ r, (int) e.tick });
        for (const auto& [r, t] : seen) v[(std::size_t) r * cells + (std::size_t) t] += 1.0;
    }
    for (auto& x : v) x /= (double) bs.size();
    return v;
}
} // namespace

TEST_CASE ("no two shipped styles of one meter play the same groove", "[styles][era][distinct]")
{
    struct One
    {
        std::string stem;
        StyleDef st;
        std::vector<double> prof;
    };
    std::vector<One> all;
    for (const auto& f : fs::directory_iterator (dir() / "styles"))
        if (f.path().extension() == ".xml")
        {
            auto st = style (f.path().stem().string());
            all.push_back ({ f.path().stem().string(), st, profile (st) });
        }
    // The sum over every role and cell of how differently often two styles strike there: one
    // whole voice moved (four hats from the beats to the "ands") counts 8.
    constexpr double kMinApart = 3.0;
    for (std::size_t i = 0; i < all.size(); ++i)
        for (std::size_t j = i + 1; j < all.size(); ++j)
        {
            const auto& a = all[i];
            const auto& b = all[j];
            if (a.st.timeSignature != b.st.timeSignature || a.prof.size() != b.prof.size()) continue;
            double d = 0.0;
            for (std::size_t k = 0; k < a.prof.size(); ++k) d += std::abs (a.prof[k] - b.prof[k]);
            // A swing or a grid of its own also tells two styles apart.
            if (a.st.subdivision != b.st.subdivision || std::abs (a.st.swing - b.st.swing) > 0.15f) d += kMinApart;
            INFO (a.stem << " vs " << b.stem << ": " << d);
            CHECK (d >= kMinApart);
        }
}

TEST_CASE ("each era style plays the signature its name promises", "[styles][era]")
{
    using P = Piece;
    SECTION ("Ride Rock: the ride keeps time, the backbeat on 2 and 4")
    {
        const auto bs = bars (style ("ride_rock"));
        CHECK (perBar (bs, ride) >= 6.0);
        CHECK (perBar (bs, hat) <= 1.0);
        CHECK (share (bs, P::Snare, { 4, 12 }) >= 0.9);
    }
    SECTION ("Half-Time Rock: the snare on 3 only")
    {
        const auto bs = bars (style ("half_time_rock"));
        CHECK (share (bs, P::Snare, { 8 }) >= 0.9);
        CHECK (share (bs, P::Snare, { 4 }) <= 0.1);
        CHECK (share (bs, P::Snare, { 12 }) <= 0.1);
    }
    SECTION ("Motorik: kick on 1 and 3, straight eighths, the same bar again and again")
    {
        const auto bs = bars (style ("motorik"));
        CHECK (share (bs, P::Kick, { 0, 8 }) >= 0.9);
        CHECK (share (bs, P::ClosedHat, { 0, 2, 4, 6, 8, 10, 12, 14 }) >= 0.8);
        CHECK (share (bs, P::Snare, { 4, 12 }) >= 0.9);
        std::map<std::vector<std::pair<int, int>>, int> shapes;
        for (const auto& b : bs)
        {
            std::vector<std::pair<int, int>> s;
            for (const auto& e : b.groove) s.emplace_back (e.tick, (int) e.piece);
            std::sort (s.begin(), s.end());
            ++shapes[s];
        }
        int most = 0;
        for (const auto& [s, n] : shapes) most = std::max (most, n);
        CHECK (most >= (int) bs.size() / 2); // hypnotic: one bar most of the time
    }
    SECTION ("Soft Rock 16ths: sixteenths on the hi-hat, the backbeat on 2 and 4")
    {
        const auto bs = bars (style ("soft_rock_16ths"));
        CHECK (perBar (bs, hat) >= 12.0);
        CHECK (share (bs, P::Snare, { 4, 12 }) >= 0.9);
    }
    SECTION ("80s Synth Pop: machine sixteenths, the clap doubling the snare on 2 and 4")
    {
        const auto bs = bars (style ("synth_pop_80s"));
        CHECK (perBar (bs, hat) >= 12.0);
        CHECK (share (bs, P::Snare, { 4, 12 }) >= 0.9);
        CHECK (share (bs, P::HandClap, { 4, 12 }) >= 0.9);
        CHECK (share (bs, P::Kick, { 0 }) >= 0.95);
    }
    SECTION ("Glam Stomp: two kicks then the snare doubled by claps, no hi-hat")
    {
        const auto bs = bars (style ("glam_stomp"));
        CHECK (share (bs, P::Kick, { 0, 8 }) >= 0.95);
        CHECK (share (bs, P::Snare, { 4, 12 }) >= 0.95);
        CHECK (share (bs, P::HandClap, { 4, 12 }) >= 0.95);
        CHECK (perBar (bs, hat) <= 0.5);
    }
    SECTION ("Hardcore D-Beat: the snare on every off-beat eighth, the kick's d-beat figure")
    {
        const auto bs = bars (style ("dbeat"));
        CHECK (share (bs, P::Snare, { 2, 6, 10, 14 }) >= 0.9);
        CHECK (share (bs, P::Kick, { 0, 5, 8 }) >= 0.8);
    }
    SECTION ("Pop-Punk Two-Beat: kick on every beat, snare on every off-beat, the hi-hat in eighths")
    {
        const auto bs = bars (style ("pop_punk_two_beat"));
        CHECK (share (bs, P::Kick, { 0, 4, 8, 12 }) >= 0.8);
        CHECK (share (bs, P::Snare, { 2, 6, 10, 14 }) >= 0.8);
        CHECK (perBar (bs, hat) >= 7.0);
    }
    SECTION ("Metal Gallop: the kick's gallop (one, then two sixteenths) under a 2-4 backbeat")
    {
        const auto bs = bars (style ("metal_gallop"));
        CHECK (share (bs, P::Kick, { 0, 2, 3, 8, 10, 11 }) >= 0.8);
        CHECK (share (bs, P::Snare, { 4, 12 }) >= 0.9);
    }
    SECTION ("Thrash Skank: kick and cymbal on the beat, the snare on every off-beat")
    {
        const auto bs = bars (style ("thrash_skank"));
        CHECK (share (bs, P::Kick, { 0, 4, 8, 12 }) >= 0.8);
        CHECK (share (bs, P::Snare, { 2, 6, 10, 14 }) >= 0.8);
        CHECK (perBar (bs, [] (const Event& e) { return e.piece == P::Crash1 || e.piece == P::China || ride (e); })
               >= 3.0);
        CHECK (perBar (bs, hat) <= 1.0); // not a hi-hat two-beat: that is Pop-Punk
    }
    SECTION ("Groove Metal: half time, kick bursts in sixteenth pairs")
    {
        const auto bs = bars (style ("groove_metal"));
        CHECK (share (bs, P::Snare, { 8 }) >= 0.9);
        double pairs = 0;
        for (const auto& b : bs)
            for (int t = 0; t < 15; ++t) pairs += has (b, P::Kick, t) && has (b, P::Kick, t + 1) ? 1 : 0;
        CHECK (pairs / (double) bs.size() >= 2.0);
    }
    SECTION ("Clave Tom Beat: the floor tom plays the 3-2 clave")
    {
        const auto bs = bars (style ("clave_tom_beat"));
        CHECK (share (bs, P::FloorTom, { 0, 3, 10, 12 }) >= 0.8); // the strokes son and rumba 3-2 claves share
    }
    SECTION ("Psychedelic Toms: the ride keeps time, toms roll under it, the backbeat holds")
    {
        const auto bs = bars (style ("psychedelic_toms"));
        CHECK (perBar (bs, ride) >= 6.0);
        CHECK (perBar (bs, [] (const Event& e) { return e.piece >= P::HighTom && e.piece <= P::LowFloorTom; }) >= 4.0);
        CHECK (share (bs, P::Snare, { 4, 12 }) >= 0.9);
    }
    SECTION ("Power Ballad 12/8: triplet eighths, the backbeat on the 4th and 10th eighths")
    {
        const auto st = style ("power_ballad_12_8");
        CHECK (st.timeSignature == TimeSig{ 12, 8 });
        const auto bs = bars (st);
        CHECK (share (bs, P::Kick, { 0 }) >= 0.95);
        CHECK (share (bs, P::Snare, { 6, 18 }) >= 0.9);
        CHECK (perBar (bs, [] (const Event& e) { return hat (e) || ride (e); }) >= 10.0);
    }
    SECTION ("Post-Rock Build: the floor tom drives in eighths, the ride on the beats")
    {
        const auto bs = bars (style ("post_rock_build"));
        CHECK (perBar (bs, [] (const Event& e) { return e.piece == P::FloorTom; }) >= 6.0);
        CHECK (perBar (bs, ride) >= 3.0);
    }
    SECTION ("Nu Metal: half time, hip-hop kicks off the beat, the hi-hat in eighths")
    {
        const auto bs = bars (style ("nu_metal"));
        CHECK (share (bs, P::Snare, { 8 }) >= 0.9);
        CHECK (perBar (bs, hat) >= 7.0);
        double off = 0, all = 0;
        for (const auto& b : bs)
            for (const auto& e : b.groove)
                if (e.piece == P::Kick)
                {
                    ++all;
                    off += e.tick % 4 != 0 ? 1 : 0;
                }
        CHECK (off / all >= 0.4);
    }
    SECTION ("Stoner Doom: half time, the ride on every beat")
    {
        const auto bs = bars (style ("stoner_doom"));
        CHECK (share (bs, P::Snare, { 8 }) >= 0.9);
        CHECK (share (bs, P::Ride, { 0, 4, 8, 12 }) >= 0.9);
    }
    SECTION ("Djent: the kick in a 3+3+3+3+4 cell against the bar, half-time snare")
    {
        const auto bs = bars (style ("djent"));
        CHECK (share (bs, P::Kick, { 0, 3, 6, 9, 12 }) >= 0.8);
        CHECK (share (bs, P::Snare, { 8 }) >= 0.9);
    }
    SECTION ("Prog 5/8 and 11/8: their own meters, the kick on each group")
    {
        const auto five = style ("prog_5_8");
        CHECK (five.timeSignature == TimeSig{ 5, 8 });
        REQUIRE (five.beatGrouping.has_value());
        CHECK (*five.beatGrouping == std::vector<std::uint8_t>{ 3, 2 });
        CHECK (share (bars (five), P::Kick, { 0, 6 }) >= 0.9);
        const auto eleven = style ("prog_11_8");
        CHECK (eleven.timeSignature == TimeSig{ 11, 8 });
        REQUIRE (eleven.beatGrouping.has_value());
        CHECK (*eleven.beatGrouping == std::vector<std::uint8_t>{ 3, 3, 3, 2 });
        CHECK (share (bars (eleven), P::Kick, { 0, 6, 12, 18 }) >= 0.8);
    }
    SECTION ("Prog 6/8 Pastoral: the ride in eighths, the backbeat on the 4th eighth")
    {
        const auto st = style ("prog_6_8_pastoral");
        CHECK (st.timeSignature == TimeSig{ 6, 8 });
        const auto bs = bars (st);
        CHECK (perBar (bs, ride) >= 5.0);
        CHECK (share (bs, P::Snare, { 6 }) >= 0.9);
    }
    SECTION ("Prog 7/4: written in its own meter, grouped 4+3")
    {
        const auto st = style ("prog_7_4");
        CHECK (st.timeSignature == TimeSig{ 7, 4 });
        REQUIRE (st.beatGrouping.has_value());
        CHECK (*st.beatGrouping == std::vector<std::uint8_t>{ 4, 3 });
        const auto bs = bars (st);
        CHECK (share (bs, P::Kick, { 0, 16 }) >= 0.9); // each group opens on the kick
    }
}

TEST_CASE ("each polyrhythm style plays its ratio: even strokes in one limb against the beat in another",
           "[styles][era][poly]")
{
    using P = Piece;
    struct Promise
    {
        const char* stem;
        P cross;                 // the limb's piece that plays the even strokes
        std::set<int> strokes;   // ...on exactly these cells
        P pulse;                 // the piece that keeps the beat
        std::set<int> beats;     // ...on these cells
    };
    for (const auto& pr : std::vector<Promise>{
             // 4/4 on a triplet grid (3 cells a beat): 3 strokes against 4 beats.
             { "three_over_four", P::Ride, { 0, 4, 8 }, P::PedalHat, { 0, 3, 6, 9 } },
             // 6 strokes (quarter-note triplets) against the 4 beats.
             { "triplet_half_time", P::Ride, { 0, 2, 4, 6, 8, 10 }, P::PedalHat, { 0, 3, 6, 9 } },
             // 3/4 on sixteenths (4 cells a beat): 4 dotted eighths against 3 beats.
             { "four_over_three", P::Ride, { 0, 3, 6, 9 }, P::PedalHat, { 0, 4, 8 } },
             // 6/8 (2 cells an eighth): 3 quarter notes against 2 dotted quarters.
             { "hemiola_6_8", P::Ride, { 0, 4, 8 }, P::Kick, { 0, 6 } },
             // 12/8: 6 quarter notes against 4 dotted quarters.
             { "afro_bell_12_8", P::PedalHat, { 0, 4, 8, 12, 16, 20 }, P::Kick, { 0, 6, 12, 18 } },
         })
    {
        INFO (pr.stem);
        const auto st = style (pr.stem);
        CHECK (st.family == "Polyrhythms");
        const auto bs = bars (st);
        CHECK (share (bs, pr.cross, pr.strokes) >= 0.9);
        CHECK (share (bs, pr.pulse, pr.beats) >= 0.9);
        // Nothing else on the crossing piece: the ratio stays clean.
        CHECK (perBar (bs, [&] (const Event& e) { return e.piece == pr.cross && ! pr.strokes.count (e.tick); }) < 0.2);
        // A polyrhythm style names a drummer who plays them naturally.
        const std::set<std::string> natural{ "sfht9a5a", "7x5b7bf7" }; // Vinnie, Terry
        CHECK (std::any_of (st.suggestedPersonas.begin(), st.suggestedPersonas.end(),
                            [&] (const std::string& id) { return natural.count (id) > 0; }));
    }
}
