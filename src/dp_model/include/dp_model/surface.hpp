// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The texture of a surface, as pure data. A theme names a grey image (a scratches map, a
// roughness map: any tileable grey picture); the plug-in turns each pixel into a signed alpha,
// painted white where the pixel is lighter than the picture's own average and black where it is
// darker. That is an "overlay" blend: the average colour of what is under it stays the same, so
// the contrast of the text on a card is the contrast of the theme's flat colour, give or take
// the picture's own spread.

#include <cstdint>
#include <vector>

namespace dp
{

/**
 * The relief of a grey image.
 * @param grey one 8-bit grey value per pixel.
 * @return one signed value per pixel, -255..255: the alpha of white (positive) or of black
 *         (negative) to paint over a colour. A flat image gives all zeros; the sum is about zero.
 */
std::vector<int> reliefFromGrey (const std::vector<std::uint8_t>& grey);

} // namespace dp
