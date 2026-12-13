// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Song shapes: the parts of a song (kind, bars, repeats) with its style and drummer, kept as a
// small XML file, from which the song wizard builds a song.

#include "dp_model/song_shape.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

using namespace dp;

namespace
{
SongShape prog()
{
    SongShape s;
    s.id = "p7q2m4x9";
    s.name = "Prog epic, live version";
    s.style = "prog7_4id";
    s.drummer = "7x5b7bf7";
    s.parts = { { SectionKind::Intro, 4, 1 },    { SectionKind::Verse, 8, 1 },  { SectionKind::Chorus, 8, 1 },
                { SectionKind::Verse, 8, 1 },    { SectionKind::Chorus, 8, 2 }, { SectionKind::Interlude, 4, 1 },
                { SectionKind::StopTime, 1, 1 }, { SectionKind::Outro, 4, 1 } };
    return s;
}
} // namespace

TEST_CASE ("a song shape reads and writes its parts, its style and its drummer", "[shape]")
{
    const auto s = prog();
    const auto r = loadSongShapeXml (songShapeToXml (s));
    REQUIRE (std::holds_alternative<SongShape> (r));
    const auto& back = std::get<SongShape> (r);
    CHECK (back.id == s.id);
    CHECK (back.name == s.name);
    CHECK (back.style == s.style);
    CHECK (back.drummer == s.drummer);
    CHECK (back.parts == s.parts);

    // Style and drummer are optional: a shape without them keeps the song's.
    auto bare = s;
    bare.style.clear();
    bare.drummer.clear();
    const auto r2 = loadSongShapeXml (songShapeToXml (bare));
    REQUIRE (std::holds_alternative<SongShape> (r2));
    CHECK (std::get<SongShape> (r2).style.empty());

    // A part kind no song has, a length out of range, no id: refused.
    for (const char* bad :
         { R"(<SongShape schemaVersion="1" id="a" name="A"><Part kind="Solo" bars="4" reps="1"/></SongShape>)",
           R"(<SongShape schemaVersion="1" id="a" name="A"><Part kind="Verse" bars="0" reps="1"/></SongShape>)",
           R"(<SongShape schemaVersion="1" id="a" name="A"><Part kind="Verse" bars="4" reps="99"/></SongShape>)",
           R"(<SongShape schemaVersion="1" name="A"><Part kind="Verse" bars="4" reps="1"/></SongShape>)",
           R"(<SongShape schemaVersion="9" id="a" name="A"/>)" })
    {
        INFO (bad);
        CHECK (std::holds_alternative<LoadError> (loadSongShapeXml (bad)));
    }
}

TEST_CASE ("a song built from a shape: each part with its kind's values, linked as the user chose", "[shape]")
{
    const auto s = prog();
    const auto linked = structureFromShape (s, ShapeLinks::SameSettings);
    REQUIRE (linked.size() == s.parts.size());
    for (std::size_t i = 0; i < s.parts.size(); ++i)
    {
        INFO (i);
        CHECK (linked.at (i)->kind == s.parts[i].kind);
        CHECK (linked.at (i)->bars == s.parts[i].bars);
        CHECK (linked.at (i)->reps == s.parts[i].reps);
    }
    CHECK (linked.at (5)->halfTime); // an Interlude starts in half time
    CHECK (linked.at (3)->linkedTo == 1); // the second Verse follows the first
    CHECK (linked.at (4)->linkedTo == 2);
    CHECK_FALSE (linked.at (3)->sameNotes);

    const auto copies = structureFromShape (s, ShapeLinks::SameNotes);
    CHECK (copies.at (3)->linkedTo == 1);
    CHECK (copies.at (3)->sameNotes);

    const auto alone = structureFromShape (s, ShapeLinks::Independent);
    for (const auto& p : alone.parts()) CHECK (p.linkedTo == -1);

    // The total, as the wizard shows it.
    CHECK (shapeBars (s) == 4 + 8 + 8 + 8 + 16 + 4 + 1 + 4);
}

TEST_CASE ("the shape of a song: its parts as they are, for Start from the current song", "[shape]")
{
    const auto song = structureFromShape (prog(), ShapeLinks::SameSettings);
    const auto again = shapeOf (song);
    CHECK (again.parts == prog().parts);
}

TEST_CASE ("the shapes picked last and starred are kept on this computer", "[shape]")
{
    ShapePicks p;
    p.lastUsed = "p7q2m4x9";
    p.starred = { "a1b2c3d4", "e5f6g7h8" };
    const auto back = loadShapePicksXml (shapePicksToXml (p));
    REQUIRE (back.has_value());
    CHECK (back->lastUsed == p.lastUsed);
    CHECK (back->starred == p.starred);
    CHECK_FALSE (loadShapePicksXml ("<Other/>").has_value());
}

TEST_CASE ("every shipped song shape loads, has its own id, and names only shipped styles and drummers",
           "[shape][shipped]")
{
    namespace fs = std::filesystem;
#ifdef DP_ASSETS_XML_DIR
    const fs::path root = DP_ASSETS_XML_DIR;
#else
    const fs::path root = "assets-xml";
#endif
    const auto slurp = [] (const fs::path& f) {
        std::ifstream in (f);
        std::ostringstream s;
        s << in.rdbuf();
        return s.str();
    };
    const auto idsIn = [&] (const char* dir) {
        std::set<std::string> ids;
        for (const auto& e : fs::directory_iterator (root / dir))
        {
            const auto text = slurp (e.path());
            const auto at = text.find (" id=\"");
            if (at != std::string::npos) ids.insert (text.substr (at + 5, text.find ('"', at + 5) - at - 5));
        }
        return ids;
    };
    const auto styles = idsIn ("styles"), drummers = idsIn ("personas");
    std::set<std::string> ids, names;
    int count = 0;
    for (const auto& e : fs::directory_iterator (root / "shapes"))
    {
        INFO (e.path().filename().string());
        const auto r = loadSongShapeXml (slurp (e.path()));
        REQUIRE (std::holds_alternative<SongShape> (r));
        const auto& s = std::get<SongShape> (r);
        CHECK (ids.insert (s.id).second);
        CHECK (names.insert (s.name).second);
        if (! s.style.empty()) CHECK (styles.count (s.style) == 1);
        if (! s.drummer.empty()) CHECK (drummers.count (s.drummer) == 1);
        ++count;
    }
    CHECK (count == 8); // Pop, Rock, Jazz, Twelve-bar blues, Ballad, Build-up, Progressive epic, Empty
    CHECK (names.count ("Empty") == 1);
}
