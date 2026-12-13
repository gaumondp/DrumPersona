// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The user's notes in the Bar Lab: what each one is, which bars it belongs to, how the edits of
// a bar are found again, and how they are saved. A bar is known by its part's uid, its bar in the
// part and its repeat, so an edit follows its part when the song changes around it.

#include "dp_model/bar_rows.hpp"
#include "dp_model/domain.hpp"
#include "dp_model/song_structure.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dp
{
/** Which bars an edit belongs to: its own, its bar on every repeat of the part, every bar of the part. */
enum class EditScope : std::uint8_t
{
    Bar,
    Repeats,
    Part
};

/** One note the user set: on its row (rowOf the piece) at its tick. Velocity 0 keeps the row silent there. */
struct NoteEdit
{
    std::uint16_t tick{ 0 };
    Piece piece{};
    std::uint8_t velocity{ 0 };
    bool operator== (const NoteEdit& o) const noexcept
    { return tick == o.tick && piece == o.piece && velocity == o.velocity; }
};

/** The bars a list of edits belongs to. Repeats keeps rep 0, Part keeps bar and rep 0. */
struct EditKey
{
    std::uint32_t partUid{ 0 };
    std::uint16_t barInPart{ 0 };
    std::uint16_t rep{ 0 };
    EditScope scope{ EditScope::Bar };
    bool operator< (const EditKey& o) const noexcept
    {
        if (partUid != o.partUid) return partUid < o.partUid;
        if (scope != o.scope) return scope < o.scope;
        if (barInPart != o.barInPart) return barInPart < o.barInPart;
        return rep < o.rep;
    }
    bool operator== (const EditKey& o) const noexcept
    { return partUid == o.partUid && barInPart == o.barInPart && rep == o.rep && scope == o.scope; }
};

/** A layer's edits. */
using BarEdits = std::map<EditKey, std::vector<NoteEdit>>;

/**
 * @param s the song.
 * @param absBar an absolute bar.
 * @param scope which of its bars.
 * @return the key of the bars `scope` takes from `absBar`; nullopt past the song.
 */
std::optional<EditKey> editKey (const SongStructure& s, std::uint64_t absBar, EditScope scope);

/**
 * The edits bar `absBar` plays: its part's, then its bar's on every repeat, then its own; on a
 * cell (tick, row) the closest to the bar wins.
 * @param edits the edits.
 * @param s the song.
 * @param absBar an absolute bar.
 * @return one edit per cell.
 */
std::vector<NoteEdit> resolveEdits (const BarEdits& edits, const SongStructure& s, std::uint64_t absBar);

/**
 * Set a note: it replaces the one on its cell (tick, row) under the key.
 * @param edits the edits.
 * @param key the bars.
 * @param e the note.
 */
void setNoteEdit (BarEdits& edits, const EditKey& key, const NoteEdit& e);

/**
 * Take a note back (the composed note plays there again). An empty key goes.
 * @param edits the edits.
 * @param key the bars.
 * @param tick its tick.
 * @param piece a piece of its row.
 * @return whether there was one.
 */
bool removeNoteEdit (BarEdits& edits, const EditKey& key, std::uint16_t tick, Piece piece);

/**
 * Make bars play exactly `want`: each cell `now` plays and `want` does not goes silent, each
 * note of `want` is set (a bar frozen on its own notes: `want` = `now`; a bar pasted: `want` =
 * the copied bar's).
 * @param edits the edits.
 * @param key the bars.
 * @param now what they play now (one per cell).
 * @param want what they should play.
 * @param row only this row (rowOf), or every row when nullopt.
 */
void playAs (BarEdits& edits, const EditKey& key, const std::vector<NoteEdit>& now, const std::vector<NoteEdit>& want,
             std::optional<Piece> row = std::nullopt);

/**
 * Keep a row silent on every step of the bars.
 * @param edits the edits.
 * @param key the bars.
 * @param row a piece of the row.
 * @param ticksPerBar the bars' steps.
 */
void silenceRow (BarEdits& edits, const EditKey& key, Piece row, std::uint16_t ticksPerBar);

/**
 * Take back every edit of a row, in one part (all its keys) or in the whole song.
 * @param edits the edits.
 * @param row a piece of the row.
 * @param partUid the part, or 0 for every part.
 */
void clearRow (BarEdits& edits, Piece row, std::uint32_t partUid);

/**
 * @param edits the edits.
 * @return them as text ("uid:bar:rep:scope|tick:piece:velocity|...;..."), each piece by name.
 */
std::string serializeBarEdits (const BarEdits& edits);

/**
 * @param text what serializeBarEdits wrote.
 * @return the edits; what it cannot read (a piece it does not know, a broken record) is dropped.
 */
BarEdits parseBarEdits (const std::string& text);
} // namespace dp
