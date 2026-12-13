// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// One bit per piece, past 64 pieces: the plain mask and the lock-free one the audio thread shares.
#include "dp_model/piece_mask.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace dp;

namespace
{
/**
 * A piece past the 64th ordinal, the place the percussion slots take.
 * @param i ordinal.
 * @return the piece.
 */
Piece at (int i) { return static_cast<Piece> (i); }
} // namespace

TEST_CASE ("a piece mask holds one bit per piece past the 64th", "[mask]")
{
    PieceMask m;
    CHECK_FALSE (m.any());
    m.set (Piece::Kick);
    m.set (at (63));
    m.set (at (64));
    m.set (at (127));
    CHECK (m.test (Piece::Kick));
    CHECK (m.test (at (63)));
    CHECK (m.test (at (64)));
    CHECK (m.test (at (127)));
    CHECK_FALSE (m.test (at (65)));
    CHECK (m.count() == 4);

    m.set (at (64), false);
    CHECK_FALSE (m.test (at (64)));
    CHECK (m.test (at (63))); // the neighbour in the other word stays

    PieceMask other;
    other.set (at (127));
    other.set (Piece::Snare);
    CHECK ((m & other).count() == 1);
    CHECK ((m | other).count() == 4);
    CHECK ((~PieceMask{}).test (at (100)));
    CHECK (PieceMask::all().test (at (127)));
    CHECK (PieceMask::all().count() == PieceMask::kBits);
    CHECK ((m & ~m).count() == 0);
    CHECK (m == m);
    CHECK_FALSE (m == other);
}

TEST_CASE ("the shared piece mask is lock-free and loses no bit when it is taken", "[mask][rt]")
{
    STATIC_REQUIRE (AtomicPieceMask::kLockFree);
    AtomicPieceMask shared;
    shared.set (Piece::Snare);
    shared.set (at (70));
    CHECK (shared.test (at (70)));
    CHECK (shared.load().count() == 2);

    const PieceMask taken = shared.exchangeClear();
    CHECK (taken.test (Piece::Snare));
    CHECK (taken.test (at (70)));
    CHECK_FALSE (shared.load().any()); // taken means cleared

    shared.set (at (90));
    shared.set (at (90), false);
    CHECK_FALSE (shared.test (at (90)));
}
