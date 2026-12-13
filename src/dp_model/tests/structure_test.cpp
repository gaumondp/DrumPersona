// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "dp_model/song_structure.hpp"

using namespace dp;

TEST_CASE ("SongStructure maps bars to parts, counting reps", "[structure]")
{
    SongStructure s ({
        { SectionKind::Intro, 2, 1 },   // bars 0..1
        { SectionKind::Verse, 4, 2 },   // bars 2..9 (4 bars x 2 reps)
        { SectionKind::Chorus, 4, 1 },   // bars 10..13
    });
    REQUIRE (s.totalBars() == 2 + 8 + 4);
    REQUIRE (s.sectionAt (0) == SectionKind::Intro);
    REQUIRE (s.sectionAt (1) == SectionKind::Intro);
    REQUIRE (s.sectionAt (2) == SectionKind::Verse);
    REQUIRE (s.sectionAt (9) == SectionKind::Verse);
    REQUIRE (s.sectionAt (10) == SectionKind::Chorus);
    REQUIRE (s.sectionAt (13) == SectionKind::Chorus);
    // Loops past the end.
    REQUIRE (s.sectionAt (14) == SectionKind::Intro);
    REQUIRE (*s.partAt (14) == 0);
    REQUIRE (*s.partAt (16) == 1);
    // ...but partAtNoLoop stops at the end (the song does not restart).
    REQUIRE (s.partAtNoLoop (13).has_value());        // last bar still plays
    REQUIRE (! s.partAtNoLoop (14).has_value());       // past the end -> silence
    REQUIRE (! s.partAtNoLoop (999).has_value());
}

TEST_CASE ("fillKindAt follows part boundaries", "[structure]")
{
    using FA = SongStructure::FillAt;
    // Intro 2 bars, Verse 4 bars x1 -> bars 0..1 Intro, 2..5 Verse.
    SongStructure s ({ { SectionKind::Intro, 2, 1 }, { SectionKind::Verse, 4, 1 } });
    REQUIRE (s.fillKindAt (0, 1) == FA::None);
    REQUIRE (s.fillKindAt (1, 1) == FA::Transition);  // last bar of Intro
    REQUIRE (s.fillKindAt (5, 1) == FA::Transition);  // last bar of Verse
    REQUIRE (s.fillKindAt (2, 1) == FA::None);        // first Verse bar
    // 4-bar phrase end inside a longer part -> Repetition; last bar -> Transition.
    SongStructure one ({ { SectionKind::Verse, 8, 1 } });
    REQUIRE (one.fillKindAt (3, 1) == FA::Repetition);
    REQUIRE (one.fillKindAt (7, 1) == FA::Transition);
    // Multi-bar fill (len 2): the last 2 bars are Transition.
    REQUIRE (one.fillKindAt (6, 2) == FA::Transition);
    REQUIRE (one.fillKindAt (5, 2) == FA::None);
}

TEST_CASE ("an empty structure has no parts and Generic section", "[structure]")
{
    SongStructure s;
    REQUIRE (s.empty());
    REQUIRE (s.totalBars() == 0);
    REQUIRE (! s.partAt (0).has_value());
    REQUIRE (s.sectionAt (5) == SectionKind::Generic);
}

TEST_CASE ("structure serialize/parse round-trips, overrides included", "[structure]")
{
    std::vector<Part> parts{
        { SectionKind::Intro, 2, 1, "", "" },
        { SectionKind::Verse, 4, 2, "afrobeat", "" },
        { SectionKind::Chorus, 8, 1, "", "elvin" },
    };
    SongStructure s (parts);
    const std::string text = serializeStructure (s);
    SongStructure back = parseStructure (text);

    REQUIRE (back.size() == 3);
    REQUIRE (back.at (0)->kind == SectionKind::Intro);
    REQUIRE (back.at (1)->kind == SectionKind::Verse);
    REQUIRE (back.at (1)->bars == 4);
    REQUIRE (back.at (1)->reps == 2);
    REQUIRE (back.at (1)->styleOverride == "afrobeat");
    REQUIRE (back.at (1)->personaOverride.empty());
    REQUIRE (back.at (2)->personaOverride == "elvin");
    REQUIRE (serializeStructure (back) == text); // stable
}

TEST_CASE ("a part kind brings its starting values, and takes back only the ones still untouched", "[structure][kinds]")
{
    Part p;
    p.kind = SectionKind::Verse;
    p.bars = 4;
    retypePart (p, SectionKind::Interlude); // half time, a little softer
    CHECK (p.kind == SectionKind::Interlude);
    CHECK (p.halfTime);
    CHECK (p.powerOffset == Catch::Approx (-0.10f));
    CHECK (p.bars == 4);
    retypePart (p, SectionKind::Verse); // its values go with it
    CHECK_FALSE (p.halfTime);
    CHECK (p.powerOffset == 0.0f);

    retypePart (p, SectionKind::Breakdown); // the stripped-down section
    CHECK (p.powerOffset == Catch::Approx (-0.15f));
    CHECK_FALSE (p.halfTime);
    p.powerOffset = 0.2f; // the user's own value stays
    retypePart (p, SectionKind::Chorus);
    CHECK (p.powerOffset == Catch::Approx (0.2f));

    p.halfTime = true; // a verse the user set in half time keeps it as an interlude
    retypePart (p, SectionKind::Interlude);
    CHECK (p.halfTime);
    CHECK (p.powerOffset == Catch::Approx (0.2f));

    Part q;
    q.kind = SectionKind::Verse;
    q.bars = 4;
    retypePart (q, SectionKind::Transition); // a short passage
    CHECK (q.bars == 2);
    retypePart (q, SectionKind::StopTime);
    CHECK (q.bars == 1);
    retypePart (q, SectionKind::Chorus);
    CHECK (q.bars == 4);
    q.bars = 8; // the user's length stays
    retypePart (q, SectionKind::Transition);
    CHECK (q.bars == 8);

    // Kept through a save, by name.
    std::vector<Part> parts (3);
    parts[0].kind = SectionKind::Interlude;
    parts[1].kind = SectionKind::Transition;
    parts[2].kind = SectionKind::StopTime;
    const auto back = parseStructure (serializeStructure (SongStructure (parts)));
    REQUIRE (back.parts().size() == 3);
    CHECK (back.parts()[0].kind == SectionKind::Interlude);
    CHECK (back.parts()[1].kind == SectionKind::Transition);
    CHECK (back.parts()[2].kind == SectionKind::StopTime);
}

TEST_CASE ("a same-notes copy plays its head's bars; a plain linked part plays its own", "[structure][links]")
{
    std::vector<Part> parts (4);
    parts[0].kind = SectionKind::Chorus;
    parts[0].bars = 4;
    parts[1].kind = SectionKind::Verse;
    parts[1].bars = 4;
    parts[2].kind = SectionKind::Chorus; // same settings, its own notes
    parts[2].bars = 4;
    parts[2].linkedTo = 0;
    parts[3].kind = SectionKind::Chorus; // same notes, twice as long: the head's 4 bars twice
    parts[3].bars = 8;
    parts[3].linkedTo = 0;
    parts[3].sameNotes = true;
    const SongStructure s (parts);
    for (std::uint64_t b = 0; b < 4; ++b)
    {
        INFO ("bar " << b);
        CHECK (s.seedKey (8 + b) != s.seedKey (b));     // part 2: its own
        CHECK (s.seedKey (12 + b) == s.seedKey (b));    // part 3: the head's
        CHECK (s.seedKey (16 + b) == s.seedKey (b));    // ...looped past the head's length
    }
    // A same-notes flag on an unlinked part changes nothing.
    auto alone = parts;
    alone[3].linkedTo = -1;
    CHECK (SongStructure (alone).seedKey (12) != SongStructure (alone).seedKey (0));

    // Kept through a save.
    const auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts().size() == 4);
    CHECK (back.parts()[3].sameNotes);
    CHECK_FALSE (back.parts()[2].sameNotes);
}

