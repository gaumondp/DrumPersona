// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/song_shape.hpp"

#include "dp_model/tree.hpp"

#include <algorithm>
#include <string>

namespace dp
{
namespace
{
/** A whole number from `min` to `max`, written with digits only. */
std::optional<int> count (const std::optional<std::string>& v, int min, int max)
{
    if (! v || v->empty() || v->size() > 4
        || ! std::all_of (v->begin(), v->end(), [] (char c) { return c >= '0' && c <= '9'; }))
        return std::nullopt;
    const int n = std::stoi (*v);
    return n >= min && n <= max ? std::optional<int> (n) : std::nullopt;
}
} // namespace

LoadResult<SongShape> loadSongShapeXml (const std::string& xml)
{
    const auto t = parseXml (xml);
    if (! t) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    if (t->type != "SongShape") return LoadError{ LoadError::Kind::BadStructure, "expected <SongShape>" };
    SongShape s;
    if (const auto v = t->get ("schemaVersion"); v && *v != "1")
        return LoadError{ LoadError::Kind::FutureVersion, "SongShape.schemaVersion " + *v };
    const auto id = t->get ("id");
    if (! id || id->empty()) return LoadError{ LoadError::Kind::MissingField, "SongShape.id" };
    s.id = *id;
    s.name = t->get ("name").value_or ("");
    s.style = t->get ("style").value_or ("");
    s.drummer = t->get ("drummer").value_or ("");
    for (const auto& c : t->children)
    {
        if (c.type != "Part") return LoadError{ LoadError::Kind::BadStructure, "SongShape: <" + c.type + ">" };
        const auto kind = c.get ("kind") ? sectionKindFromString (*c.get ("kind")) : std::nullopt;
        if (! kind) return LoadError{ LoadError::Kind::BadEnum, "SongShape.Part.kind" };
        const auto bars = count (c.get ("bars"), 1, kShapeMaxBars), reps = count (c.get ("reps"), 1, kShapeMaxReps);
        if (! bars || ! reps) return LoadError{ LoadError::Kind::BadValue, "SongShape.Part bars/reps" };
        if ((int) s.parts.size() >= kShapeMaxParts)
            return LoadError{ LoadError::Kind::BadValue, "SongShape: too many parts" };
        s.parts.push_back ({ *kind, (std::uint16_t) *bars, (std::uint16_t) *reps });
    }
    return s;
}

std::string songShapeToXml (const SongShape& s)
{
    Tree t;
    t.type = "SongShape";
    t.props["schemaVersion"] = "1";
    t.props["id"] = s.id;
    t.props["name"] = s.name;
    if (! s.style.empty()) t.props["style"] = s.style;
    if (! s.drummer.empty()) t.props["drummer"] = s.drummer;
    for (const auto& p : s.parts)
    {
        Tree c;
        c.type = "Part";
        c.props["kind"] = std::string (toString (p.kind));
        c.props["bars"] = std::to_string (p.bars);
        c.props["reps"] = std::to_string (p.reps);
        t.children.push_back (std::move (c));
    }
    return toXml (t);
}

SongStructure structureFromShape (const SongShape& s, ShapeLinks links)
{
    SongStructure song;
    for (const auto& sp : s.parts)
    {
        Part p;
        p.kind = SectionKind::Generic;
        p.bars = 4;
        retypePart (p, sp.kind); // the kind's starting values (an Interlude in half time...)
        p.bars = sp.bars;        // ...at the shape's length
        p.reps = sp.reps;
        p.sameNotes = links == ShapeLinks::SameNotes;
        song.add (p);
        if (links != ShapeLinks::Independent) song.autoLinkByKind (song.size() - 1);
    }
    return song;
}

SongShape shapeOf (const SongStructure& song)
{
    SongShape s;
    for (const auto& p : song.parts()) s.parts.push_back ({ p.kind, p.bars, p.reps });
    return s;
}

int shapeBars (const SongShape& s)
{
    int n = 0;
    for (const auto& p : s.parts) n += p.bars * p.reps;
    return n;
}

std::string shapePicksToXml (const ShapePicks& p)
{
    Tree t;
    t.type = "ShapePicks";
    if (! p.lastUsed.empty()) t.props["lastUsed"] = p.lastUsed;
    for (const auto& id : p.starred)
    {
        Tree c;
        c.type = "Star";
        c.props["id"] = id;
        t.children.push_back (std::move (c));
    }
    return toXml (t);
}

std::optional<ShapePicks> loadShapePicksXml (const std::string& xml)
{
    const auto t = parseXml (xml);
    if (! t || t->type != "ShapePicks") return std::nullopt;
    ShapePicks p;
    p.lastUsed = t->get ("lastUsed").value_or ("");
    for (const auto& c : t->children)
        if (c.type == "Star")
            if (const auto id = c.get ("id"); id && ! id->empty()) p.starred.push_back (*id);
    return p;
}
} // namespace dp
