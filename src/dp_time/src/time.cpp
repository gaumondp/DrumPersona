// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_time/time.hpp"

namespace dp
{

std::optional<TimeSignature> TimeSignature::make (std::uint8_t num, std::uint8_t den) noexcept
{
    if (num == 0) return std::nullopt;
    switch (den)
    {
        case 1:
        case 2:
        case 4:
        case 8:
        case 16:
        case 32:
        case 64: return TimeSignature{ num, den };
        default: return std::nullopt;
    }
}

std::optional<std::uint16_t> TimeSignature::ticksPerBar (std::uint16_t subdivision) const noexcept
{
    const std::uint32_t num = static_cast<std::uint32_t> (numerator) * subdivision;
    const std::uint32_t den = denominator;
    if (den == 0 || num % den != 0) return std::nullopt;
    const std::uint32_t v = num / den;
    if (v > 0xFFFF) return std::nullopt;
    return static_cast<std::uint16_t> (v);
}

std::optional<std::uint32_t> TimeSignature::midiTicksPerBar() const noexcept
{
    const std::uint32_t perBeat = 4 * kPPQ;      // one beat = 4/den quarter notes
    const std::uint32_t den = denominator;
    if (den == 0 || perBeat % den != 0) return std::nullopt;
    return perBeat / den * static_cast<std::uint32_t> (numerator);
}

std::optional<std::uint32_t> tickToMidi (std::uint16_t tick, std::uint16_t ticksPerBar,
                                         std::uint32_t midiTicksPerBar) noexcept
{
    if (ticksPerBar == 0 || tick >= ticksPerBar) return std::nullopt;
    return static_cast<std::uint32_t> (tick) * midiTicksPerBar / ticksPerBar;
}

bool BeatGrouping::isValidFor (std::uint8_t numerator) const noexcept
{
    if (groups.empty()) return false;
    std::uint16_t sum = 0;
    for (auto g : groups) sum = static_cast<std::uint16_t> (sum + g);
    return sum == numerator;
}

std::vector<std::uint16_t> BeatGrouping::accentTicks (std::uint16_t ticksPerBeat) const
{
    std::vector<std::uint16_t> out;
    out.reserve (groups.size());
    std::uint16_t acc = 0;
    for (auto g : groups)
    {
        out.push_back (static_cast<std::uint16_t> (acc * ticksPerBeat));
        acc = static_cast<std::uint16_t> (acc + g);
    }
    return out;
}

} // namespace dp
