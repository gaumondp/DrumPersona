// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_model/surface.hpp"

#include <algorithm>
#include <cstdlib>
#include <numeric>

using namespace dp;

TEST_CASE ("a flat grey image has no relief, whatever its grey", "[surface]")
{
    for (const std::uint8_t grey : { 0, 90, 180, 255 })
    {
        const auto r = reliefFromGrey (std::vector<std::uint8_t> (64, grey));
        REQUIRE (r.size() == 64);
        for (const int v : r) CHECK (v == 0);
    }
}

TEST_CASE ("relief is signed alpha: lighter than the average lightens, darker darkens", "[surface]")
{
    // Half black, half white: the average is mid grey, each half is a full-strength overlay.
    std::vector<std::uint8_t> grey (100, 0);
    std::fill (grey.begin() + 50, grey.end(), 255);
    const auto r = reliefFromGrey (grey);
    CHECK (r.front() <= -250);
    CHECK (r.back() >= 250);
    for (const int v : r) CHECK (std::abs (v) <= 255);
}

TEST_CASE ("the average of the relief is zero, so a surface keeps the colour the theme gives it", "[surface]")
{
    // A dark image with a few bright lines (like the smudges map): its own average is far from mid grey.
    std::vector<std::uint8_t> grey (1000, 90);
    for (std::size_t i = 0; i < grey.size(); i += 37) grey[i] = 230;
    for (std::size_t i = 5; i < grey.size(); i += 53) grey[i] = 20;
    const auto r = reliefFromGrey (grey);
    const double mean = std::accumulate (r.begin(), r.end(), 0.0) / (double) r.size();
    CHECK (std::abs (mean) < 2.0); // of 255
    // The bright lines lighten, the rest is a little darker than the average: the relief is not all zero.
    CHECK (r[0] > 0);
    CHECK (std::any_of (r.begin(), r.end(), [] (int v) { return v < 0; }));
}

TEST_CASE ("an empty image gives an empty relief", "[surface]") { CHECK (reliefFromGrey ({}).empty()); }
