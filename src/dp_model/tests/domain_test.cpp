// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_model/domain.hpp"

using namespace dp;

TEST_CASE ("Piece round-trips through its canonical string", "[domain]")
{
    for (int i = 0; i < kNumPieces; ++i)
    {
        const auto p = static_cast<Piece> (i);
        const auto name = toString (p);
        REQUIRE_FALSE (name.empty());
        const auto back = pieceFromString (name);
        REQUIRE (back.has_value());
        REQUIRE (*back == p);
    }
}

TEST_CASE ("fromString rejects an unknown value (validation)", "[domain]")
{
    REQUIRE_FALSE (pieceFromString ("NotAPiece").has_value());
    REQUIRE_FALSE (sectionKindFromString ("Prechorus").has_value()); // case-sensitive
    REQUIRE_FALSE (rudimentKindFromString ("").has_value());
    REQUIRE_FALSE (limbFromString ("Tail").has_value());
}

TEST_CASE ("gmNote matches General MIDI for key pieces", "[domain]")
{
    REQUIRE (gmNote (Piece::Kick) == 36);
    REQUIRE (gmNote (Piece::Snare) == 38);
    REQUIRE (gmNote (Piece::ClosedHat) == 42);
    REQUIRE (gmNote (Piece::Triangle) == 81);
    REQUIRE (gmNote (Piece::HandClap) == 39);
    REQUIRE (gmNote (Piece::Kick2) == 35);
}

TEST_CASE ("exactly 11 rudiments are active in v1", "[domain]")
{
    int active = 0;
    for (int i = 0; i <= static_cast<int> (RudimentKind::TripleRatamacue); ++i)
        if (isActive (static_cast<RudimentKind> (i))) ++active;
    REQUIRE (active == 11);
    REQUIRE (isActive (RudimentKind::SingleStrokeRoll));
    REQUIRE_FALSE (isActive (RudimentKind::Pataflafla));
    REQUIRE_FALSE (isActive (RudimentKind::TripleRatamacue));
}

TEST_CASE ("SectionKind and Category round-trip", "[domain]")
{
    REQUIRE (*sectionKindFromString ("Chorus") == SectionKind::Chorus);
    REQUIRE (toString (SectionKind::Generic) == "Generic");
    REQUIRE (*categoryFromString ("Inspired") == Category::Inspired);
}

TEST_CASE ("every part kind has a name that reads back, the three new ones included", "[domain][kinds]")
{
    CHECK (kNumSectionKinds == 12);
    for (int k = 0; k < kNumSectionKinds; ++k)
    {
        const auto kind = (SectionKind) k;
        INFO (k);
        REQUIRE_FALSE (toString (kind).empty());
        CHECK (sectionKindFromString (toString (kind)) == kind);
    }
    CHECK (sectionKindFromString ("Interlude") == SectionKind::Interlude);
    CHECK (sectionKindFromString ("Transition") == SectionKind::Transition);
    CHECK (sectionKindFromString ("StopTime") == SectionKind::StopTime);
    CHECK (SectionKind::Generic == (SectionKind) (kNumSectionKinds - 1)); // "Other" stays last in the menu
}

TEST_CASE ("the percussion slots come after the drum pieces", "[domain][slots]")
{
    CHECK (kNumDrumPieces == 43);
    CHECK (kNumPieces == kNumDrumPieces + kHandDrums * kDrumSounds + kPercSlots * kPercSounds);
    CHECK (kNumPieces == 75);
    CHECK ((int) Piece::BrushSweep == kNumDrumPieces - 1); // the last drum piece
    CHECK ((int) Piece::HandDrum1Bass == kNumDrumPieces);
    CHECK (toString (Piece::HandDrum1Bass) == "HandDrum1Bass");
    CHECK (toString (Piece::Perc8Alt) == "Perc8Alt");
    CHECK ((int) Piece::Perc8Alt == kNumPieces - 1);

    for (int i = 0; i < kNumDrumPieces; ++i) CHECK_FALSE (isSlotPiece ((Piece) i));
    for (int i = kNumDrumPieces; i < kNumPieces; ++i) CHECK (isSlotPiece ((Piece) i));
}

