// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_compose/feel.hpp"

#include <cmath>

using namespace dp;

TEST_CASE ("feel: pink noise differs from white", "[feel]")
{
    Rng seed (42);
    auto pink = microTimingSeries (2048, 15.0f, 0.0f, seed);

    Rng wrng (7);
    std::vector<float> white;
    white.reserve (2048);
    for (int i = 0; i < 2048; ++i) white.push_back (wrng.range (-1.0f, 1.0f) * 15.0f);

    const float pinkAc = autocorrelationLag1 (pink);
    const float whiteAc = autocorrelationLag1 (white);
    INFO ("pinkAc=" << pinkAc << " whiteAc=" << whiteAc);
    // Pink noise has markedly higher positive lag-1 autocorrelation.
    REQUIRE (pinkAc > whiteAc + 0.15f);
}

TEST_CASE ("feel: zero std is grid-perfect with pocket", "[feel]")
{
    Rng seed (1);
    auto s = microTimingSeries (16, 0.0f, 8.0f, seed);
    for (float x : s) REQUIRE (std::abs (x - 8.0f) < 1e-6f);
}