TEST_CASE ("a part keeps its last ten takes, each with the time it was made", "[structure][takes]")
{
    std::vector<Part> parts (3);
    for (auto& p : parts)
    {
        p.kind = SectionKind::Chorus;
        p.bars = 4;
    }
    parts[2].linkedTo = 0;
    parts[2].sameNotes = true; // a copy: it follows its head's takes
    SongStructure s (parts);
    const auto keys = [&s] (std::uint64_t from) {
        std::vector<std::uint64_t> k;
        for (std::uint64_t b = from; b < from + 4; ++b) k.push_back (s.seedKey (b));
        return k;
    };
    const auto first = keys (0), other = keys (4);
    CHECK (keys (8) == first);
    // A part that never took a new take lists its first one, with no time.
    CHECK (takesOf (*s.at (0)) == std::vector<Take>{ { 0, 0 } });

    newTake (*s.at (0), 1000);
    CHECK (keys (0) != first);     // other notes
    CHECK (keys (4) == other);     // the other parts keep theirs
    CHECK (keys (8) == keys (0));  // the copy follows its head
    const auto second = keys (0);
    CHECK (takesOf (*s.at (0)) == std::vector<Take>{ { 0, 0 }, { 1, 1000 } });

    chooseTake (*s.at (0), 0); // back to the first, the second stays listed
    CHECK (keys (0) == first);
    CHECK (takesOf (*s.at (0)).size() == 2);
    chooseTake (*s.at (0), 1);
    CHECK (keys (0) == second);
    chooseTake (*s.at (0), 7); // not one of its takes: nothing changes
    CHECK (keys (0) == second);

    // Ten at most: the oldest goes, never the one playing.
    for (int k = 0; k < 12; ++k) newTake (*s.at (0), 2000 + k);
    const auto list = takesOf (*s.at (0));
    REQUIRE (list.size() == kMaxTakes);
    CHECK (list.back().made == 2011);
    CHECK (list.back().take == s.at (0)->take);
    chooseTake (*s.at (0), list.front().take);
    newTake (*s.at (0), 3000); // the playing one (the oldest) stays; the next oldest goes
    const auto after = takesOf (*s.at (0));
    REQUIRE (after.size() == kMaxTakes);
    CHECK (std::any_of (after.begin(), after.end(), [&] (const Take& t) { return t.take == list.front().take; }));
    CHECK (std::none_of (after.begin(), after.end(), [&] (const Take& t) { return t.take == list[1].take; }));
    // Every take is a new one: never a number it had before.
    CHECK (std::none_of (after.begin(), after.end() - 1, [&] (const Take& t) { return t.take == after.back().take; }));

    // Kept through a save.
    const auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts().size() == 3);
    CHECK (back.parts()[0].take == s.at (0)->take);
    CHECK (takesOf (back.parts()[0]) == after);
}

TEST_CASE ("link groups: their letters, the parts a part may follow, and a head that changes kind",
           "[structure][links]")
{
    std::vector<Part> parts (6);
    const SectionKind kinds[] = { SectionKind::Verse,  SectionKind::Chorus, SectionKind::Verse,
                                  SectionKind::Chorus, SectionKind::Bridge, SectionKind::Chorus };
    for (std::size_t i = 0; i < parts.size(); ++i) parts[i].kind = kinds[i];
    parts[2].linkedTo = 0; // group A: parts 0 and 2
    parts[3].linkedTo = 1; // group B: parts 1, 3 and 5
    parts[5].linkedTo = 3;
    parts[1].halfTime = true; // the group's setting, on its head
    SongStructure s (parts);

    // Only groups with a follower get a letter, in the order their heads come.
    CHECK (s.linkGroups() == std::vector<int>{ 0, 1, 0, 1, -1, 1 });

    // A part may follow an earlier part of its own kind, nothing else.
    CHECK (s.linkTargets (5) == std::vector<std::size_t>{ 1, 3 });
    CHECK (s.linkTargets (2) == std::vector<std::size_t>{ 0 });
    CHECK (s.linkTargets (4).empty());
    CHECK (s.linkTargets (0).empty());

    // Part 1 becomes a Bridge: its followers leave its group, keep what they played, and join
    // the first earlier part of their own kind (none here: part 3 leads, part 5 follows it).
    s.at (1)->kind = SectionKind::Bridge;
    s.releaseFollowers (1);
    CHECK (s.at (3)->linkedTo == -1);
    CHECK (s.at (3)->halfTime);
    CHECK (s.at (5)->linkedTo == 3);
    CHECK (s.groupHead (5) == 3);
}

TEST_CASE ("parseStructure tolerates legacy 3-field parts and junk", "[structure]")
{
    // Legacy (no override fields) must still parse.
    auto legacy = parseStructure ("Intro:2:1;Verse:4:2");
    REQUIRE (legacy.size() == 2);
    REQUIRE (legacy.at (1)->bars == 4);
    REQUIRE (legacy.at (0)->styleOverride.empty());

    // Malformed entries are skipped, valid ones kept.
    auto mixed = parseStructure ("Intro:2:1;garbage;Nope:x:y;Chorus:4:1");
    REQUIRE (mixed.size() == 2);
    REQUIRE (mixed.at (0)->kind == SectionKind::Intro);
    REQUIRE (mixed.at (1)->kind == SectionKind::Chorus);

    REQUIRE (parseStructure ("").empty());
}

TEST_CASE ("per-part fillOverride round-trips through serialize/parse", "[structure]")
{
    SongStructure s ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 } });
    FillDials ov;
    ov.kickDoubles = 0.8f;
    ov.early = 0.5f;
    ov.fillType = FillType::BuildTomKick;
    ov.stopMode = StopMode::LastTwoBeats;
    ov.hihatFoot = HihatFoot::Eighth;
    ov.noGroove = true;
    ov.tomDirection = TomDirection::Up;
    ov.endCrash = 0.25f;
    ov.lengthBeats = 2;
    ov.powerProfile = FillPowerProfile::Accented;
    s.at (1)->fillOverride = ov;

    auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.size() == 2);
    REQUIRE (! back.at (0)->fillOverride);              // part 0 has none
    REQUIRE (back.at (1)->fillOverride.has_value());
    const FillDials& r = *back.at (1)->fillOverride;
    REQUIRE (r.kickDoubles == 0.8f);
    REQUIRE (r.early == 0.5f);
    REQUIRE (r.fillType == FillType::BuildTomKick);
    REQUIRE (r.stopMode == StopMode::LastTwoBeats);
    REQUIRE (r.hihatFoot == HihatFoot::Eighth);
    REQUIRE (r.noGroove == true);
    REQUIRE (r.tomDirection == TomDirection::Up);
    REQUIRE (r.endCrash == 0.25f);
    REQUIRE (r.powerProfile == FillPowerProfile::Accented);
    REQUIRE (r.lengthBeats == 2);

    // Stable: a second round-trip yields identical text.
    REQUIRE (serializeStructure (back) == serializeStructure (s));

    // A 10-field part (kind..TF, no fill/pocket columns) still parses with none.
    auto legacy = parseStructure ("Verse:4:1::::-1::-1:0:0");
    REQUIRE (legacy.size() == 1);
    REQUIRE (! legacy.at (0)->fillOverride);
}

