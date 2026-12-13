// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Song shapes (L1): the parts of a song (kind, bars, repeats) with the style and the drummer it
// plays, as the song wizard keeps them. A shipped shape is an example; the user's own are files
// in user/shapes/. Like every asset, a shape is known by its internal id, never its file name.

#include "dp_model/domain.hpp"
#include "dp_model/io.hpp" // LoadError, LoadResult
#include "dp_model/song_structure.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dp
{
/** One part of a shape. */
struct ShapePart
{
    SectionKind kind{ SectionKind::Verse };
    std::uint16_t bars{ 4 };
    std::uint16_t reps{ 1 };
    bool operator== (const ShapePart& o) const noexcept { return kind == o.kind && bars == o.bars && reps == o.reps; }
};

/** The most bars and repeats a shape's part may have, and the most parts a shape may hold. */
inline constexpr int kShapeMaxBars = 64, kShapeMaxReps = 64, kShapeMaxParts = 128;

/** A song shape: its parts, and the style and drummer it plays (empty: keep the song's). */
struct SongShape
{
    std::uint32_t schemaVersion{ 1 };
    std::string id;      // short unique id (the identity)
    std::string name;    // shown
    std::string style;   // a style's id, or empty
    std::string drummer; // a drummer's id, or empty
    std::vector<ShapePart> parts;
};

/**
 * Read a shape: <SongShape schemaVersion="1" id=".." name=".." [style=".."] [drummer=".."]>
 * <Part kind="Verse" bars="8" reps="2"/>... </SongShape>.
 * @param xml the text.
 * @return the shape, or what is wrong (an unknown kind, a length out of range, no id).
 */
LoadResult<SongShape> loadSongShapeXml (const std::string& xml);

/**
 * @param s a shape.
 * @return its XML, as loadSongShapeXml reads it.
 */
std::string songShapeToXml (const SongShape& s);

/** How the parts of one kind relate in a song built from a shape (as Add part's choice). */
enum class ShapeLinks
{
    SameSettings, // each follows the first part of its kind, with its own notes
    SameNotes,    // ... and plays its notes too
    Independent   // none follows another
};

/**
 * The song a shape gives: each part with its kind's starting values (dp::retypePart) at the
 * shape's length, linked as `links` says.
 * @param s the shape.
 * @param links how parts of one kind relate.
 * @return the song.
 */
SongStructure structureFromShape (const SongShape& s, ShapeLinks links);

/**
 * The shape of a song: its parts' kinds and lengths (no id, name, style or drummer).
 * @param song the song.
 * @return the shape.
 */
SongShape shapeOf (const SongStructure& song);

/**
 * @param s a shape.
 * @return its bars, repeats included.
 */
int shapeBars (const SongShape& s);

/** The shapes this computer picked last and starred (kept in <data>/shapes.xml). */
struct ShapePicks
{
    std::string lastUsed;
    std::vector<std::string> starred;
};

/**
 * @param p the picks.
 * @return their XML: <ShapePicks lastUsed=".."><Star id=".."/>...</ShapePicks>.
 */
std::string shapePicksToXml (const ShapePicks& p);

/**
 * @param xml the text.
 * @return the picks, or nullopt when it is not a <ShapePicks>.
 */
std::optional<ShapePicks> loadShapePicksXml (const std::string& xml);
} // namespace dp
