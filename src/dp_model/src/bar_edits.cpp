// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/bar_edits.hpp"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <sstream>

namespace dp
{
namespace
{
std::vector<std::string> split (const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    std::istringstream in (s);
    while (std::getline (in, cur, sep)) out.push_back (cur);
    return out;
}

/** @return a whole number read from `s`, or nullopt (empty, a sign, letters, out of range). */
std::optional<std::uint32_t> number (const std::string& s, std::uint32_t max)
{
    if (s.empty() || s.size() > 10 || ! std::all_of (s.begin(), s.end(), [] (char c) { return c >= '0' && c <= '9'; }))
        return std::nullopt;
    const auto v = std::strtoull (s.c_str(), nullptr, 10);
    if (v > max) return std::nullopt;
    return (std::uint32_t) v;
}

bool sameCell (const NoteEdit& a, std::uint16_t tick, Piece piece)
{ return a.tick == tick && rowOf (a.piece) == rowOf (piece); }
} // namespace

std::optional<EditKey> editKey (const SongStructure& s, std::uint64_t absBar, EditScope scope)
{
    const auto place = s.locate (absBar);
    if (! place) return std::nullopt;
    EditKey k;
    k.partUid = s.at (place->part)->uid;
    k.scope = scope;
    if (scope != EditScope::Part) k.barInPart = place->barInPart;
    if (scope == EditScope::Bar) k.rep = place->rep;
    return k;
}

std::vector<NoteEdit> resolveEdits (const BarEdits& edits, const SongStructure& s, std::uint64_t absBar)
{
    std::vector<NoteEdit> out;
    if (edits.empty()) return out;
    for (const auto scope : { EditScope::Part, EditScope::Repeats, EditScope::Bar }) // the closest last: it wins
    {
        const auto key = editKey (s, absBar, scope);
        if (! key) return out;
        const auto it = edits.find (*key);
        if (it == edits.end()) continue;
        for (const auto& e : it->second)
        {
            out.erase (std::remove_if (out.begin(), out.end(),
                                       [&e] (const NoteEdit& o) { return sameCell (o, e.tick, e.piece); }),
                       out.end());
            out.push_back (e);
        }
    }
    return out;
}

void setNoteEdit (BarEdits& edits, const EditKey& key, const NoteEdit& e)
{
    auto& list = edits[key];
    list.erase (
        std::remove_if (list.begin(), list.end(), [&e] (const NoteEdit& o) { return sameCell (o, e.tick, e.piece); }),
        list.end());
    list.push_back (e);
}

bool removeNoteEdit (BarEdits& edits, const EditKey& key, std::uint16_t tick, Piece piece)
{
    const auto it = edits.find (key);
    if (it == edits.end()) return false;
    auto& list = it->second;
    const auto before = list.size();
    list.erase (
        std::remove_if (list.begin(), list.end(), [&] (const NoteEdit& o) { return sameCell (o, tick, piece); }),
        list.end());
    const bool removed = list.size() != before;
    if (list.empty()) edits.erase (it);
    return removed;
}

void playAs (BarEdits& edits, const EditKey& key, const std::vector<NoteEdit>& now, const std::vector<NoteEdit>& want,
             std::optional<Piece> row)
{
    const auto inRow = [&row] (Piece p) {
        return ! row || rowOf (p) == rowOf (*row);
    };
    for (const auto& n : now)
    {
        if (! inRow (n.piece)) continue;
        const bool wanted =
            std::any_of (want.begin(), want.end(), [&n] (const NoteEdit& w) { return sameCell (w, n.tick, n.piece); });
        if (! wanted) setNoteEdit (edits, key, NoteEdit{ n.tick, n.piece, 0 });
    }
    for (const auto& w : want)
        if (inRow (w.piece)) setNoteEdit (edits, key, w);
}

void silenceRow (BarEdits& edits, const EditKey& key, Piece row, std::uint16_t ticksPerBar)
{
    for (std::uint16_t t = 0; t < ticksPerBar; ++t) setNoteEdit (edits, key, NoteEdit{ t, rowOf (row), 0 });
}

void clearRow (BarEdits& edits, Piece row, std::uint32_t partUid)
{
    for (auto it = edits.begin(); it != edits.end();)
    {
        if (partUid == 0 || it->first.partUid == partUid)
        {
            auto& list = it->second;
            list.erase (std::remove_if (list.begin(), list.end(),
                                        [row] (const NoteEdit& e) { return rowOf (e.piece) == rowOf (row); }),
                        list.end());
        }
        it = it->second.empty() ? edits.erase (it) : std::next (it);
    }
}

std::string serializeBarEdits (const BarEdits& edits)
{
    std::string out;
    for (const auto& [k, list] : edits)
    {
        if (list.empty()) continue;
        if (! out.empty()) out += ';';
        out += std::to_string (k.partUid) + ':' + std::to_string (k.barInPart) + ':' + std::to_string (k.rep) + ':'
            + std::to_string ((int) k.scope);
        for (const auto& e : list)
            out += '|' + std::to_string (e.tick) + ':' + std::string (toString (e.piece)) + ':'
                + std::to_string ((int) e.velocity);
    }
    return out;
}

BarEdits parseBarEdits (const std::string& text)
{
    BarEdits edits;
    for (const auto& record : split (text, ';'))
    {
        const auto fields = split (record, '|');
        if (fields.empty()) continue;
        const auto head = split (fields[0], ':');
        if (head.size() != 4) continue;
        const auto uid = number (head[0], 0xFFFFFFFFu), bar = number (head[1], 0xFFFF), rep = number (head[2], 0xFFFF),
                   scope = number (head[3], 2);
        if (! uid || ! bar || ! rep || ! scope) continue;
        const EditKey key{ *uid, (std::uint16_t) *bar, (std::uint16_t) *rep, (EditScope) *scope };
        for (std::size_t i = 1; i < fields.size(); ++i)
        {
            const auto f = split (fields[i], ':');
            if (f.size() != 3) continue;
            const auto tick = number (f[0], 0xFFFF), vel = number (f[2], 127);
            const auto piece = pieceFromString (f[1]);
            if (! tick || ! vel || ! piece) continue;
            setNoteEdit (edits, key, NoteEdit{ (std::uint16_t) *tick, *piece, (std::uint8_t) *vel });
        }
    }
    return edits;
}
} // namespace dp