TEST_CASE ("resolveFillDials follows drummer -> part override -> linked head", "[structure]")
{
    FillDials drummer;            // the drummer's defaults
    drummer.shuffle = 0.3f;
    drummer.kickDoubles = 0.0f;   // a Jazz drummer: never double-kicks

    SongStructure s ({
        { SectionKind::Verse, 4, 1 },   // 0: plain, inherits drummer
        { SectionKind::Chorus, 4, 1 },   // 1: has its own override
        { SectionKind::Chorus, 4, 1 },   // 2: linked to 1, no own override
        { SectionKind::Bridge, 4, 1 },   // 3: linked to 1 but has its own
    });
    FillDials chorusOv;
    chorusOv.kickDoubles = 0.8f;
    chorusOv.early = 0.5f;
    s.at (1)->fillOverride = chorusOv;
    s.at (2)->linkedTo = 1;                    // inherits the head's override
    s.at (3)->linkedTo = 1;
    FillDials bridgeOv;
    bridgeOv.chimes = 1.0f;
    s.at (3)->fillOverride = bridgeOv;          // own override wins over the link

    // Part 0: no override, not linked -> drummer defaults.
    REQUIRE (s.resolveFillDials (0, drummer).shuffle == 0.3f);
    REQUIRE (s.resolveFillDials (0, drummer).kickDoubles == 0.0f);

    // Part 1: its own override.
    REQUIRE (s.resolveFillDials (1, drummer).kickDoubles == 0.8f);

    // Part 2: linked to 1, no own override -> inherits 1's override.
    REQUIRE (s.resolveFillDials (2, drummer).kickDoubles == 0.8f);
    REQUIRE (s.resolveFillDials (2, drummer).early == 0.5f);

    // Part 3: linked to 1 but has its own -> its own wins.
    REQUIRE (s.resolveFillDials (3, drummer).chimes == 1.0f);
    REQUIRE (s.resolveFillDials (3, drummer).kickDoubles == 0.0f); // not 1's

    // Out of range -> drummer defaults.
    REQUIRE (s.resolveFillDials (99, drummer).shuffle == 0.3f);
}

TEST_CASE ("resolvePersonaOverride/resolveStyleOverride follow the link chain", "[structure]")
{
    // The bug: a linked part did not inherit the head's drummer/style override
    // (only fill & pocket did). A linked Verse must play the drummer tuned on
    // the part it is linked to.
    SongStructure s ({
        { SectionKind::Verse, 4, 1 },   // 0: head, has a drummer + style override
        { SectionKind::Verse, 4, 1 },   // 1: linked to 0, no own override
        { SectionKind::Verse, 4, 1 },   // 2: linked to 0 but names its own drummer
    });
    s.at (0)->personaOverride = "cleo";
    s.at (0)->styleOverride = "modern_funk";
    s.at (1)->linkedTo = 0;                 // inherits 0's drummer + style
    s.at (2)->linkedTo = 0;
    s.at (2)->personaOverride = "rex";      // own drummer wins over the link

    // Head: its own overrides.
    REQUIRE (s.resolvePersonaOverride (0) == "cleo");
    REQUIRE (s.resolveStyleOverride (0) == "modern_funk");
    // Linked, no own -> inherits the head's.
    REQUIRE (s.resolvePersonaOverride (1) == "cleo");
    REQUIRE (s.resolveStyleOverride (1) == "modern_funk");
    // Linked but names its own drummer -> own wins; style still inherited.
    REQUIRE (s.resolvePersonaOverride (2) == "rex");
    REQUIRE (s.resolveStyleOverride (2) == "modern_funk");
    // A plain unlinked part with nothing -> empty (use globals).
    SongStructure plain ({ { SectionKind::Intro, 2, 1 } });
    REQUIRE (plain.resolvePersonaOverride (0).empty());
}

TEST_CASE ("a part's percussion style follows its link and survives the song text", "[structure][percussion]")
{
    SongStructure s ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 }, { SectionKind::Verse, 4, 1 } });
    s.at (1)->percussionStyleOverride = "bmb7bell";
    s.at (2)->linkedTo = 1; // a linked part plays its head's percussion style
    CHECK (s.resolvePercussionStyleOverride (0).empty()); // the song's
    CHECK (s.resolvePercussionStyleOverride (1) == "bmb7bell");
    CHECK (s.resolvePercussionStyleOverride (2) == "bmb7bell");
    const auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.size() == 3);
    CHECK (back.parts()[1].percussionStyleOverride == "bmb7bell");
    CHECK (back.parts()[0].percussionStyleOverride.empty());
    // A song saved before it plays the song's percussion style everywhere.
    CHECK (parseStructure ("Verse:4:1").parts()[0].percussionStyleOverride.empty());
}

TEST_CASE ("a part's percussion layer survives the song text and follows its link", "[structure][layers]")
{
    SongStructure s ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 } });
    auto& perc = s.at (1)->percussion;
    perc.plays = false;
    perc.personaOverride = "rvk3tbla";
    perc.moodOverride = "teental";
    perc.powerOffset = -0.2f;
    perc.powerOffsetEnd = 0.1f;
    perc.pocketOverride = PartPocket{};
    perc.pocketOverride->pocketMs = 12.0f;
    perc.fillOverride = FillDials{};
    perc.fillOverride->densityScale = 0.25f;
    perc.accents = 1.5f;
    const auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.size() == 2);
    const auto& b = back.parts()[1].percussion;
    CHECK_FALSE (b.plays);
    CHECK (b.personaOverride == "rvk3tbla");
    CHECK (b.moodOverride == "teental");
    CHECK (b.powerOffset == Catch::Approx (-0.2f));
    REQUIRE (b.powerOffsetEnd);
    CHECK (*b.powerOffsetEnd == Catch::Approx (0.1f));
    REQUIRE (b.pocketOverride);
    CHECK (b.pocketOverride->pocketMs == Catch::Approx (12.0f));
    REQUIRE (b.fillOverride);
    CHECK (b.fillOverride->densityScale == Catch::Approx (0.25f));
    REQUIRE (b.accents);
    CHECK (*b.accents == Catch::Approx (1.5f));
    // A part saved without one plays its percussion with the song's settings.
    const auto plain = parseStructure ("Verse:4:1").parts()[0].percussion;
    CHECK (plain.plays);
    CHECK (plain.personaOverride.empty());
    CHECK_FALSE (plain.pocketOverride);
    // A linked part takes its head's percussion when it is unlinked (materializeFromGroup).
    SongStructure g ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Verse, 4, 1 } });
    g.at (0)->percussion.personaOverride = "rvk3tbla";
    g.at (1)->linkedTo = 0;
    g.materializeFromGroup (1);
    CHECK (g.parts()[1].percussion.personaOverride == "rvk3tbla");
}

