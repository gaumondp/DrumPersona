// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/feel.hpp"

namespace dp
{
namespace
{
// Voss-McCartney pink noise: sum of white-noise octaves refreshed at different
// rates. Row k refreshes when bit k of the counter flips.
class PinkNoise
{
public:
    PinkNoise (std::size_t octaves, Rng& rng) : rng_ (rng)
    {
        const std::size_t n = octaves < 1 ? 1 : octaves;
        rows_.resize (n);
        for (auto& r : rows_) r = rng_.range (-1.0f, 1.0f);
    }

    float next()
    {
        ++counter_;
        for (std::size_t k = 0; k < rows_.size(); ++k)
        {
            const std::uint64_t mask = std::uint64_t{ 1 } << k;
            if ((counter_ & mask) == 0) rows_[k] = rng_.range (-1.0f, 1.0f);
        }
        float sum = 0.0f;
        for (float r : rows_) sum += r;
        return sum / static_cast<float> (rows_.size());
    }

private:
    std::vector<float> rows_;
    Rng& rng_;
    std::uint64_t counter_{ 0 };
};
} // namespace

std::vector<float> microTimingSeries (std::size_t n, float stdMs, float pocketMs, Rng& rng)
{
    if (stdMs <= 0.0f) return std::vector<float> (n, pocketMs); // grid-perfect: pocket only
    PinkNoise pink (5, rng);
    std::vector<float> out;
    out.reserve (n);
    for (std::size_t i = 0; i < n; ++i) out.push_back (pocketMs + pink.next() * stdMs * 1.5f);
    return out;
}

float autocorrelationLag1 (const std::vector<float>& series)
{
    if (series.size() < 2) return 0.0f;
    float mean = 0.0f;
    for (float v : series) mean += v;
    mean /= static_cast<float> (series.size());
    float num = 0.0f, den = 0.0f;
    for (std::size_t i = 0; i < series.size(); ++i)
    {
        const float d = series[i] - mean;
        den += d * d;
        if (i + 1 < series.size()) num += d * (series[i + 1] - mean);
    }
    return den == 0.0f ? 0.0f : num / den;
}

} // namespace dp
