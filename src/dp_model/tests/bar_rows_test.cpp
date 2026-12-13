// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_model/bar_rows.hpp"

#include <algorithm>

using namespace dp;

TEST_CASE ("the hand's hi-hat is one row whatever its opening; the foot has its own", "[barlab][rows]")
{
    CHECK (rowOf (Piece::ClosedHat) == Piece::ClosedHat);
    CHECK (rowOf (Piece::HalfOpenHat) == Piece::ClosedHat);
    CHECK (rowOf (Piece::OpenHat) == Piece::ClosedHat);
    CHECK (rowOf (Piece::PedalHat) == Piece::PedalHat);
    CHECK (rowOf (Piece::Snare) == Piece::Snare);
    CHECK (rowOf (Piece::RideBell) == Piece::RideBell);
}

TEST_CASE ("the Bar Lab rows: the everyday pieces, the kit's toms and what plays, cymbals on top", "[barlab][rows]")
{
    KitDef kit;
    for (Piece p : { Piece::Kick, Piece::Snare, Piece::ClosedHat, Piece::PedalHat, Piece::OpenHat, Piece::HighTom,
                     Piece::FloorTom, Piece::Crash1, Piece::Ride, Piece::Cowbell })
        kit.pieces.emplace_back (p, (std::uint8_t) 36);

    const auto rows = barLabRows ({ Piece::Ride, Piece::OpenHat }, &kit, false, false);
    const std::vector<Piece> want{ Piece::Crash1, Piece::Ride,    Piece::ClosedHat, Piece::PedalHat,
                                   Piece::Snare,  Piece::HighTom, Piece::FloorTom,  Piece::Kick };
    CHECK (rows == want); // no cowbell: the kit has it, nothing plays it

    const auto all = barLabRows ({}, &kit, true, false); // "+ more pieces"
    CHECK (std::find (all.begin(), all.end(), Piece::Cowbell) != all.end());
    CHECK (std::count (all.begin(), all.end(), Piece::ClosedHat) == 1); // the open hat is on the hat's row

    // No kit: the everyday pieces and what plays.
    const auto bare = barLabRows ({ Piece::LowTom }, nullptr, false, false);
    const std::vector<Piece> wantBare{ Piece::Crash1, Piece::ClosedHat, Piece::PedalHat,
                                       Piece::Snare,  Piece::LowTom,    Piece::Kick };
    CHECK (bare == wantBare);
}

TEST_CASE ("the percussion's rows are its slots that the kit fills or that play", "[barlab][rows]")
{
    KitDef kit;
    kit.pieces.emplace_back (Piece::HandDrum1Bass, (std::uint8_t) 96, "Darbouka");
    kit.pieces.emplace_back (Piece::HandDrum1Open, (std::uint8_t) 97);
    kit.pieces.emplace_back (Piece::Perc1Main, (std::uint8_t) 112, "Shaker");
    const auto rows = barLabRows ({ Piece::Tambourine }, &kit, false, true);
    const std::vector<Piece> want{ Piece::HandDrum1Bass, Piece::HandDrum1Open, Piece::Tambourine, Piece::Perc1Main };
    CHECK (rows == want); // hand drums, then the percussions; no drum everyday piece
}