TEST_CASE ("percussionView is the song as the percussion layer plays it", "[structure][layers]")
{
    SongStructure s ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 }, { SectionKind::Chorus, 4, 1 } });
    auto* verse = s.at (0);
    verse->styleOverride = "punk";            // the grid the percussion follows: kept
    verse->personaOverride = "rex";           // the drummer: replaced
    verse->moodOverride = "loud";
    verse->powerOffset = 0.2f;
    verse->ghostLayerOverride = GhostLayerElement{};
    verse->zoneHat = 0.5f;
    verse->secondKickSnare = true;
    verse->accents = 0.5f;
    verse->locked = true;
    verse->frozen.resize (4);
    verse->percussion.personaOverride = "rvk3tbla";
    verse->percussion.moodOverride = "teental";
    verse->percussion.powerOffset = -0.1f;
    verse->percussion.accents = 1.5f;
    s.at (1)->percussion.plays = false; // the chorus has no percussion...
    s.at (2)->linkedTo = 1;             // ...and its linked chorus neither

    const auto v = percussionView (s, true, "vt50bkqj");
    REQUIRE (v.size() == 3);
    const auto& p0 = v.parts()[0];
    CHECK (p0.styleOverride == "punk");
    CHECK (p0.personaOverride == "rvk3tbla");
    CHECK (p0.moodOverride == "teental");
    CHECK (p0.powerOffset == Catch::Approx (0.2f)); // linked: the drums' part power
    REQUIRE (p0.accents);
    CHECK (*p0.accents == Catch::Approx (1.5f));
    CHECK_FALSE (p0.ghostLayerOverride); // the drummer's habits do not reach the percussion
    CHECK_FALSE (p0.zoneHat);
    CHECK_FALSE (p0.secondKickSnare);
    CHECK_FALSE (p0.locked); // a lock freezes the drums only
    CHECK (p0.frozen.empty());
    CHECK (v.parts()[1].personaOverride == "vt50bkqj"); // Soundless
    CHECK (v.resolvePersonaOverride (2) == "vt50bkqj");

    const auto u = percussionView (s, false, "vt50bkqj");
    CHECK (u.parts()[0].powerOffset == Catch::Approx (-0.1f)); // unlinked: its own part power
    CHECK_FALSE (u.parts()[0].powerOffsetEnd);
}

TEST_CASE ("groupHead makes a linked group bidirectional", "[structure]")
{
    // B model: a linked group shares one state on the head. Editing ANY member
    // writes the head; reading any member resolves to the head. So editing the
    // SECOND part is the same as editing the first.
    SongStructure s ({
        { SectionKind::Verse, 4, 1 },   // 0: head
        { SectionKind::Verse, 4, 1 },   // 1: linked to 0
        { SectionKind::Verse, 4, 1 },   // 2: linked to 1 (chain -> 0)
    });
    s.at (1)->linkedTo = 0;
    s.at (2)->linkedTo = 1;
    REQUIRE (s.groupHead (0) == 0);
    REQUIRE (s.groupHead (1) == 0);
    REQUIRE (s.groupHead (2) == 0); // chain collapses to the top
    // Simulate "edit the second part": a setter writes groupHead(1) == 0.
    s.at (s.groupHead (1))->personaOverride = "cleo";
    // Every member now resolves to it, including the head and the third part.
    REQUIRE (s.resolvePersonaOverride (0) == "cleo");
    REQUIRE (s.resolvePersonaOverride (2) == "cleo");
}

TEST_CASE ("materializeFromGroup copies the shared state before unlinking", "[structure]")
{
    // Unlinking must KEEP what the part was playing (not fall back to globals).
    SongStructure s ({
        { SectionKind::Chorus, 4, 1 },   // 0: head, carries the group state
        { SectionKind::Chorus, 4, 1 },   // 1: linked child, own fields empty
    });
    s.at (1)->linkedTo = 0;
    s.at (0)->personaOverride = "cleo";
    s.at (0)->styleOverride = "modern_funk";
    s.at (0)->colorOverride = "#112233";
    s.at (0)->triggerNote = 42;
    s.at (0)->repetitionFill = 1;
    FillDials d;
    d.chimes = 1.0f;
    s.at (0)->fillOverride = d;

    // Child starts empty on its own row.
    REQUIRE (s.at (1)->personaOverride.empty());
    // Copy the group state onto the child, then it is independent.
    s.materializeFromGroup (1);
    REQUIRE (s.at (1)->personaOverride == "cleo");
    REQUIRE (s.at (1)->styleOverride == "modern_funk");
    REQUIRE (s.at (1)->colorOverride == "#112233");
    REQUIRE (s.at (1)->triggerNote == 42);
    REQUIRE (s.at (1)->repetitionFill == 1);
    REQUIRE (s.at (1)->fillOverride.has_value());
    REQUIRE (s.at (1)->fillOverride->chimes == 1.0f);
    // After unlinking it resolves to its OWN copy, not the head.
    s.at (1)->linkedTo = -1;
    REQUIRE (s.resolvePersonaOverride (1) == "cleo");
}

TEST_CASE ("autoLinkByKind links a part to the first earlier same-kind part", "[structure]")
{
    // The reported bug: add a part (defaults to Verse), then switch it to
    // Chorus -> it must join the existing Chorus group and inherit, not stay
    // orphaned. autoLinkByKind re-evaluates the link by kind.
    SongStructure s ({
        { SectionKind::Verse, 4, 1 },   // 0
        { SectionKind::Chorus, 4, 1 },   // 1: the only Chorus, tuned
        { SectionKind::Verse, 4, 1 },   // 2: freshly added Verse (auto-linked to 0)
    });
    s.at (1)->personaOverride = "cleo";
    s.at (1)->colorOverride = "3b82f6";
    REQUIRE (s.autoLinkByKind (2) == 0);   // as a Verse it links to 0
    // User switches part 2 to Chorus: it must relink to the Chorus (index 1).
    s.at (2)->kind = SectionKind::Chorus;
    REQUIRE (s.autoLinkByKind (2) == 1);
    REQUIRE (s.groupHead (2) == 1);
    REQUIRE (s.resolvePersonaOverride (2) == "cleo");  // now inherits the Chorus
    // No earlier same-kind part -> cleared.
    SongStructure solo ({ { SectionKind::Intro, 2, 1 } });
    REQUIRE (solo.autoLinkByKind (0) == -1);
}

TEST_CASE ("resolveFillDials is cycle-safe", "[structure]")
{
    SongStructure s ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 } });
    s.at (0)->linkedTo = 1;
    s.at (1)->linkedTo = 0; // a cycle, neither has an override
    FillDials d;
    d.ghosts = 0.2f;
    REQUIRE (s.resolveFillDials (0, d).ghosts == 0.2f); // terminates, returns defaults
}