TEST_CASE ("the half-open hi-hat, the 2nd ride, the rototoms and the brush sweep: their names and notes",
           "[domain][pieces]")
{
    // A General MIDI note each, so a General MIDI module plays something near: the half-open hat
    // on the open one, the 2nd ride on GM's Ride Cymbal 2, the rototoms on the high toms, the
    // sweep on GM2's brush swirl. A brush tap is no piece: the snare with Articulation::Brush.
    const std::pair<Piece, std::uint8_t> notes[] = { { Piece::HalfOpenHat, 46 }, { Piece::Ride2, 59 },
                                                     { Piece::Rototom1, 50 },    { Piece::Rototom2, 48 },
                                                     { Piece::Rototom3, 47 },    { Piece::Rototom4, 45 },
                                                     { Piece::BrushSweep, 40 } };
    CHECK_FALSE (pieceFromString ("BrushTap").has_value());
    CHECK (articulationFromString ("Mallet") == Articulation::Mallet);
    CHECK (toString (Articulation::Mallet) == "Mallet");
    CHECK (isStickArticulation (Articulation::Brush));
    CHECK_FALSE (isStickArticulation (Articulation::Flam));
    for (const auto& [p, note] : notes)
    {
        INFO (toString (p));
        CHECK (gmNote (p) == note);
        CHECK_FALSE (isSlotPiece (p));
        CHECK (pieceFromString (toString (p)) == p);
    }
    CHECK (toString (Piece::HalfOpenHat) == "HalfOpenHat");
    CHECK (toString (Piece::Rototom4) == "Rototom4");

    // General MIDI gives no key of their own to the half-open hat, the rototoms, the brushes and
    // the slots: a kit plays them only on a key it names (else another piece's sound would play).
    for (auto p : { Piece::HalfOpenHat, Piece::Rototom1, Piece::Rototom4, Piece::BrushSweep, Piece::HandDrum1Bass,
                    Piece::Perc8Alt })
    {
        INFO (toString (p));
        CHECK_FALSE (hasOwnGmKey (p));
    }
    for (auto p : { Piece::Kick, Piece::Snare2, Piece::Ride2, Piece::Sticks, Piece::LowFloorTom })
        CHECK (hasOwnGmKey (p));
}

TEST_CASE ("a slot piece is named by its drum or percussion and its sound, both ways", "[domain][slots]")
{
    CHECK (handDrumPiece (3, DrumSound::Slap) == Piece::HandDrum3Slap);
    CHECK (percPiece (5, PercSound::Alt) == Piece::Perc5Alt);
    for (int d = 1; d <= kHandDrums; ++d)
        for (auto s : { DrumSound::Bass, DrumSound::Open, DrumSound::Slap, DrumSound::Mute })
        {
            const auto of = handDrumOf (handDrumPiece (d, s));
            REQUIRE (of.has_value());
            CHECK (of->first == d);
            CHECK (of->second == s);
            CHECK_FALSE (percOf (handDrumPiece (d, s)).has_value());
        }
    for (int n = 1; n <= kPercSlots; ++n)
        for (auto s : { PercSound::Main, PercSound::Alt })
        {
            const auto of = percOf (percPiece (n, s));
            REQUIRE (of.has_value());
            CHECK (of->first == n);
            CHECK (of->second == s);
        }
    CHECK_FALSE (handDrumOf (Piece::CongaHigh).has_value());
    CHECK_FALSE (percOf (Piece::Cowbell).has_value());
}

TEST_CASE ("each slot sound has its own default note, above General MIDI (96-127)", "[domain][slots]")
{
    std::array<bool, 128> taken{};
    for (int i = kNumDrumPieces; i < kNumPieces; ++i)
    {
        const auto n = gmNote ((Piece) i);
        INFO (toString ((Piece) i));
        CHECK (n >= 96);
        CHECK (n <= 127);
        CHECK_FALSE (taken[n]);
        taken[n] = true;
    }
    CHECK (gmNote (Piece::HandDrum1Bass) == 96);
    CHECK (gmNote (Piece::HandDrum4Mute) == 111);
    CHECK (gmNote (Piece::Perc1Main) == 112);
    CHECK (gmNote (Piece::Perc8Alt) == 127);
}
