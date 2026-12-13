// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The shipped drummers' song moods keep their promise: each name says what changes, and the
// whole library is played to measure that it does (over every shipped style, so a voice one
// style lacks is heard in another).
#include <catch2/catch_test_macros.hpp>

#include "dp_model/io.hpp"
#include "dp_rt/bar_cache.hpp"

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
std::string slurp (const fs::path& p)
{
    std::ifstream f (p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
fs::path dir()
{
#ifdef DP_ASSETS_XML_DIR
    return DP_ASSETS_XML_DIR;
#else
    return "assets-xml";
#endif
}
template <class Def, class Loader> std::map<std::string, Def> loadAll (const fs::path& sub, Loader load)
{
    std::map<std::string, Def> out;
    for (const auto& f : fs::directory_iterator (dir() / sub))
        if (f.path().extension() == ".xml")
            out.emplace (f.path().stem().string(), std::get<Def> (load (slurp (f.path()))));
    return out;
}

bool isTomPiece (Piece p)
{
    return p == Piece::HighTom || p == Piece::HighMidTom || p == Piece::LowMidTom || p == Piece::LowTom
        || p == Piece::FloorTom || p == Piece::LowFloorTom;
}
bool isCrashPiece (Piece p)
{ return p == Piece::Crash1 || p == Piece::Crash2 || p == Piece::China || p == Piece::Splash; }
bool isHandTime (Piece p)
{
    return p == Piece::ClosedHat || p == Piece::HalfOpenHat || p == Piece::OpenHat || p == Piece::Ride
        || p == Piece::RideBell;
}

// What a song mood promises: a count over a played song that goes up (or down) with the mood.
struct Promise
{
    std::function<double (const Bar&)> count;
    bool up{ true };
};

double countIf (const Bar& b, const std::function<bool (const Event&)>& pred)
{
    double n = 0;
    for (const auto& e : b.groove) n += pred (e) ? 1 : 0;
    return n;
}
Promise more (const std::function<bool (const Event&)>& pred)
{
    return { [pred] (const Bar& b) { return countIf (b, pred); }, true };
}
Promise fewer (const std::function<bool (const Event&)>& pred)
{
    return { [pred] (const Bar& b) { return countIf (b, pred); }, false };
}
Promise piece (Piece p)
{
    return more ([p] (const Event& e) { return e.piece == p; });
}

// Every shipped mood name and what it changes. A name missing here fails the test: a new mood
// says what it promises before it ships.
const std::map<std::string, Promise>& promises()
{
    static const std::map<std::string, Promise> table = {
        { "Ride time", piece (Piece::Ride) },
        { "Ride bell", piece (Piece::RideBell) },
        { "Hi-hat time", piece (Piece::ClosedHat) },
        { "On the crash", more ([] (const Event& e) { return isCrashPiece (e.piece); }) },
        { "Floor tom groove", fewer ([] (const Event& e) { return e.piece == Piece::ClosedHat; }) },
        { "Snare on toms", fewer ([] (const Event& e) { return e.piece == Piece::Snare; }) },
        { "Tom rolls", more ([] (const Event& e) { return isTomPiece (e.piece); }) },
        { "Ghost notes", more ([] (const Event& e) {
              return (e.piece == Piece::Snare || e.piece == Piece::SideStick) && e.velocity < 55;
          }) },
        { "Open hats", piece (Piece::OpenHat) },
        { "Chatty hats", more ([] (const Event& e) {
              return e.piece == Piece::ClosedHat || e.piece == Piece::HalfOpenHat || e.piece == Piece::OpenHat;
          }) },
        { "Crash happy", more ([] (const Event& e) { return isCrashPiece (e.piece); }) },
        { "Busy kick", more ([] (const Event& e) { return e.piece == Piece::Kick || e.piece == Piece::Kick2; }) },
        { "Gallop", more ([] (const Event& e) { return e.piece == Piece::Kick || e.piece == Piece::Kick2; }) },
        { "Double kick", piece (Piece::Kick2) },
        { "Cross-stick", piece (Piece::SideStick) },
        { "Rimshots", piece (Piece::SnareRimshot) },
        { "Flams", more ([] (const Event& e) { return e.articulation == Articulation::Grace; }) },
        { "Tambourine", piece (Piece::Tambourine) },
        { "Hat off the backbeat", fewer ([] (const Event& e) { return e.piece == Piece::ClosedHat; }) },
        { "Open-hat ends", piece (Piece::OpenHat) },
        { "Leading hats", piece (Piece::OpenHat) },
        { "Skip the 3", fewer ([] (const Event& e) { return e.piece == Piece::Kick || e.piece == Piece::Snare; }) },
        { "Disco", piece (Piece::Kick) },
        // Loose: the strokes sit further from the grid.
        { "Loose",
          { [] (const Bar& b) {
               double ms = 0;
               for (const auto& e : b.groove) ms += std::abs (e.microTimingMs);
               return ms;
           },
            true } },
        // The percussionists'.
        { "Simple", fewer ([] (const Event&) { return true; }) },
        // The teental: 16 matras over 4 bars, a bol a beat, against the keherwa's 8 a bar.
        { "Teental", fewer ([] (const Event&) { return true; }) },
        { "Cha-cha bell", piece (Piece::Cowbell) },
        { "Clave and shaker", fewer ([] (const Event& e) {
              return e.piece == Piece::CongaLow || e.piece == Piece::CongaHigh || e.piece == Piece::Bongo;
          }) },
        { "Bossa nova", fewer ([] (const Event& e) { return e.piece == Piece::Tambourine; }) },
        { "Pandeiro", piece (Piece::Tambourine) },
        { "Doum and tek", fewer ([] (const Event& e) { return e.piece == Piece::Tambourine; }) },
        { "Palmas only",
          fewer ([] (const Event& e) { return e.piece == Piece::HandDrum1Bass || e.piece == Piece::HandDrum1Slap; }) },
        { "Cajón only", fewer ([] (const Event& e) { return e.piece == Piece::HandClap; }) },
        // Cross rhythm: the time hand on dotted eighths (cells 3 and 9 of a sixteenth bar), off
        // the eighth grid it keeps time on.
        { "Cross", more ([] (const Event& e) { return isHandTime (e.piece) && (e.tick == 3 || e.tick == 9); }) },
        // Ostinato: the feet in 3/4 over the bar, so the kick lands where a cell starts again
        // (beat 4 of a sixteenth bar).
        { "Ostinato", more ([] (const Event& e) { return e.piece == Piece::Kick && e.tick == 12; }) },
        // Psy's: fewer strokes in space; other sticks; the toms; more strokes building and driving.
        { "Space", fewer ([] (const Event&) { return true; }) },
        { "Mallets", more ([] (const Event& e) { return e.articulation == Articulation::Mallet; }) },
        { "Brushes", more ([] (const Event& e) { return e.articulation == Articulation::Brush; }) },
        { "Tribal", more ([] (const Event& e) { return isTomPiece (e.piece); }) },
        { "Build", { [] (const Bar& b) { return b.isFill ? (double) b.groove.size() : 0.0; }, true } }, // tom builds
        { "Drive", more ([] (const Event& e) { return e.piece == Piece::Kick || e.piece == Piece::Kick2; }) },
        // Hans's: waves that end on a lone downbeat; the low toms on the beats; a dry rim tick;
        // huge hits and space.
        { "Swell",
          { [] (const Bar& b) {
               return ! b.groove.empty()
                       && std::all_of (b.groove.begin(), b.groove.end(), [] (const Event& e) { return e.tick == 0; })
                   ? 1.0
                   : 0.0;
           },
            true } },
        { "War drums", more ([] (const Event& e) {
              return (e.piece == Piece::FloorTom || e.piece == Piece::LowFloorTom || e.piece == Piece::LowTom)
                  && e.tick % 4 == 0;
          }) },
        { "Ticking", piece (Piece::SideStick) },
        { "Braams", fewer ([] (const Event&) { return true; }) },
        // Not one cymbal, the hi-hat foot included.
        { "No cymbals",
          { [] (const Bar& b) {
               return countIf (b, [] (const Event& e) {
                   switch (e.piece)
                   {
                       case Piece::ClosedHat:
                       case Piece::HalfOpenHat:
                       case Piece::OpenHat:
                       case Piece::PedalHat:
                       case Piece::Ride:
                       case Piece::Ride2:
                       case Piece::RideBell:
                       case Piece::Crash1:
                       case Piece::Crash2:
                       case Piece::China:
                       case Piece::Splash:      return true;
                       default:                 return false;
                   }
               });
           },
            false } },
        // A fill bar plays more drum strokes (its snare and toms; a short fill leaves the groove's
        // hats and kicks before it, which are not the fill).
        { "Big fills",
          { [] (const Bar& b) {
               return b.isFill ? countIf (b,
                                          [] (const Event& e) {
                                              return isTomPiece (e.piece) || e.piece == Piece::Snare
                                                  || e.piece == Piece::SnareRimshot;
                                          })
                               : 0.0;
           },
            true } },
        // Linear: fewer hand-time strokes on a tick the kick or the snare already strikes.
        { "Linear",
          { [] (const Bar& b) {
               std::set<std::uint16_t> drums;
               for (const auto& e : b.groove)
                   if (e.piece == Piece::Kick || e.piece == Piece::Snare) drums.insert (e.tick);
               return countIf (b, [&] (const Event& e) { return isHandTime (e.piece) && drums.count (e.tick); });
           },
            false } },
    };
    return table;
}

// The library's players with no other way of playing: the silent one and the machine.
const std::set<std::string> kNoCharacterMoods = { "soundless", "grid" };

/** The percussion style a percussionist plays when none is chosen, else none. */
std::optional<PercussionStyleDef> starredPercussionStyle (const PersonaDef& pe)
{
    if (! pe.percussionist) return std::nullopt;
    static const auto all = loadAll<PercussionStyleDef> ("percussion", loadPercussionStyleXml);
    // The one it plays when none is chosen: the first by name of those that star it (as the plug-in).
    std::optional<PercussionStyleDef> home;
    for (const auto& [stem, s] : all)
        if (std::find (s.suggestedPersonas.begin(), s.suggestedPersonas.end(), pe.id) != s.suggestedPersonas.end()
            && (! home || s.displayName < home->displayName))
            home = s;
    return home;
}

double play (const StyleDef& st, const PersonaDef& pe, const std::string& mood, const Promise& pr)
{
    const auto percussion = starredPercussionStyle (pe);
    const SongStructure song ({ { SectionKind::Verse, 8, 1 },
                                { SectionKind::Chorus, 8, 1 },
                                { SectionKind::Verse, 8, 1 },
                                { SectionKind::Chorus, 8, 1 } });
    double n = 0;
    for (const float power : { 0.5f, 0.8f })
    {
        ComposeWorker w (st, pe, song, 1);
        w.setSongMood (mood);
        w.setPercussionStyle (percussion); // a percussionist plays the style that stars it
        ComposeParams params;
        params.power = power;
        const auto bars = w.composeBars (0, song.totalBars(), params);
        for (const auto& b : bars->bars) n += pr.count (b);
    }
    return n;
}
} // namespace

TEST_CASE ("shipped library: every drummer and percussionist has a song mood of its own", "[rt][mood][assets]")
{
    for (const auto& [stem, pe] : loadAll<PersonaDef> ("personas", loadPersonaXml))
    {
        if (kNoCharacterMoods.count (stem)) continue;
        INFO (stem);
        const auto songMoods =
            std::count_if (pe.moods.begin(), pe.moods.end(), [] (const Mood& m) { return ! m.section; });
        CHECK (songMoods >= 1);
        CHECK (songMoods <= 7);
    }
}

TEST_CASE ("shipped library: every song mood keeps the promise its name makes", "[rt][mood][assets]")
{
    const auto styles = loadAll<StyleDef> ("styles", loadStyleXml);
    for (const auto& [stem, pe] : loadAll<PersonaDef> ("personas", loadPersonaXml))
        for (const auto& m : pe.moods)
        {
            if (m.section) continue;
            INFO (stem << ": " << m.name);
            const auto it = promises().find (m.name);
            REQUIRE (it != promises().end()); // a shipped mood names one of the promises above
            double normal = 0, mooded = 0;
            for (const auto& [sStem, st] : styles)
            {
                normal += play (st, pe, "", it->second);
                mooded += play (st, pe, m.id, it->second);
            }
            INFO ("normal " << normal << ", with the mood " << mooded);
            // Heard, not a rounding: at least a tenth more (or less), or something from nothing.
            if (it->second.up)
                CHECK (mooded >= std::max (normal * 1.1, normal + 8.0));
            else
                CHECK (mooded <= normal * 0.9);
        }
}

TEST_CASE ("Ravik plays the Carnatic talas: the thoppi opens every anga, a mora as the fill",
           "[rt][percussion][mridangam]")
{
    const auto personas = loadAll<PersonaDef> ("personas", loadPersonaXml);
    const auto& ravik = personas.at ("ravik");
    const auto all = loadAll<PercussionStyleDef> ("percussion", loadPercussionStyleXml);
    const auto& talas = all.at ("talas_carnatic");
    CHECK (talas.family == "South Indian");
    CHECK (std::find (talas.suggestedPersonas.begin(), talas.suggestedPersonas.end(), ravik.id)
           != talas.suggestedPersonas.end());
    CHECK (starredPercussionStyle (ravik)->displayName == "Tabla Thekas"); // still his default
    const auto style = loadAll<StyleDef> ("styles", loadStyleXml).at ("basic_rock");
    const auto thoppiAt = [] (const Bar& b, std::uint16_t tick) {
        return std::any_of (b.groove.begin(), b.groove.end(),
                            [&] (const Event& e) { return e.piece == Piece::HandDrum2Bass && e.tick == tick; });
    };
    // Each tala in the meter that carries it, a sixteenth a tick: where its angas begin.
    const struct
    {
        const char* name;
        std::uint8_t num, den;
        std::vector<std::uint16_t> angas;
    } cases[] = { { "adi (4 + 2 + 2)", 4, 4, { 0, 8, 12 } },
                  { "rupaka (2 + 4)", 3, 4, { 0, 4 } },
                  { "misra chapu (3 + 2 + 2)", 7, 8, { 0, 6, 10 } },
                  { "khanda chapu (2 + 3)", 5, 8, { 0, 4 } } };
    for (const auto& c : cases)
    {
        INFO (c.name);
        const SongStructure song ({ { SectionKind::Verse, 4, 1 } });
        ComposeWorker w (style, ravik, song, 1);
        w.setPercussionStyle (talas);
        ComposeParams params;
        params.power = 0.7f;
        params.sigNum = c.num;
        params.sigDen = c.den;
        const auto bars = w.composeBars (0, song.totalBars(), params);
        for (std::size_t b = 0; b < 3; ++b)
            for (const auto t : c.angas)
            {
                INFO ("bar " << b << ", tick " << t);
                CHECK (thoppiAt (bars->bars[b], t));
            }
        CHECK (bars->bars[3].isFill); // the mora: three times the same phrase
        int tham = 0;
        for (const std::uint16_t t : { 1, 6, 11 }) tham += thoppiAt (bars->bars[3], t) ? 1 : 0;
        if (c.num == 4) CHECK (tham == 3);
    }
}

TEST_CASE ("Ravik's teental goes to two, three and four times its speed, each on a grid that holds it",
           "[rt][percussion][tabla]")
{
    const auto personas = loadAll<PersonaDef> ("personas", loadPersonaXml);
    const auto& ravik = personas.at ("ravik");
    const auto tabla = starredPercussionStyle (ravik);
    REQUIRE (tabla.has_value());
    // The bols a bar strikes (its distinct ticks): the teental 4, the dugun 8, the tigun 12, the chaugun 16.
    const auto speeds = [&] (const char* drumStyle) {
        const auto style = loadAll<StyleDef> ("styles", loadStyleXml).at (drumStyle);
        const SongStructure song ({ { SectionKind::Verse, 64, 1 } });
        ComposeWorker w (style, ravik, song, 1);
        w.setSongMood ("v2tq7nmc"); // Teental
        w.setPercussionStyle (tabla);
        ComposeParams params;
        params.power = 0.7f;
        const auto bars = w.composeBars (0, song.totalBars(), params);
        std::set<std::size_t> out;
        for (const auto& b : bars->bars)
        {
            if (b.isFill) continue; // a tihai
            std::set<std::uint16_t> ticks;
            for (const auto& e : b.groove) ticks.insert (e.tick);
            out.insert (ticks.size());
        }
        return out;
    };
    const auto binary = speeds ("basic_rock");
    CHECK (binary.count (8) == 1);  // dugun
    CHECK (binary.count (16) == 1); // chaugun
    CHECK (binary.count (12) == 0); // no tigun on sixteenths
    const auto ternary = speeds ("blues_shuffle");
    CHECK (ternary.count (12) == 1); // tigun
    CHECK (ternary.count (16) == 0); // no chaugun on triplet eighths
}

TEST_CASE ("a part plays its own percussion style, the others the song's", "[rt][percussion][parts]")
{
    const auto personas = loadAll<PersonaDef> ("personas", loadPersonaXml);
    const auto& ravik = personas.at ("ravik");
    const auto style = loadAll<StyleDef> ("styles", loadStyleXml).at ("basic_rock");
    const auto percussion = loadAll<PercussionStyleDef> ("percussion", loadPercussionStyleXml);
    const auto& tabla = percussion.at ("tabla_thekas");
    const auto& son = percussion.at ("afro_cuban_son");
    SongStructure song ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 } });
    song.at (1)->percussionStyleOverride = son.id;
    ComposeWorker w (style, ravik, song, 1);
    w.setPercussionStyle (tabla); // the song's
    w.setOverrides ({}, {}, { { son.id, son } });
    ComposeParams params;
    params.power = 0.7f;
    const auto bars = w.composeBars (0, song.totalBars(), params);
    const auto plays = [] (const Bar& b, Piece p) {
        return std::any_of (b.groove.begin(), b.groove.end(), [p] (const Event& e) { return e.piece == p; });
    };
    for (std::size_t b = 0; b < 3; ++b) // the verse's grooves: the tabla
    {
        INFO ("bar " << b);
        CHECK (plays (bars->bars[b], Piece::HandDrum1Bass));
        CHECK_FALSE (plays (bars->bars[b], Piece::Claves));
    }
    for (std::size_t b = 4; b < 7; ++b) // the chorus's: the son
    {
        INFO ("bar " << b);
        CHECK_FALSE (plays (bars->bars[b], Piece::HandDrum1Bass));
        CHECK ((plays (bars->bars[b], Piece::Claves) || plays (bars->bars[b], Piece::CongaHigh)));
    }
}