TEST_CASE ("resolvePocket follows part override -> linked head, cycle-safe", "[structure]")
{
    SongStructure s ({
        { SectionKind::Verse, 4, 1 },   // 0: none -> inherit (nullopt)
        { SectionKind::Chorus, 4, 1 },   // 1: own override
        { SectionKind::Chorus, 4, 1 },   // 2: linked to 1, inherits its override
    });
    PartPocket pk;
    pk.pocketMs = -8.0f;
    pk.timingVary = 0.3f;
    pk.powerVary = 0.2f;
    s.at (1)->pocketOverride = pk;
    s.at (2)->linkedTo = 1;

    REQUIRE (! s.resolvePocket (0).has_value());            // inherits the drummer
    REQUIRE (s.resolvePocket (1).has_value());
    REQUIRE (s.resolvePocket (1)->pocketMs == -8.0f);
    REQUIRE (s.resolvePocket (2).has_value());              // inherits the head
    REQUIRE (s.resolvePocket (2)->timingVary == 0.3f);

    // Cycle: neither has an override -> nullopt, terminates.
    SongStructure c ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 } });
    c.at (0)->linkedTo = 1;
    c.at (1)->linkedTo = 0;
    REQUIRE (! c.resolvePocket (0).has_value());
}

TEST_CASE ("per-part pocketOverride round-trips through serialize/parse", "[structure]")
{
    SongStructure s ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 } });
    PartPocket pk;
    pk.pocketMs = 12.0f;
    pk.timingVary = 0.4f;
    pk.powerVary = 0.25f;
    pk.shuffle = 2;
    pk.shuffleDepth = 0.66f;
    s.at (1)->pocketOverride = pk;
    // also set a fill override on part 1 to prove the two fields coexist
    FillDials fd;
    fd.shuffle = 0.5f;
    s.at (0)->fillOverride = fd;

    auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.size() == 2);
    REQUIRE (! back.at (0)->pocketOverride);
    REQUIRE (back.at (0)->fillOverride.has_value());
    REQUIRE (back.at (1)->pocketOverride.has_value());
    REQUIRE (back.at (1)->pocketOverride->pocketMs == 12.0f);
    REQUIRE (back.at (1)->pocketOverride->timingVary == 0.4f);
    REQUIRE (back.at (1)->pocketOverride->powerVary == 0.25f);
    REQUIRE (back.at (1)->pocketOverride->shuffle == 2);
    REQUIRE (back.at (1)->pocketOverride->shuffleDepth == 0.66f);
    REQUIRE (serializeStructure (back) == serializeStructure (s)); // stable

    // A 10-field part (through RF/TF, no fill/pocket columns) still parses.
    auto legacy = parseStructure ("Verse:4:1::::-1::-1:0:0");
    REQUIRE (legacy.size() == 1);
    REQUIRE (! legacy.at (0)->pocketOverride);
    REQUIRE (! legacy.at (0)->fillOverride);
}

TEST_CASE ("linked part inherits the head's fill override (endCrash bug)", "[structure][fill]")
{
    using namespace dp;
    std::vector<Part> ps (4);
    ps[0].kind = SectionKind::Intro;
    ps[1].kind = SectionKind::Verse;   // head, has the override
    ps[2].kind = SectionKind::Chorus;
    ps[3].kind = SectionKind::Verse;   // linked to [1]
    ps[3].linkedTo = 1;
    FillDials headDials{};
    headDials.endCrash = 0.0f;
    ps[1].fillOverride = headDials;
    SongStructure s (ps);

    FillDials drummer{};
    drummer.endCrash = 0.30f; // what Tom would inherit
    REQUIRE (s.groupHead (3) == 1);
    auto r3 = s.resolveFillDials (3, drummer);
    REQUIRE (r3.endCrash == 0.0f);   // must inherit the head, NOT the drummer 0.30
}

TEST_CASE ("linked part inherits the head's snare-ghosts override (1b)", "[structure][persona-ov]")
{
    using namespace dp;
    std::vector<Part> ps (4);
    ps[0].kind = SectionKind::Intro;
    ps[1].kind = SectionKind::Chorus;  // head, has the override
    ps[2].kind = SectionKind::Verse;
    ps[3].kind = SectionKind::Chorus;  // linked to [1]
    ps[3].linkedTo = 1;
    GhostLayerElement sg;
    sg.density = 0.5f;
    sg.syncopation = 0.3f;
    ps[1].ghostLayerOverride = sg;
    SongStructure s (ps);

    REQUIRE (s.groupHead (3) == 1);
    // part [1] has its own; [3] inherits it through the link; [2] has none.
    auto r1 = s.resolveGhostLayerOverride (1);
    auto r3 = s.resolveGhostLayerOverride (3);
    auto r2 = s.resolveGhostLayerOverride (2);
    REQUIRE (r1.has_value());
    REQUIRE (r3.has_value());
    REQUIRE (r3->density == 0.5f);     // inherited from head [1]
    REQUIRE_FALSE (r2.has_value());    // unlinked, no override -> inherit drummer
}

TEST_CASE ("withPersonaOverrides injects a part's snare-ghosts into the persona", "[structure][persona-ov]")
{
    using namespace dp;
    // Base persona has NO GhostLayer; a part override should ADD one.
    PersonaDef base;
    base.id = "b";
    base.displayName = "B";
    std::vector<Part> ps (1);
    ps[0].kind = SectionKind::Verse;
    GhostLayerElement sg;
    sg.density = 0.6f;
    sg.syncopation = 0.2f;
    ps[0].ghostLayerOverride = sg;
    SongStructure s (ps);

    auto noOv = withPersonaOverrides (base, SongStructure (std::vector<Part> (1)), 0);
    auto withOv = withPersonaOverrides (base, s, 0);
    auto countGhosts = [] (const PersonaDef& p) {
        int n = 0;
        for (const auto& e : p.personality)
            if (std::holds_alternative<GhostLayerElement> (e.element)) ++n;
        return n;
    };
    REQUIRE (countGhosts (noOv) == 0);     // no override -> unchanged
    REQUIRE (countGhosts (withOv) == 1);   // override -> one ghosts element added

    // And REPLACE when the drummer already has one.
    PersonaDef hasGhosts;
    hasGhosts.id = "g";
    hasGhosts.displayName = "G";
    {
        GhostLayerElement g0;
        g0.density = 0.1f;
        Element e;
        e.element = g0;
        hasGhosts.personality.push_back (e);
    }
    auto replaced = withPersonaOverrides (hasGhosts, s, 0);
    REQUIRE (countGhosts (replaced) == 1); // still one, not two
    const GhostLayerElement* got = nullptr;
    for (const auto& e : replaced.personality)
        if (const auto* g = std::get_if<GhostLayerElement> (&e.element)) got = g;
    REQUIRE (got != nullptr);
    REQUIRE (got->density == 0.6f);        // the override's value, not 0.1
}

TEST_CASE ("per-part ghostLayerOverride round-trips through serialize/parse (1b palier 2)", "[structure][persona-ov]")
{
    using namespace dp;
    std::vector<Part> ps (2);
    ps[0].kind = SectionKind::Verse;
    ps[1].kind = SectionKind::Chorus;
    GhostLayerElement sg;
    sg.density = 0.42f;
    sg.syncopation = 0.33f;
    ps[1].ghostLayerOverride = sg;
    // part [0] intentionally has NO override (must stay nullopt after round-trip).
    SongStructure s (ps);

    auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts().size() == 2);
    REQUIRE_FALSE (back.parts()[0].ghostLayerOverride.has_value());
    REQUIRE (back.parts()[1].ghostLayerOverride.has_value());
    REQUIRE (back.parts()[1].ghostLayerOverride->density == Catch::Approx (0.42f));
    REQUIRE (back.parts()[1].ghostLayerOverride->syncopation == Catch::Approx (0.33f));

    // Legacy strings without field 12 must still parse (no override).
    auto legacy = parseStructure ("Verse:4:1:::-1::-1:0:0::");
    REQUIRE (legacy.parts().size() == 1);
    REQUIRE_FALSE (legacy.parts()[0].ghostLayerOverride.has_value());
}

