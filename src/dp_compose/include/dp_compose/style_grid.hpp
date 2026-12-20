// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The style grid: a step grid (one row per piece, three states per cell) that is written as a
// style, and a style that is read back as a grid. PURE -- no file I/O, no JUCE.
//
// A grid is the natural editor of a style: a style's lanes already are rows of weights, one per
// step of the bar. A cell is Always (weight 1), Sometimes (weight 0.5: the bar-to-bar variety
// that keeps a style from being a loop) or Off. The drummer brings the rest (dynamics, ghost
// notes, fills); the style's velocity range is the same on every step.

#include "dp_model/def.hpp"
#include "dp_model/domain.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dp
{

/** What a cell of the grid does. */
enum class Cell : std::uint8_t
{
    Off,
    Sometimes, ///< weight 0.5: it plays in about half the bars
    Always     ///< weight 1
};

/** One piece's cells over the bar. */
struct GridRow
{
    Piece piece{};
    std::vector<Cell> cells; ///< one per step of the bar

    bool operator== (const GridRow& o) const noexcept { return piece == o.piece && cells == o.cells; }
};

/** The grid: its signature, its resolution and its rows (a piece once). */
struct StyleGrid
{
    std::pair<std::uint8_t, std::uint8_t> timeSignature{ 4, 4 };
    std::uint16_t subdivision{ 16 }; ///< steps per whole note: 16 straight sixteenths, 12 triplets
    std::vector<GridRow> rows;

    bool operator== (const StyleGrid& o) const noexcept
    { return timeSignature == o.timeSignature && subdivision == o.subdivision && rows == o.rows; }
};

/**
 * @param timeSignature numerator and denominator.
 * @param subdivision steps per whole note.
 * @return the steps in one bar, or 0 when the signature is not one or the bar is not a whole number of steps.
 */
std::uint16_t gridSteps (std::pair<std::uint8_t, std::uint8_t> timeSignature, std::uint16_t subdivision) noexcept;

/**
 * @param timeSignature numerator and denominator.
 * @param subdivision steps per whole note.
 * @return a grid to start from: kick, snare, closed and open hi-hat, every cell off (no rows when the bar has no steps).
 */
StyleGrid emptyGrid (std::pair<std::uint8_t, std::uint8_t> timeSignature, std::uint16_t subdivision);

/** Why a grid is not written as a style. */
enum class GridError
{
    None,
    BadMeter,     ///< the signature does not divide into steps
    WrongLength,  ///< a row has not one cell per step
    DuplicateRow, ///< a piece has two rows
    Silent        ///< no cell plays
};

struct GridStyleResult
{
    StyleDef style;
    GridError error{ GridError::None };
};

/**
 * Write a grid as a style: one lane per row with a cell on, the family "My styles", the grid's
 * signature as the only one it declares, the fills of an imported style.
 * @param grid the grid.
 * @param id the style's id (a short uuid, made by the caller).
 * @param displayName the style's name.
 * @param suggestedPersonas the drummers it is suggested with (ids).
 * @return the style, or why there is none.
 */
GridStyleResult styleFromGrid (const StyleGrid& grid, const std::string& id, const std::string& displayName,
                               const std::vector<std::string>& suggestedPersonas);

/** What the user keeps: whole rows, and single cells (a piece and its step). */
struct GridLocks
{
    std::vector<Piece> rows;
    std::vector<std::pair<Piece, std::uint16_t>> cells;

    /** @return whether the cell of `piece` at `step` is kept. */
    bool locked (Piece piece, std::uint16_t step) const noexcept;
};

/** How a grid is drawn again. */
struct GenerateOptions
{
    float distance{ 0.5f };      ///< 0..1: the share of the unlocked cells drawn again (0 = the base)
    std::uint64_t seed{ 1 };     ///< the same seed on the same base draws the same grid
    GridLocks locks;
    std::vector<Piece> kit;      ///< the pieces the kit plays; a row of another piece is left as it was (empty = all)
};

/**
 * Draw a base grid again: `distance` of its unlocked cells are drawn from the odds of a groove
 * (the downbeat kick, the backbeat snare, the hi-hat on the beats and their halves, ghosts rare),
 * the rest and the locked ones stay. Then the rules a groove keeps: a kick and a snare (a row is
 * added if the base has none; a locked row stays as the user left it), a density within 0.6 to 1.5
 * times the base's, only the kit's pieces. At distance 0 it is the base, unchanged. Deterministic
 * (dp::Rng), the same on every platform.
 * @param base the grid to start from.
 * @param options distance, seed, locks, kit.
 * @return the new grid.
 */
StyleGrid generateGrid (const StyleGrid& base, const GenerateOptions& options);

/**
 * Read a style as a grid: its lanes' base weights (not its patterns or variants), a weight of 0.75
 * or more as Always, 0.25 or more as Sometimes, else Off. Two lanes of one piece are one row, the
 * stronger weight of each step winning. A lane of ghost notes only (every weight under 0.25) is a
 * row with every cell Off: the grid shows it, and styleFromGrid does not write it.
 * @param style the style.
 * @return the grid, or nothing when a lane does not have one weight per step.
 */
std::optional<StyleGrid> gridFromStyle (const StyleDef& style);

} // namespace dp
