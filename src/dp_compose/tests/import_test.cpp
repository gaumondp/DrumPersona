// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_compose/import.hpp"

#include <tuple>
#include <vector>

using namespace dp;
using Note = std::tuple<std::uint32_t, std::uint8_t, std::uint8_t>;

TEST_CASE ("gmToPiece maps the GM drum map", "[import]")
{
    REQUIRE (gmToPiece (36)->first == Piece::Kick);
    REQUIRE (gmToPiece (38)->first == Piece::Snare);
    REQUIRE (gmToPiece (42)->first == Piece::ClosedHat);
    REQUIRE (gmToPiece (46)->first == Piece::OpenHat);
    // Two GM notes fold onto one piece (ride 51 and 59).
    REQUIRE (gmToPiece (51)->first == Piece::Ride);
    REQUIRE (gmToPiece (59)->first == Piece::Ride);
    // Note 60 is High Bongo (a drum piece here); 20 is not in the drum map.
    REQUIRE (gmToPiece (60).has_value());
    REQUIRE (! gmToPiece (20).has_value());
}

TEST_CASE ("styleFromMidi folds a 4/4 backbeat into weights", "[import]")
{
    // ppq 480, 4/4 -> ticks/bar = 1920, 16 steps/bar -> 120 ticks/step.
    const std::uint32_t ppq = 480;
    // Two bars of: kick on beats 1&3, snare on 2&4, closed hat every 8th.
    std::vector<Note> notes;
    for (int bar = 0; bar < 2; ++bar)
    {
        const std::uint32_t b = (std::uint32_t) bar * 1920;
        notes.push_back ({ b + 0, 36, 100 });   // kick step 0
        notes.push_back ({ b + 960, 36, 100 });   // kick step 8
        notes.push_back ({ b + 480, 38, 110 });   // snare step 4
        notes.push_back ({ b + 1440, 38, 110 });   // snare step 12
        for (int s = 0; s < 16; s += 2) notes.push_back ({ b + (std::uint32_t) s * 120, 42, 70 }); // hat on even steps
    }
    auto r = styleFromMidi (notes, ppq, 4, 4, "imp", "Imported");
    REQUIRE (r.error == ImportError::None);
    REQUIRE (r.style.timeSignature == std::make_pair<std::uint8_t, std::uint8_t> (4, 4));
    REQUIRE (r.style.subdivision == 16);
    // A lane per piece present.
    auto laneFor = [&] (Piece p) -> const Lane* {
        for (auto& l : r.style.lanes)
            if (l.piece == p) return &l;
        return nullptr;
    };
    REQUIRE (laneFor (Piece::Kick) != nullptr);
    REQUIRE (laneFor (Piece::Snare) != nullptr);
    REQUIRE (laneFor (Piece::ClosedHat) != nullptr);
    // Weights = hits/bars: kick hit both bars on step 0 -> 2/2 = 1.0.
    REQUIRE (laneFor (Piece::Kick)->weights.size() == 16);
    REQUIRE (laneFor (Piece::Kick)->weights[0] == 1.0f);
    REQUIRE (laneFor (Piece::Snare)->weights[4] == 1.0f);
    REQUIRE (laneFor (Piece::Kick)->weights[1] == 0.0f);
}

TEST_CASE ("styleFromMidi rejects empty and non-drum input", "[import]")
{
    REQUIRE (styleFromMidi ({}, 480, 4, 4, "x", "X").error == ImportError::Empty);
    std::vector<Note> melodic{ { 0, 20, 100 }, { 240, 21, 100 } }; // no GM drums
    REQUIRE (styleFromMidi (melodic, 480, 4, 4, "x", "X").error == ImportError::NoPercussion);
    REQUIRE (styleFromMidi ({ { 0, 36, 100 } }, 0, 4, 4, "x", "X").error == ImportError::BadPpq);
}
