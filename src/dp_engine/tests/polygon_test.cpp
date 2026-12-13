// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "dp_engine/polygon.hpp"

#include <cmath>

using namespace dp;
using Catch::Approx;

namespace
{
constexpr float kR = 100.0f;
const Point kC{ 50.0f, 60.0f };
float dist (const Point& a, const Point& b) { return std::hypot (a.x - b.x, a.y - b.y); }
} // namespace

TEST_CASE ("polygon: corner 1 is at the top, the rest go clockwise on screen", "[polygon]")
{
    const auto c = polygonCorners (4, kC, kR);
    REQUIRE (c.size() == 4);
    CHECK (c[0].x == Approx (50.0f));
    CHECK (c[0].y == Approx (60.0f - kR)); // screen y grows downward: the top is the smaller y
    CHECK (c[1].x == Approx (50.0f + kR)); // the right
    CHECK (c[1].y == Approx (60.0f).margin (1e-3));
    CHECK (c[2].y == Approx (60.0f + kR)); // the bottom
    CHECK (c[3].x == Approx (50.0f - kR)); // the left
}

TEST_CASE ("polygon: every corner is on the circle, the sides are equal", "[polygon]")
{
    for (const int n : { 3, 5, 7, 12, 17 })
    {
        const auto c = polygonCorners (n, kC, kR);
        REQUIRE ((int) c.size() == n);
        const float side = dist (c[0], c[1]);
        for (int i = 0; i < n; ++i)
        {
            CHECK (dist (c[(std::size_t) i], kC) == Approx (kR));
            CHECK (dist (c[(std::size_t) i], c[(std::size_t) ((i + 1) % n)]) == Approx (side));
        }
    }
}

TEST_CASE ("polygon: two beats make a vertical segment, top then bottom", "[polygon]")
{
    const auto c = polygonCorners (2, kC, kR);
    REQUIRE (c.size() == 2);
    CHECK (c[0].x == Approx (50.0f));
    CHECK (c[0].y == Approx (60.0f - kR));
    CHECK (c[1].x == Approx (50.0f));
    CHECK (c[1].y == Approx (60.0f + kR));
}

TEST_CASE ("polygon: one beat is a single point, none is empty", "[polygon]")
{
    CHECK (polygonCorners (1, kC, kR).size() == 1);
    CHECK (polygonCorners (0, kC, kR).empty());
    CHECK (polygonCorners (-3, kC, kR).empty());
}

TEST_CASE ("pointAlong: whole beats are corners, halves are side midpoints", "[polygon]")
{
    const auto c = polygonCorners (5, kC, kR);
    for (int i = 0; i < 5; ++i)
    {
        const Point p = pointAlong (c, (double) i);
        CHECK (p.x == Approx (c[(std::size_t) i].x));
        CHECK (p.y == Approx (c[(std::size_t) i].y));
    }
    const Point mid = pointAlong (c, 1.5);
    CHECK (mid.x == Approx ((c[1].x + c[2].x) / 2.0f));
    CHECK (mid.y == Approx ((c[1].y + c[2].y) / 2.0f));
}

TEST_CASE ("pointAlong: the last side closes on corner 1, and the position wraps", "[polygon]")
{
    const auto c = polygonCorners (7, kC, kR);
    const Point lastHalf = pointAlong (c, 6.5);
    CHECK (lastHalf.x == Approx ((c[6].x + c[0].x) / 2.0f));
    CHECK (lastHalf.y == Approx ((c[6].y + c[0].y) / 2.0f));
    const Point wrapped = pointAlong (c, 7.25);
    const Point again = pointAlong (c, 0.25);
    CHECK (wrapped.x == Approx (again.x));
    CHECK (wrapped.y == Approx (again.y));
    const Point negative = pointAlong (c, -0.5); // before the downbeat = the end of the last side
    CHECK (negative.x == Approx (lastHalf.x));
    CHECK (negative.y == Approx (lastHalf.y));
}

TEST_CASE ("pointAlong: the two-beat segment goes there and back", "[polygon]")
{
    const auto c = polygonCorners (2, kC, kR);
    const Point down = pointAlong (c, 0.5); // halfway to the bottom
    CHECK (down.x == Approx (50.0f));
    CHECK (down.y == Approx (60.0f));
    const Point back = pointAlong (c, 1.5); // halfway back up
    CHECK (back.y == Approx (60.0f));
    CHECK (pointAlong (c, 1.0).y == Approx (60.0f + kR));
    CHECK (pointAlong (c, 2.0).y == Approx (60.0f - kR));
}

TEST_CASE ("pointAlong: an empty polygon gives the origin, one beat stays put", "[polygon]")
{
    CHECK (pointAlong ({}, 3.0).x == Approx (0.0f));
    const auto one = polygonCorners (1, kC, kR);
    CHECK (pointAlong (one, 0.7).y == Approx (one[0].y));
}