TEST_CASE ("per-part tomPatternOverride: resolve, merge, round-trip (1b Habits)", "[structure][persona-ov]")
{
    using namespace dp;
    // Resolution through the link chain.
    std::vector<Part> ps (3);
    ps[0].kind = SectionKind::Verse;
    ps[1].kind = SectionKind::Chorus;   // head, has override
    ps[2].kind = SectionKind::Chorus;   // linked to [1]
    ps[2].linkedTo = 1;
    TomPatternElement tg;
    tg.roll = 0.4f;
    tg.amount = 0.6f;
    ps[1].tomPatternOverride = tg;
    SongStructure s (ps);
    REQUIRE (s.resolveTomPatternOverride (2).has_value());
    REQUIRE (s.resolveTomPatternOverride (2)->roll == 0.4f);
    REQUIRE_FALSE (s.resolveTomPatternOverride (0).has_value());

    // Merge: the override's roll/amount apply ONTO the drummer's TomPattern while
    // keeping its melodic pattern.
    PersonaDef pe;
    pe.id = "d";
    pe.displayName = "D";
    TomPatternElement drummerTg;
    drummerTg.pattern = { { 2, Piece::HighTom }, { 10, Piece::FloorTom } };
    drummerTg.roll = 0.1f;
    drummerTg.amount = 0.1f;
    {
        Element e;
        e.element = drummerTg;
        pe.personality.push_back (e);
    }
    auto merged = withPersonaOverrides (pe, s, 1);
    const TomPatternElement* got = nullptr;
    for (const auto& el : merged.personality)
        if (const auto* t = std::get_if<TomPatternElement> (&el.element)) got = t;
    REQUIRE (got != nullptr);
    REQUIRE (got->roll == 0.4f);            // override applied
    REQUIRE (got->amount == 0.6f);
    REQUIRE (got->pattern.size() == 2);     // drummer's melodic pattern kept

    // Round-trip through serialize/parse (field 13).
    auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts()[1].tomPatternOverride.has_value());
    REQUIRE (back.parts()[1].tomPatternOverride->roll == Catch::Approx (0.4f));
    REQUIRE_FALSE (back.parts()[0].tomPatternOverride.has_value());
}

TEST_CASE ("per-part Zone (hi-hat bias) builds the right mask + round-trips (1b Habits)", "[structure][persona-ov]")
{
    using namespace dp;
    std::vector<Part> ps (2);
    ps[0].kind = SectionKind::Verse;
    ps[1].kind = SectionKind::Chorus;
    ps[1].zoneHat = -0.5f;   // pull hats to the FRONT: drop the last half
    SongStructure s (ps);

    REQUIRE (s.resolveZoneHat (1).has_value());
    REQUIRE_FALSE (s.resolveZoneHat (0).has_value());

    // A drummer with no Bias; the Zone override adds one on ClosedHat.
    PersonaDef pe;
    pe.id = "d";
    pe.displayName = "D";
    auto merged = withPersonaOverrides (pe, s, 1);
    const BiasElement* b = nullptr;
    for (const auto& el : merged.personality)
        if (const auto* x = std::get_if<BiasElement> (&el.element)) b = x;
    REQUIRE (b != nullptr);
    REQUIRE (b->piece == Piece::ClosedHat);
    REQUIRE (b->allowedTicks.size() == 16);
    REQUIRE (b->allowedTicks[0] == true);    // front kept
    REQUIRE (b->allowedTicks[7] == true);    // first half kept
    REQUIRE (b->allowedTicks[8] == false);   // last half dropped (-0.5 -> drop 8)
    REQUIRE (b->allowedTicks[15] == false);

    // Positive drops the FRONT instead.
    ps[1].zoneHat = 0.25f;  // drop first 4 cells
    SongStructure s2 (ps);
    auto m2 = withPersonaOverrides (pe, s2, 1);
    const BiasElement* b2 = nullptr;
    for (const auto& el : m2.personality)
        if (const auto* x = std::get_if<BiasElement> (&el.element)) b2 = x;
    REQUIRE (b2 != nullptr);
    REQUIRE (b2->allowedTicks[0] == false);  // first 4 dropped
    REQUIRE (b2->allowedTicks[3] == false);
    REQUIRE (b2->allowedTicks[4] == true);

    // Round-trip (field 14).
    auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts()[1].zoneHat.has_value());
    REQUIRE (back.parts()[1].zoneHat.value() == Catch::Approx (-0.5f));
    REQUIRE_FALSE (back.parts()[0].zoneHat.has_value());
}

TEST_CASE ("per-part Flam/CrossStick/Rimshot overrides merge + round-trip (1b Habits)", "[structure][persona-ov]")
{
    using namespace dp;
    std::vector<Part> ps (1);
    ps[0].kind = SectionKind::Verse;
    ps[0].flamAmount = 0.7f;
    ps[0].crossStickThr = 0.4f;
    ps[0].rimshotThr = 0.55f;
    SongStructure s (ps);

    // Merge onto a bare drummer -> three elements added with the override values.
    PersonaDef pe;
    pe.id = "d";
    pe.displayName = "D";
    auto m = withPersonaOverrides (pe, s, 0);
    const FlamElement* fl = nullptr;
    const AutoCrossStickElement* cs = nullptr;
    const AutoRimshotElement* rs = nullptr;
    for (const auto& el : m.personality)
    {
        if (const auto* x = std::get_if<FlamElement> (&el.element)) fl = x;
        if (const auto* x = std::get_if<AutoCrossStickElement> (&el.element)) cs = x;
        if (const auto* x = std::get_if<AutoRimshotElement> (&el.element)) rs = x;
    }
    REQUIRE (fl != nullptr);
    REQUIRE (fl->amount == 0.7f);
    REQUIRE (cs != nullptr);
    REQUIRE (cs->threshold == 0.4f);
    REQUIRE (rs != nullptr);
    REQUIRE (rs->threshold == 0.55f);

    // Round-trip fields 15/16/17.
    auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts()[0].flamAmount.value() == Catch::Approx (0.7f));
    REQUIRE (back.parts()[0].crossStickThr.value() == Catch::Approx (0.4f));
    REQUIRE (back.parts()[0].rimshotThr.value() == Catch::Approx (0.55f));
}

