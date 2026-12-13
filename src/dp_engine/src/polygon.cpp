// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_engine/polygon.hpp"

#include <cmath>

namespace dp
{

std::vector<Point> polygonCorners (int beats, Point centre, float radius)
{
    std::vector<Point> corners;
    if (beats < 1) return corners;
    corners.reserve ((std::size_t) beats);
    if (beats == 2)
    {
        corners.push_back ({ centre.x, centre.y - radius });
        corners.push_back ({ centre.x, centre.y + radius });
        return corners;
    }
    const double pi = 3.14159265358979323846;
    for (int i = 0; i < beats; ++i)
    {
        // Angle 0 points up; sin gives the clockwise x, -cos the downward-y of "up".
        const double a = 2.0 * pi * i / beats;
        corners.push_back ({ centre.x + radius * (float) std::sin (a), centre.y - radius * (float) std::cos (a) });
    }
    return corners;
}

Point pointAlong (const std::vector<Point>& corners, double u)
{
    if (corners.empty()) return {};
    const double n = (double) corners.size();
    u = std::fmod (u, n);
    if (u < 0.0) u += n;
    const auto i = (std::size_t) u;
    const float f = (float) (u - (double) i);
    const Point& a = corners[i % corners.size()];
    const Point& b = corners[(i + 1) % corners.size()];
    return { a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f };
}

} // namespace dp
