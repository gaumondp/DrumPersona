// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Geometry of the rhythm visualizer: one regular polygon per signature, one
// corner per beat. Pure C++ (no JUCE), so the shapes are tested headless and
// the plugin only draws them.

#include <vector>

namespace dp
{

// A point in screen space: x grows rightward, y grows DOWNWARD.
struct Point
{
    float x{ 0.0f };
    float y{ 0.0f };
};

/**
 * The corners of the regular polygon of a bar with `beats` beats. Corner 0
 * (the downbeat) is at the top; the others follow clockwise on screen.
 * Two beats make a vertical segment, top then bottom; one beat is the top
 * point alone.
 * @param beats the number of beats (the signature's numerator).
 * @param centre the middle of the polygon.
 * @param radius the distance from the middle to each corner.
 * @return the corners in beat order, empty when beats < 1.
 */
std::vector<Point> polygonCorners (int beats, Point centre, float radius);

/**
 * The point at beat position `u` along the perimeter: whole numbers are the
 * corners, the fraction walks the side to the next corner, and the last side
 * closes on corner 0 (two beats therefore go there and back).
 * @param corners the corners from polygonCorners.
 * @param u the position in beats; it wraps, so -0.5 is the end of the last side.
 * @return the point, or the origin when `corners` is empty.
 */
Point pointAlong (const std::vector<Point>& corners, double u);

} // namespace dp