TEST_CASE ("per-part Accents round-trips, follows links, scales a drummer's doses", "[structure][accent]")
{
    using namespace dp;
    std::vector<Part> ps (2);
    ps[0].kind = SectionKind::Chorus;
    ps[0].accents = 0.0f; // a real value: no accents (not "unset")
    ps[1].kind = SectionKind::Chorus;
    ps[1].linkedTo = 0;
    SongStructure s (ps);
    REQUIRE (s.resolveAccents (1).value() == 0.0f); // the linked part inherits the head's

    auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts()[0].accents.has_value());
    REQUIRE (back.parts()[0].accents.value() == Catch::Approx (0.0f));
    REQUIRE_FALSE (back.parts()[1].accents.has_value());

    PersonaDef pe;
    AccentElement a;
    a.cymbals = 0.3f;
    a.openHats = 0.6f;
    a.extraKicks = 0.0f;
    a.trailingToms = 0.5f;
    Element e;
    e.element = a;
    pe.personality.push_back (e);
    scaleAccents (pe, 2.0f);
    const auto& b = std::get<AccentElement> (pe.personality[0].element);
    REQUIRE (b.cymbals == Catch::Approx (0.6f));
    REQUIRE (b.openHats == Catch::Approx (1.0f)); // clamped
    REQUIRE (b.extraKicks == 0.0f);
    REQUIRE (b.trailingToms == Catch::Approx (1.0f));
    REQUIRE (b.minPower == a.minPower); // the gate is not a dose
}

TEST_CASE ("parts get unique ids, kept through a move and a save", "[structure][seed]")
{
    SongStructure s ({ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 2, 1 } });
    const auto a = s.parts()[0].uid, b = s.parts()[1].uid;
    CHECK (a != 0);
    CHECK (b != 0);
    CHECK (a != b);
    auto parts = s.parts();
    std::swap (parts[0], parts[1]);
    parts.push_back (parts[0]); // a copy of a part gets its own id
    const SongStructure moved (parts);
    CHECK (moved.parts()[0].uid == b);
    CHECK (moved.parts()[1].uid == a);
    CHECK (moved.parts()[2].uid != b);
    const auto back = parseStructure (serializeStructure (moved));
    for (std::size_t i = 0; i < 3; ++i) CHECK (back.parts()[i].uid == moved.parts()[i].uid);
    // The seed key follows the part, not the song position.
    CHECK (moved.seedKey (0) == (static_cast<std::uint64_t> (b) << 32));
}

TEST_CASE ("a locked part's notes and the 2nd kick/snare flag round-trip; broken notes unlock", "[structure][lock]")
{
    Part p{ SectionKind::Verse, 1, 1 };
    p.locked = true;
    p.secondKickSnare = true;
    FrozenBar fb;
    fb.sigNum = 7;
    fb.sigDen = 8;
    fb.isFill = true;
    Event e;
    e.tick = 3;
    e.piece = Piece::Kick2;
    e.limb = Limb::LeftFoot;
    e.velocity = 101;
    e.articulation = Articulation::Flam;
    e.priority = 9;
    e.microTimingMs = -4.5f;
    fb.events = { e };
    p.frozen = { fb, FrozenBar{} };
    const auto text = serializeStructure (SongStructure ({ p }));
    const auto back = parseStructure (text).parts().at (0);
    CHECK (back.locked);
    CHECK (back.secondKickSnare);
    REQUIRE (back.frozen.size() == 2);
    CHECK (back.frozen[0].sigNum == 7);
    CHECK (back.frozen[0].sigDen == 8);
    CHECK (back.frozen[0].isFill);
    REQUIRE (back.frozen[0].events.size() == 1);
    const auto& r = back.frozen[0].events[0];
    CHECK (r.tick == 3);
    CHECK (r.piece == Piece::Kick2);
    CHECK (r.limb == Limb::LeftFoot);
    CHECK (r.velocity == 101);
    CHECK (r.articulation == Articulation::Flam);
    CHECK (r.priority == 9);
    CHECK (r.microTimingMs == Catch::Approx (-4.5f));
    CHECK (back.frozen[1].events.empty());

    // Pieces and strokes are saved by name, so a piece or an articulation added before them never
    // turns a project's locked notes into others.
    CHECK (text.find ("/3,Kick2,") != std::string::npos);
    CHECK (text.find (",Flam,") != std::string::npos);

    // A piece name not known: the notes do not read back, the part plays unlocked.
    std::string broken = text;
    broken.replace (broken.find ("/3,Kick2,"), 9, "/3,Gong,");
    const auto unlocked = parseStructure (broken).parts().at (0);
    CHECK_FALSE (unlocked.locked);
    CHECK (unlocked.frozen.empty());
}

TEST_CASE ("removing or moving a part keeps every link on the same parts", "[structure][links]")
{
    // [Verse0, Chorus1, Verse2 -> 0, Chorus3 -> 1]; the Verse group plays drummer "v".
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 },
                             { SectionKind::Chorus, 2, 1 },
                             { SectionKind::Verse, 2, 1 },
                             { SectionKind::Chorus, 2, 1 } };
    parts[2].linkedTo = 0;
    parts[3].linkedTo = 1;
    parts[0].personaOverride = "v";
    parts[1].personaOverride = "c";

    SECTION ("removing the head: the next member becomes head, with the group's settings")
    {
        SongStructure s (parts);
        s.removePart (0); // [Chorus, Verse(was 2), Chorus -> 0]
        REQUIRE (s.size() == 3);
        CHECK (s.parts()[1].kind == SectionKind::Verse);
        CHECK (s.parts()[1].linkedTo == -1);
        CHECK (s.resolvePersonaOverride (1) == "v"); // not the Chorus's "c"
        CHECK (s.parts()[2].linkedTo == 0);
        CHECK (s.resolvePersonaOverride (2) == "c");
    }
    SECTION ("removing a part in between: the links after it are renumbered")
    {
        SongStructure s (parts);
        s.removePart (1); // [Verse, Verse -> 0, Chorus (its head is gone: own head)]
        CHECK (s.parts()[1].linkedTo == 0);
        CHECK (s.resolvePersonaOverride (1) == "v");
        CHECK (s.parts()[2].linkedTo == -1);
        CHECK (s.resolvePersonaOverride (2) == "c");
    }
    SECTION ("moving a linked part above its head: it becomes the head, the group stays one")
    {
        SongStructure s (parts);
        s.movePart (2, -1); // [Verse0, Chorus1, Verse2, Chorus3] -> [Verse0, Verse2, Chorus1, Chorus3]
        s.movePart (1, -1); // -> [Verse2, Verse0, Chorus1, Chorus3]
        CHECK (s.parts()[0].linkedTo == -1);
        CHECK (s.parts()[1].linkedTo == 0);
        CHECK (s.resolvePersonaOverride (0) == "v");
        CHECK (s.resolvePersonaOverride (1) == "v");
        CHECK (s.parts()[3].linkedTo == 2);
        CHECK (s.resolvePersonaOverride (3) == "c");
    }
    SECTION ("uids follow their parts")
    {
        SongStructure s (parts);
        const auto uid2 = s.parts()[2].uid;
        s.removePart (0);
        CHECK (s.parts()[1].uid == uid2);
    }
}

TEST_CASE ("half time is saved with the part and shared by its link group", "[structure][halftime]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 },
                             { SectionKind::Bridge, 2, 1 },
                             { SectionKind::Verse, 2, 1 } };
    parts[1].halfTime = true;
    SongStructure s (parts);
    const auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.size() == 3);
    CHECK_FALSE (back.parts()[0].halfTime);
    CHECK (back.parts()[1].halfTime);

    // Linked to the bridge, the last verse plays its half time; moving the head
    // away keeps it on the group.
    s.at (2)->linkedTo = 1;
    CHECK (s.at (s.groupHead (2))->halfTime);
    s.movePart (2, -1); // the linked verse goes first: it becomes the head and takes the setting
    REQUIRE (s.groupHead (2) == 1);
    CHECK (s.at (1)->halfTime);
}

