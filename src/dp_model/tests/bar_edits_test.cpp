// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_model/bar_edits.hpp"

using namespace dp;

namespace
{
// Intro 2 bars x1, Verse 2 bars x2: bars 0-1 the intro, 2-5 the verse (2-3, then 4-5 again).
SongStructure song() { return SongStructure ({ { SectionKind::Intro, 2, 1 }, { SectionKind::Verse, 2, 2 } }); }

NoteEdit note (std::uint16_t tick, Piece p, std::uint8_t vel) { return NoteEdit{ tick, p, vel }; }

/** @return the edit at (tick, row) in a resolved list, or nullptr. */
const NoteEdit* at (const std::vector<NoteEdit>& v, std::uint16_t tick, Piece row)
{
    for (const auto& e : v)
        if (e.tick == tick && rowOf (e.piece) == rowOf (row)) return &e;
    return nullptr;
}
} // namespace

TEST_CASE ("an edit belongs to its bar, its bar on every repeat, or every bar of its part", "[barlab][edits]")
{
    const auto s = song();
    BarEdits edits;
    // Bar 3 (the verse's 2nd bar, first time) only.
    setNoteEdit (edits, *editKey (s, 3, EditScope::Bar), note (4, Piece::Snare, 90));
    // The verse's 1st bar on every repeat (bars 2 and 4).
    setNoteEdit (edits, *editKey (s, 2, EditScope::Repeats), note (6, Piece::Kick, 80));
    // Every bar of the verse.
    setNoteEdit (edits, *editKey (s, 5, EditScope::Part), note (0, Piece::Crash1, 110));

    CHECK (resolveEdits (edits, s, 0).empty()); // the intro has none
    for (std::uint64_t b = 2; b <= 5; ++b) CHECK (at (resolveEdits (edits, s, b), 0, Piece::Crash1)); // the part's
    CHECK (at (resolveEdits (edits, s, 2), 6, Piece::Kick));
    CHECK (at (resolveEdits (edits, s, 4), 6, Piece::Kick)); // the repeat
    CHECK_FALSE (at (resolveEdits (edits, s, 3), 6, Piece::Kick));
    CHECK (at (resolveEdits (edits, s, 3), 4, Piece::Snare));
    CHECK_FALSE (at (resolveEdits (edits, s, 5), 4, Piece::Snare)); // not on the repeat
    CHECK (resolveEdits (edits, s, 6).empty()); // past the song
}

TEST_CASE ("the closer an edit is to its bar, the more it wins a cell", "[barlab][edits]")
{
    const auto s = song();
    BarEdits edits;
    setNoteEdit (edits, *editKey (s, 2, EditScope::Part), note (4, Piece::Snare, 50));
    setNoteEdit (edits, *editKey (s, 2, EditScope::Repeats), note (4, Piece::Snare, 70));
    setNoteEdit (edits, *editKey (s, 4, EditScope::Bar), note (4, Piece::Snare, 0)); // kept silent on the repeat
    CHECK (at (resolveEdits (edits, s, 3), 4, Piece::Snare)->velocity == 50); // the part's
    CHECK (at (resolveEdits (edits, s, 2), 4, Piece::Snare)->velocity == 70); // the repeats' over the part's
    CHECK (at (resolveEdits (edits, s, 4), 4, Piece::Snare)->velocity == 0);  // the bar's over both
    CHECK (resolveEdits (edits, s, 4).size() == 1);                           // one per cell
}

TEST_CASE ("an edit replaces the one on its cell; the hi-hat's openings share one cell", "[barlab][edits]")
{
    const auto s = song();
    BarEdits edits;
    const auto key = *editKey (s, 2, EditScope::Bar);
    setNoteEdit (edits, key, note (2, Piece::ClosedHat, 60));
    setNoteEdit (edits, key, note (2, Piece::OpenHat, 90)); // the same row: it replaces
    REQUIRE (edits.at (key).size() == 1);
    CHECK (edits.at (key).front().piece == Piece::OpenHat);
    setNoteEdit (edits, key, note (2, Piece::PedalHat, 50)); // the foot: another row
    CHECK (edits.at (key).size() == 2);
    CHECK (removeNoteEdit (edits, key, 2, Piece::ClosedHat));
    CHECK (edits.at (key).size() == 1);
    CHECK (removeNoteEdit (edits, key, 2, Piece::PedalHat));
    CHECK (edits.count (key) == 0); // an empty key goes
    CHECK_FALSE (removeNoteEdit (edits, key, 2, Piece::PedalHat));
}