TEST_CASE ("Ravik plays the thekas: keherwa in 4/4, the teental over four bars, tihai fills", "[rt][percussion][tabla]")
{
    const auto personas = loadAll<PersonaDef> ("personas", loadPersonaXml);
    const auto& ravik = personas.at ("ravik");
    const auto style = loadAll<StyleDef> ("styles", loadStyleXml).at ("basic_rock");
    const auto tabla = starredPercussionStyle (ravik);
    REQUIRE (tabla.has_value());
    CHECK (tabla->displayName == "Tabla Thekas");
    const auto bayanAt = [] (const Bar& b, std::uint16_t tick) {
        return std::any_of (b.groove.begin(), b.groove.end(),
                            [&] (const Event& e) { return e.piece == Piece::HandDrum2Bass && e.tick == tick; });
    };
    const auto play = [&] (const std::string& mood) {
        const SongStructure song ({ { SectionKind::Verse, 32, 1 } }); // eight teental cycles
        ComposeWorker w (style, ravik, song, 1);
        w.setSongMood (mood);
        w.setPercussionStyle (tabla);
        ComposeParams params;
        params.power = 0.7f;
        return w.composeBars (0, song.totalBars(), params);
    };
    // Keherwa: the sam is a Dha (dayan and bayan together on beat 1).
    const auto keherwa = play ("");
    for (std::size_t b = 0; b < 4; ++b)
    {
        INFO ("bar " << b);
        CHECK (bayanAt (keherwa->bars[b], 0));
    }
    // Teental over 4 bars of 4/4, a bol a beat: the 3rd bar is the khali (Dha Tin Tin Ta), the
    // bayan only on its first beat. Read on bars at the theka's own speed (four bols; the others
    // are its layakari, tested below).
    const auto teental = play ("v2tq7nmc");
    const auto atOwnSpeed = [] (const Bar& b) {
        std::set<std::uint16_t> ticks;
        for (const auto& e : b.groove) ticks.insert (e.tick);
        return ! b.isFill && ticks.size() == 4;
    };
    const std::uint16_t beat = barTicks (style) / 4;
    int khalis = 0, second = 0;
    for (std::size_t b = 0; b + 1 < teental->bars.size(); ++b)
    {
        const auto& bar = teental->bars[b];
        if (! atOwnSpeed (bar)) continue;
        INFO ("bar " << b);
        if (b % 4 == 2)
        {
            ++khalis;
            CHECK (bayanAt (bar, 0));
            CHECK_FALSE (bayanAt (bar, beat));
            CHECK_FALSE (bayanAt (bar, 2 * beat));
        }
        if (b % 4 == 1)
        {
            ++second;
            CHECK (bayanAt (bar, beat)); // the 2nd bar: Dha Dhin Dhin Dha
        }
    }
    CHECK (khalis > 0);
    CHECK (second > 0);
    // The last bar's fill is a tihai: three Dha, five sixteenths apart.
    const auto& last = keherwa->bars.back();
    REQUIRE (last.isFill);
    int dha = 0;
    for (const std::uint16_t t : { 1, 6, 11 })
        dha += bayanAt (last, (std::uint16_t) (t * barTicks (style) / 16)) ? 1 : 0;
    CHECK (dha == 3);
}
