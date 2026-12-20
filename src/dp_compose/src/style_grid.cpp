// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/style_grid.hpp"

#include "dp_compose/compose.hpp"
#include "dp_time/time.hpp"

#include <algorithm>
#include <map>

namespace dp
{
namespace
{
constexpr float kAlways = 1.0f;
constexpr float kSometimes = 0.5f;
// shortcut: thresholds read from a shipped style's continuous weights; revisit if a style's
// ghost notes (weights near 0.2) matter in the grid.
constexpr float kAlwaysFrom = 0.75f;
constexpr float kSometimesFrom = 0.25f;

/** @return the velocity range a piece's lane gets: the drummer adds the dynamics. */
std::pair<std::uint8_t, std::uint8_t> velocityOf (Piece p) noexcept
{
    switch (p)
    {
        case Piece::Kick:
        case Piece::Kick2:        return { 90, 108 };
        case Piece::Snare:
        case Piece::SnareRimshot:
        case Piece::SideStick:    return { 85, 105 };
        case Piece::ClosedHat:
        case Piece::PedalHat:
        case Piece::OpenHat:      return { 62, 88 };
        default:                  return { 70, 98 };
    }
}
} // namespace

std::uint16_t gridSteps (std::pair<std::uint8_t, std::uint8_t> timeSignature, std::uint16_t subdivision) noexcept
{
    const auto sig = TimeSignature::make (timeSignature.first, timeSignature.second);
    if (! sig || subdivision == 0) return 0;
    return sig->ticksPerBar (subdivision).value_or (0);
}

StyleGrid emptyGrid (std::pair<std::uint8_t, std::uint8_t> timeSignature, std::uint16_t subdivision)
{
    StyleGrid g;
    g.timeSignature = timeSignature;
    g.subdivision = subdivision;
    const auto steps = gridSteps (timeSignature, subdivision);
    if (steps == 0) return g;
    for (const auto p : { Piece::Kick, Piece::Snare, Piece::ClosedHat, Piece::OpenHat })
        g.rows.push_back (GridRow{ p, std::vector<Cell> (steps, Cell::Off) });
    return g;
}

GridStyleResult styleFromGrid (const StyleGrid& grid, const std::string& id, const std::string& displayName,
                               const std::vector<std::string>& suggestedPersonas)
{
    GridStyleResult r;
    const auto steps = gridSteps (grid.timeSignature, grid.subdivision);
    if (steps == 0)
    {
        r.error = GridError::BadMeter;
        return r;
    }
    StyleDef s;
    s.id = id;
    s.displayName = displayName;
    s.family = "My styles";
    s.timeSignature = grid.timeSignature;
    s.supportedTimeSignatures = { grid.timeSignature };
    s.subdivision = grid.subdivision;
    s.swing = 0.0f;
    s.suggestedPersonas = suggestedPersonas;
    std::vector<Piece> seen;
    for (const auto& row : grid.rows)
    {
        if (row.cells.size() != steps)
        {
            r.error = GridError::WrongLength;
            return r;
        }
        if (std::find (seen.begin(), seen.end(), row.piece) != seen.end())
        {
            r.error = GridError::DuplicateRow;
            return r;
        }
        seen.push_back (row.piece);
        if (std::all_of (row.cells.begin(), row.cells.end(), [] (Cell c) { return c == Cell::Off; })) continue;
        Lane lane;
        lane.piece = row.piece;
        lane.limb = limbDefault (row.piece);
        lane.velocity = velocityOf (row.piece);
        lane.velJitter = 0.1f;
        lane.weights.reserve (row.cells.size());
        for (const auto c : row.cells)
            lane.weights.push_back (c == Cell::Always ? kAlways : c == Cell::Sometimes ? kSometimes : 0.0f);
        s.lanes.push_back (std::move (lane));
    }
    if (s.lanes.empty())
    {
        r.error = GridError::Silent;
        return r;
    }
    // The fills of an imported style: the snare and the toms.
    s.fillRules.lengthBars = 1;
    s.fillRules.density = 0.5f;
    s.fillRules.pieces = { Piece::Snare, Piece::HighTom, Piece::LowTom, Piece::FloorTom };
    r.style = std::move (s);
    return r;
}

std::optional<StyleGrid> gridFromStyle (const StyleDef& style)
{
    const auto steps = gridSteps (style.timeSignature, style.subdivision);
    if (steps == 0) return std::nullopt;
    StyleGrid g;
    g.timeSignature = style.timeSignature;
    g.subdivision = style.subdivision;
    std::map<Piece, std::size_t> at; // a piece's row
    for (const auto& lane : style.lanes)
    {
        if (lane.weights.size() != steps) return std::nullopt;
        auto it = at.find (lane.piece);
        if (it == at.end())
        {
            it = at.emplace (lane.piece, g.rows.size()).first;
            g.rows.push_back (GridRow{ lane.piece, std::vector<Cell> (steps, Cell::Off) });
        }
        auto& cells = g.rows[it->second].cells;
        for (std::size_t i = 0; i < steps; ++i)
        {
            const float w = lane.weights[i];
            const Cell c = w >= kAlwaysFrom ? Cell::Always : w >= kSometimesFrom ? Cell::Sometimes : Cell::Off;
            if (static_cast<int> (c) > static_cast<int> (cells[i])) cells[i] = c;
        }
    }
    return g;
}

} // namespace dp