TEST_CASE ("a part's style pattern and options are saved with the project", "[structure][patterns]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 2, 1 } };
    parts[1].stylePattern = "One drop";
    parts[1].styleOptions = { { "Floor-tom drive", 0.5f }, { "No hat on 1 and 3", 1.0f } };
    const auto back = parseStructure (serializeStructure (SongStructure (parts)));
    CHECK (back.parts()[0].stylePattern.empty());
    CHECK (back.parts()[0].styleOptions.empty());
    CHECK (back.parts()[1].stylePattern == "One drop");
    REQUIRE (back.parts()[1].styleOptions.size() == 2);
    CHECK (back.parts()[1].styleOptions[0].first == "Floor-tom drive");
    CHECK (back.parts()[1].styleOptions[0].second == Catch::Approx (0.5f));
    CHECK (back.parts()[1].styleOptions[1].second == Catch::Approx (1.0f));
}

TEST_CASE ("a part's power offset is saved, bounded, and shared by its link group", "[structure][partpower]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 },
                             { SectionKind::Chorus, 2, 1 },
                             { SectionKind::Chorus, 2, 1 } };
    parts[1].powerOffset = 0.25f;
    SongStructure s (parts);
    auto back = parseStructure (serializeStructure (s));
    CHECK (back.parts()[0].powerOffset == 0.0f);
    CHECK (back.parts()[1].powerOffset == Catch::Approx (0.25f));

    // A hand-edited value out of range is brought back to -0.5..+0.5.
    auto text = serializeStructure (s);
    const auto at = text.find ("0.25");
    REQUIRE (at != std::string::npos);
    text.replace (at, 4, "9.00");
    CHECK (parseStructure (text).parts()[1].powerOffset == Catch::Approx (0.5f));

    s.at (2)->linkedTo = 1;
    s.movePart (2, -1); // the linked chorus goes first and takes the group's settings
    CHECK (s.at (1)->powerOffset == Catch::Approx (0.25f));
}

TEST_CASE ("a part's power ramps from its Part power to its Power at the end, over every bar, repeats included",
           "[structure][partpower][ramp]")
{
    // Verse 2 bars, then a Chorus of 4 bars x 2 repeats (8 bars), then an Outro.
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 },
                             { SectionKind::Chorus, 4, 2 },
                             { SectionKind::Outro, 2, 1 } };
    parts[1].powerOffset = -0.2f;
    parts[1].powerOffsetEnd = 0.15f;
    SongStructure s (parts);

    // No end set: the part plays its Part power on every bar.
    CHECK (s.powerOffsetAt (0) == 0.0f);
    CHECK (s.powerOffsetAt (1) == 0.0f);
    // The first bar has the start, the last bar (the second repeat's last) the end, a straight line between.
    CHECK (s.powerOffsetAt (2) == Catch::Approx (-0.2f));
    CHECK (s.powerOffsetAt (9) == Catch::Approx (0.15f));
    CHECK (s.powerOffsetAt (4) == Catch::Approx (-0.2f + 0.35f * 2.0f / 7.0f)); // the part's third bar of 8
    for (std::uint32_t b = 3; b <= 9; ++b) CHECK (s.powerOffsetAt (b) > s.powerOffsetAt (b - 1)); // only up
    CHECK (s.powerOffsetAt (10) == 0.0f); // the Outro: its own
    // Past the song: the final hit takes the last part's last bar.
    CHECK (s.powerOffsetAt (12) == 0.0f);
    CHECK (s.powerOffsetAt (13) == 0.0f); // nothing after the final hit

    // A one-bar part plays its start (no division by zero).
    SongStructure one ({ Part{ SectionKind::Verse, 1, 1 } });
    one.at (0)->powerOffset = 0.1f;
    one.at (0)->powerOffsetEnd = 0.4f;
    CHECK (one.powerOffsetAt (0) == Catch::Approx (0.1f));
    // The final hit after a ramp plays the end.
    CHECK (one.powerOffsetAt (1) == Catch::Approx (0.4f));

    // Down works too (a breakdown fading out).
    one.at (0)->bars = 3;
    one.at (0)->powerOffset = 0.0f;
    one.at (0)->powerOffsetEnd = -0.3f;
    CHECK (one.powerOffsetAt (2) == Catch::Approx (-0.3f));
}

TEST_CASE ("Power at the end is saved, bounded, absent by default, and shared by a link group with its own bars",
           "[structure][partpower][ramp]")
{
    std::vector<Part> parts{ { SectionKind::Chorus, 4, 1 },
                             { SectionKind::Verse, 2, 1 },
                             { SectionKind::Chorus, 2, 1 } };
    parts[0].powerOffsetEnd = 0.3f;
    SongStructure s (parts);
    auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts()[0].powerOffsetEnd);
    CHECK (*back.parts()[0].powerOffsetEnd == Catch::Approx (0.3f));
    CHECK_FALSE (back.parts()[1].powerOffsetEnd); // none set: none saved, none read back

    // A hand-edited value out of range is brought back to -0.5..+0.5.
    auto text = serializeStructure (s);
    const auto at = text.find ("0.3");
    REQUIRE (at != std::string::npos);
    text.replace (at, 3, "7.0");
    CHECK (*parseStructure (text).parts()[0].powerOffsetEnd == Catch::Approx (0.5f));

    // A linked Chorus ramps with its head's values, over its own two bars.
    s.at (2)->linkedTo = 0;
    CHECK (s.powerOffsetAt (6) == 0.0f);
    CHECK (s.powerOffsetAt (7) == Catch::Approx (0.3f));
    // Moving the group keeps the ramp with it.
    s.movePart (2, -1);
    s.movePart (1, -1); // the linked Chorus goes first and becomes the group's head
    REQUIRE (s.at (0)->linkedTo == -1);
    REQUIRE (s.at (0)->powerOffsetEnd);
    CHECK (*s.at (0)->powerOffsetEnd == Catch::Approx (0.3f));
}

TEST_CASE ("locate says which part, bar and repeat an absolute bar plays", "[structure][barlab]")
{
    // Intro 2 bars x1, Verse 4 bars x2, Chorus 3 bars x1: 2 + 8 + 3 = 13 bars.
    SongStructure s ({ { SectionKind::Intro, 2, 1 }, { SectionKind::Verse, 4, 2 }, { SectionKind::Chorus, 3, 1 } });
    using P = SongStructure::BarPlace;
    CHECK (s.locate (0) == P{ 0, 0, 0 });
    CHECK (s.locate (1) == P{ 0, 1, 0 });
    CHECK (s.locate (2) == P{ 1, 0, 0 });
    CHECK (s.locate (5) == P{ 1, 3, 0 });
    CHECK (s.locate (6) == P{ 1, 0, 1 }); // the verse again
    CHECK (s.locate (9) == P{ 1, 3, 1 });
    CHECK (s.locate (12) == P{ 2, 2, 0 });
    CHECK (! s.locate (13)); // past the song: no loop
    for (std::uint32_t b = 0; b < 13; ++b) CHECK (s.locate (b)->part == *s.partAtNoLoop (b)); // agrees with playback
}
