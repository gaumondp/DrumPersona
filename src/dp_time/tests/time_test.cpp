// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_time/time.hpp"

using namespace dp;

TEST_CASE ("rejects invalid signatures", "[time]")
{
    REQUIRE_FALSE (TimeSignature::make (0, 4).has_value());
    REQUIRE_FALSE (TimeSignature::make (4, 3).has_value()); // 3 not a power of two
    REQUIRE (TimeSignature::make (4, 4).has_value());
    REQUIRE (TimeSignature::make (7, 8).has_value());
}

TEST_CASE ("ticksPerBar for common signatures", "[time]")
{
    REQUIRE (*TimeSignature::make (4, 4)->ticksPerBar (16) == 16);
    REQUIRE (*TimeSignature::make (3, 4)->ticksPerBar (16) == 12);
    REQUIRE (*TimeSignature::make (7, 8)->ticksPerBar (16) == 14);
}

TEST_CASE ("midiTicksPerBar", "[time]")
{
    REQUIRE (*TimeSignature::make (4, 4)->midiTicksPerBar() == 4 * kPPQ);
    REQUIRE (*TimeSignature::make (7, 8)->midiTicksPerBar() == 7 * kPPQ / 2);
}

TEST_CASE ("tickToMidi maps the grid to PPQ", "[time]")
{
    auto s = *TimeSignature::make (4, 4);
    const auto tpb = *s.ticksPerBar (16);       // 16
    const auto mtpb = *s.midiTicksPerBar();     // 4*PPQ
    REQUIRE (*tickToMidi (0, tpb, mtpb) == 0);
    REQUIRE (*tickToMidi (4, tpb, mtpb) == kPPQ);     // beat 2
    REQUIRE (*tickToMidi (8, tpb, mtpb) == 2 * kPPQ);
    REQUIRE_FALSE (tickToMidi (16, tpb, mtpb).has_value()); // out of range
}

TEST_CASE ("beat grouping 7/8 accents", "[time]")
{
    BeatGrouping g{ { 2, 2, 3 } };
    REQUIRE (g.isValidFor (7));
    REQUIRE_FALSE (g.isValidFor (8));
    // On an eighth grid (1 tick per eighth), accents at 0, 2, 4.
    REQUIRE (g.accentTicks (1) == std::vector<std::uint16_t>{ 0, 2, 4 });
}

TEST_CASE ("x/4 (1..9) and x/8 (1..18) are constructible", "[time]")
{
    for (std::uint8_t x = 1; x <= 9; ++x) REQUIRE (TimeSignature::make (x, 4).has_value());
    for (std::uint8_t x = 1; x <= 18; ++x) REQUIRE (TimeSignature::make (x, 8).has_value());
}
