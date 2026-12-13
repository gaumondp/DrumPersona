// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_compose/grid.hpp"
#include "dp_time/time.hpp"

using namespace dp;

TEST_CASE ("BeatGrouping validates and yields accent ticks", "[grid]")
{
    BeatGrouping g{ { 2, 2, 3 } }; // 7/8
    REQUIRE (g.isValidFor (7));
    REQUIRE_FALSE (g.isValidFor (6));
    REQUIRE_FALSE (BeatGrouping{ {} }.isValidFor (7));
    // ticks_per_beat = 2 (14 ticks / 7 beats) -> group starts at 0, 4, 8.
    const auto acc = g.accentTicks (2);
    REQUIRE (acc == std::vector<std::uint16_t>{ 0, 4, 8 });
}

TEST_CASE ("barGrid: 4/4 regular grid", "[grid]")
{
    auto g = barGrid (4, 4, 16, nullptr);
    REQUIRE (g.has_value());
    REQUIRE (g->ticksPerBar == 16);
    REQUIRE (g->ticksPerBeat == 4);
    REQUIRE (g->accents == std::vector<std::uint16_t>{ 0, 4, 8, 12 });
}

TEST_CASE ("barGrid: 7/8 with a grouping", "[grid]")
{
    const std::vector<std::uint8_t> grouping{ 2, 2, 3 };
    auto g = barGrid (7, 8, 16, &grouping);
    REQUIRE (g.has_value());
    REQUIRE (g->ticksPerBar == 14);     // 7/8 at subdivision 16
    REQUIRE (g->accents == std::vector<std::uint16_t>{ 0, 4, 8 });
}

TEST_CASE ("barGrid: an asymmetric meter without a grouping is rejected", "[grid]")
{
    REQUIRE_FALSE (barGrid (7, 8, 16, nullptr).has_value());
    REQUIRE_FALSE (isAsymmetric (4));
    REQUIRE (isAsymmetric (7));
    REQUIRE (isAsymmetric (5));
}

TEST_CASE ("groupingFor keeps a fitting grouping, else the odd-meter default", "[grid]")
{
    const std::vector<std::uint8_t> sevenEight{ 2, 2, 3 };
    // The style's own grouping, in its own meter.
    CHECK (groupingFor (7, &sevenEight) == sevenEight);
    // A 7/8 style's grouping cannot group a 4/4 bar: no grouping (even meter).
    CHECK_FALSE (groupingFor (4, &sevenEight).has_value());
    // ...nor a 5/x bar: the common default instead (2+3).
    CHECK (groupingFor (5, &sevenEight) == std::vector<std::uint8_t>{ 2, 3 });
    CHECK (groupingFor (7, nullptr) == sevenEight);
    CHECK_FALSE (groupingFor (6, nullptr).has_value());
    // Whatever it returns builds a grid.
    for (std::uint8_t n = 1; n <= 18; ++n)
    {
        const auto g = groupingFor (n, &sevenEight);
        CHECK (barGrid (n, 8, 16, g ? &*g : nullptr).has_value());
    }
}