TEST_CASE ("edits follow their part when the song changes around it", "[barlab][edits]")
{
    auto s = song();
    BarEdits edits;
    setNoteEdit (edits, *editKey (s, 3, EditScope::Bar), note (4, Piece::Snare, 90));
    // A part inserted before the verse: the verse's bars move, its edit moves with them.
    std::vector<Part> parts = s.parts();
    Part chorus;
    chorus.kind = SectionKind::Chorus;
    chorus.bars = 4;
    parts.insert (parts.begin() + 1, chorus);
    const SongStructure moved (parts);
    CHECK (resolveEdits (edits, moved, 3).empty());
    CHECK (at (resolveEdits (edits, moved, 7), 4, Piece::Snare)); // 2 intro + 4 chorus + 1
    // The part gone: its edits play nowhere.
    const SongStructure without ({ s.parts()[0] });
    for (std::uint64_t b = 0; b < 4; ++b) CHECK (resolveEdits (edits, without, b).empty());
}

TEST_CASE ("edits are saved as text, each piece by its name, and read back", "[barlab][edits][io]")
{
    const auto s = song();
    BarEdits edits;
    setNoteEdit (edits, *editKey (s, 3, EditScope::Bar), note (12, Piece::HandDrum1Open, 90));
    setNoteEdit (edits, *editKey (s, 2, EditScope::Repeats), note (0, Piece::Kick, 0));
    setNoteEdit (edits, *editKey (s, 0, EditScope::Part), note (8, Piece::Crash1, 120));
    const auto text = serializeBarEdits (edits);
    CHECK (text.find ("HandDrum1Open") != std::string::npos); // a slot's ordinal moves when a piece is added
    CHECK (parseBarEdits (text) == edits);
    CHECK (parseBarEdits ("").empty());
    CHECK (parseBarEdits ("junk;1:2:3:9|4:NoSuchPiece:90").empty()); // what it cannot read, it drops
}

TEST_CASE ("playAs makes a bar play exactly the notes wanted: what it plays more goes silent", "[barlab][edits]")
{
    const auto s = song();
    BarEdits edits;
    const auto key = *editKey (s, 2, EditScope::Bar);
    const std::vector<NoteEdit> now{ note (0, Piece::Kick, 100), note (4, Piece::Snare, 90),
                                     note (2, Piece::ClosedHat, 60) };
    const std::vector<NoteEdit> want{ note (0, Piece::Kick, 100), note (6, Piece::Snare, 80),
                                      note (2, Piece::OpenHat, 70) };
    playAs (edits, key, now, want);
    const auto mine = resolveEdits (edits, s, 2);
    REQUIRE (at (mine, 4, Piece::Snare));
    CHECK (at (mine, 4, Piece::Snare)->velocity == 0); // played, not wanted: silent
    CHECK (at (mine, 6, Piece::Snare)->velocity == 80);
    CHECK (at (mine, 2, Piece::ClosedHat)->piece == Piece::OpenHat); // the same row: the wanted one
    CHECK (at (mine, 0, Piece::Kick)->velocity == 100);              // kept as it is: frozen too
    CHECK (mine.size() == 4);

    // Only one row: the other rows are left alone.
    BarEdits row;
    playAs (row, key, now, want, Piece::Snare);
    const auto r = resolveEdits (row, s, 2);
    CHECK (r.size() == 2);
    CHECK_FALSE (at (r, 0, Piece::Kick));
}

TEST_CASE ("a row is kept silent on every step, or its edits are taken back, in the bars chosen", "[barlab][edits]")
{
    const auto s = song();
    BarEdits edits;
    silenceRow (edits, *editKey (s, 2, EditScope::Part), Piece::ClosedHat, 16);
    for (std::uint64_t b = 2; b < 6; ++b)
    {
        const auto mine = resolveEdits (edits, s, b);
        CHECK (mine.size() == 16);
        for (const auto& e : mine) CHECK (e.velocity == 0);
    }
    setNoteEdit (edits, *editKey (s, 0, EditScope::Bar), note (4, Piece::Snare, 90));
    setNoteEdit (edits, *editKey (s, 0, EditScope::Bar), note (2, Piece::OpenHat, 90));
    // The hi-hat's edits taken back in the verse only: the intro keeps its own.
    clearRow (edits, Piece::ClosedHat, s.at (1)->uid);
    CHECK (resolveEdits (edits, s, 3).empty());
    CHECK (resolveEdits (edits, s, 0).size() == 2);
    // ... then in the whole song (uid 0): the snare stays.
    clearRow (edits, Piece::OpenHat, 0);
    REQUIRE (resolveEdits (edits, s, 0).size() == 1);
    CHECK (resolveEdits (edits, s, 0).front().piece == Piece::Snare);
}
