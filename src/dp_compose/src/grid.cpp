// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/grid.hpp"

namespace dp
{

std::vector<std::uint8_t> defaultGrouping (std::uint8_t numerator)
{
    std::vector<std::uint8_t> g;
    for (int left = numerator; left > 0; left -= (left == 3 ? 3 : 2)) g.push_back ((std::uint8_t) (left == 3 ? 3 : 2));
    return g;
}

bool isAsymmetric (std::uint8_t numerator) noexcept
{ return numerator == 5 || numerator == 7 || numerator == 11 || numerator == 13; }

std::optional<std::vector<std::uint8_t>> groupingFor (std::uint8_t numerator, const std::vector<std::uint8_t>* grouping)
{
    if (grouping != nullptr && BeatGrouping{ *grouping }.isValidFor (numerator)) return *grouping;
    if (isAsymmetric (numerator)) return defaultGrouping (numerator);
    return std::nullopt;
}

std::optional<BarGrid> barGrid (std::uint8_t numerator, std::uint8_t denominator, std::uint16_t subdivision,
                                const std::vector<std::uint8_t>* grouping)
{
    const auto sig = TimeSignature::make (numerator, denominator);
    if (! sig) return std::nullopt;
    const auto tpbOpt = sig->ticksPerBar (subdivision);
    if (! tpbOpt) return std::nullopt;
    const std::uint16_t ticksPerBar = *tpbOpt;
    const std::uint16_t ticksPerBeat = ticksPerBar / static_cast<std::uint16_t> (numerator > 0 ? numerator : 1);

    std::vector<std::uint16_t> accents;
    if (grouping != nullptr)
    {
        BeatGrouping bg{ *grouping };
        if (! bg.isValidFor (numerator)) return std::nullopt;
        accents = bg.accentTicks (ticksPerBeat);
    }
    else
    {
        if (isAsymmetric (numerator)) return std::nullopt; // an odd meter must carry a grouping
        for (std::uint8_t b = 0; b < numerator; ++b) accents.push_back (static_cast<std::uint16_t> (b) * ticksPerBeat);
    }

    return BarGrid{ ticksPerBar, ticksPerBeat, std::move (accents) };
}

} // namespace dp
