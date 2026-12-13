// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/pad_mix.hpp"

#include "dp_model/num.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace dp::synth
{
namespace
{
std::vector<std::string> split (const std::string& text, char separator)
{
    std::vector<std::string> out;
    std::size_t from = 0;
    for (;;)
    {
        const auto at = text.find (separator, from);
        out.push_back (text.substr (from, at == std::string::npos ? std::string::npos : at - from));
        if (at == std::string::npos) return out;
        from = at + 1;
    }
}
} // namespace

float defaultPadLevelDb (dp::Piece piece) noexcept
{
    using P = dp::Piece;
    switch (piece)
    {
        case P::Ride:
        case P::Ride2:
        case P::RideBell:
        case P::Crash1:
        case P::Crash2:
        case P::China:
        case P::Splash:      return -7.5f;
        case P::ClosedHat:
        case P::HalfOpenHat:
        case P::PedalHat:
        case P::OpenHat:     return -3.0f;
        default:             return 0.0f;
    }
}

PadMixEntry defaultPadMix (dp::Piece piece) noexcept
{
    PadMixEntry e;
    e.levelDb = defaultPadLevelDb (piece);
    return e;
}

float padGain (float levelDb) noexcept { return levelDb <= kMinPadDb ? 0.0f : std::pow (10.0f, levelDb / 20.0f); }

std::string padMixToString (const PadMixState& mix)
{
    std::string out;
    for (std::size_t i = 0; i < mix.pads.size(); ++i)
    {
        const auto& p = mix.pads[i];
        const auto defaults = defaultPadMix (static_cast<dp::Piece> (i));
        if (p.internal == defaults.internal && p.midi == defaults.midi && p.levelDb == defaults.levelDb
            && p.pan == defaults.pan && p.reverbSend == defaults.reverbSend && p.tune == defaults.tune
            && p.decay == defaults.decay && p.tone == defaults.tone)
            continue;
        if (! out.empty()) out += ';';
        out += std::string (dp::toString (static_cast<dp::Piece> (i))) + ':' + (p.internal ? '1' : '0') + ':'
            + (p.midi ? '1' : '0') + ':' + dp::formatNumber (p.levelDb) + ':' + dp::formatNumber (p.pan) + ':'
            + dp::formatNumber (p.reverbSend) + ':' + dp::formatNumber (p.tune) + ':' + dp::formatNumber (p.decay) + ':'
            + dp::formatNumber (p.tone);
    }
    return out;
}

PadMixState parsePadMix (const std::string& text)
{
    PadMixState mix;
    auto unit = [] (const std::string& f, float& into) {
        if (const auto v = dp::parseNumber (f)) into = std::min (1.0f, std::max (0.0f, *v));
    };
    for (const auto& item : split (text, ';'))
    {
        const auto f = split (item, ':');
        if (f.size() != 9) continue;
        const auto piece = dp::pieceFromString (f[0]); // by name: added pieces never shift a pad
        if (! piece || static_cast<std::size_t> (*piece) >= mix.pads.size()) continue;
        auto& pad = mix.pads[static_cast<std::size_t> (*piece)];
        pad.internal = f[1] != "0";
        pad.midi = f[2] != "0";
        if (const auto db = dp::parseNumber (f[3])) pad.levelDb = std::min (kMaxPadDb, std::max (kMinPadDb, *db));
        unit (f[4], pad.pan);
        unit (f[5], pad.reverbSend);
        unit (f[6], pad.tune);
        unit (f[7], pad.decay);
        unit (f[8], pad.tone);
    }
    return mix;
}

float tuneSpeed (float card) noexcept
{
    const float c = std::min (1.0f, std::max (0.0f, card));
    return std::pow (2.0f, (c - 0.5f) * 2.0f);
}

float decayStretch (float card) noexcept
{
    const float c = std::min (1.0f, std::max (0.0f, card));
    return std::pow (2.0f, (c - 0.5f) * 4.0f);
}

} // namespace dp::synth
