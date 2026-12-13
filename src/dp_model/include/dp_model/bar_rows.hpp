// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The rows of the Bar Lab: one per piece, the hand's hi-hat on one row whatever its opening.

#include "dp_model/def.hpp"
#include "dp_model/domain.hpp"

#include <vector>

namespace dp
{
/**
 * The row a piece is drawn on: itself, but the half open and open hi-hat are on the closed
 * hi-hat's row (the glyph tells the opening). The foot has its own row (PedalHat).
 * @param p a piece.
 * @return the row's piece.
 */
constexpr Piece rowOf (Piece p) noexcept
{ return p == Piece::HalfOpenHat || p == Piece::OpenHat ? Piece::ClosedHat : p; }

/**
 * The rows the Bar Lab shows, in order: cymbals, hi-hat, foot, snares, toms high to low, kicks,
 * hand drums, percussion. The drums show the everyday pieces (crash, hi-hat, foot, snare, kick),
 * the kit's toms and every row that plays; the percussion shows the kit's pieces and what plays.
 * @param played the pieces the bar plays.
 * @param kit the layer's kit, or nullptr.
 * @param all every piece of the kit too ("+ more pieces").
 * @param percussion the percussion layer.
 * @return the rows, each once.
 */
std::vector<Piece> barLabRows (const std::vector<Piece>& played, const KitDef* kit, bool all, bool percussion);
} // namespace dp
