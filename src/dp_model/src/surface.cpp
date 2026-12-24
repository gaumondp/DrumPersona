// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/surface.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace dp
{

std::vector<int> reliefFromGrey (const std::vector<std::uint8_t>& grey)
{
    std::vector<int> out (grey.size(), 0);
    if (grey.empty()) return out;
    const double mean = std::accumulate (grey.begin(), grey.end(), 0.0) / (double) grey.size();
    for (std::size_t i = 0; i < grey.size(); ++i)
    {
        // Overlay over a colour b with the picture's value t = 0.5 + d: white at alpha 2d when d > 0,
        // black at alpha -2d when d < 0 gives the same result for any b.
        const double d = ((double) grey[i] - mean) / 255.0;
        out[i] = (int) std::lround (std::clamp (2.0 * d, -1.0, 1.0) * 255.0);
    }
    return out;
}

} // namespace dp
