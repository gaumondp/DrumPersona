// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/bar_rows.hpp"

#include "dp_model/output_layout.hpp"

#include <algorithm>
#include <set>

namespace dp
{
namespace
{
/** @return the place of a row: its family first, then the piece (toms high to low). */
int rank (Piece p)
{
    int family = 7;
    switch (pieceFamilyOf (p))
    {
        case PieceFamily::Cymbals:    family = 0; break;
        case PieceFamily::HiHat:      family = 1; break;
        case PieceFamily::Snare:      family = 2; break;
        case PieceFamily::Toms:       family = 3; break;
        case PieceFamily::Kick:       family = 4; break;
        case PieceFamily::HandDrums:  family = 5; break;
        case PieceFamily::Percussion: family = 6; break;
        case PieceFamily::Other:      family = 7; break;
    }
    int within = static_cast<int> (p);
    if (p >= Piece::Rototom1 && p <= Piece::Rototom4) within -= 1000; // the rototoms sit above the toms
    if (p == Piece::Crash1) within = -2000;                            // the everyday crash first
    if (p == Piece::PedalHat) within = 1000;                           // the foot under the hand
    return family * 100000 + within + 5000;
}
} // namespace

std::vector<Piece> barLabRows (const std::vector<Piece>& played, const KitDef* kit, bool all, bool percussion)
{
    std::set<Piece> rows;
    for (Piece p : played) rows.insert (rowOf (p));
    if (! percussion)
        for (Piece p : { Piece::Crash1, Piece::ClosedHat, Piece::PedalHat, Piece::Snare, Piece::Kick }) rows.insert (p);
    if (kit)
        for (const auto& k : kit->pieces)
            if (all || percussion || pieceFamilyOf (k.piece) == PieceFamily::Toms) rows.insert (rowOf (k.piece));
    std::vector<Piece> out (rows.begin(), rows.end());
    std::sort (out.begin(), out.end(), [] (Piece a, Piece b) { return rank (a) < rank (b); });
    return out;
}
} // namespace dp
