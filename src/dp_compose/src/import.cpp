// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/import.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace dp
{

std::optional<std::pair<Piece, Limb>> gmToPiece (std::uint8_t note) noexcept
{
    using L = Limb;
    switch (note)
    {
        case 35: return std::make_pair (Piece::Kick2, L::RightFoot);     // Acoustic Bass Drum
        case 36: return std::make_pair (Piece::Kick, L::RightFoot);      // Bass Drum 1
        case 37: return std::make_pair (Piece::SideStick, L::LeftHand);
        case 38: return std::make_pair (Piece::Snare, L::LeftHand);      // Acoustic Snare
        case 40: return std::make_pair (Piece::SnareRimshot, L::LeftHand); // Electric Snare
        case 42: return std::make_pair (Piece::ClosedHat, L::RightHand);
        case 44: return std::make_pair (Piece::PedalHat, L::LeftFoot);
        case 46: return std::make_pair (Piece::OpenHat, L::RightHand);
        case 41: return std::make_pair (Piece::LowFloorTom, L::RightHand);
        case 43: return std::make_pair (Piece::FloorTom, L::RightHand);   // High Floor Tom
        case 45: return std::make_pair (Piece::LowTom, L::RightHand);
        case 47: return std::make_pair (Piece::LowMidTom, L::RightHand);
        case 48: return std::make_pair (Piece::HighMidTom, L::RightHand);
        case 50: return std::make_pair (Piece::HighTom, L::RightHand);
        case 49: return std::make_pair (Piece::Crash1, L::RightHand);
        case 57: return std::make_pair (Piece::Crash2, L::RightHand);
        case 51: return std::make_pair (Piece::Ride, L::RightHand);
        case 59: return std::make_pair (Piece::Ride, L::RightHand);       // Ride Cymbal 2
        case 53: return std::make_pair (Piece::RideBell, L::RightHand);
        case 52: return std::make_pair (Piece::China, L::RightHand);
        case 55: return std::make_pair (Piece::Splash, L::RightHand);
        case 56: return std::make_pair (Piece::Cowbell, L::RightHand);
        case 54: return std::make_pair (Piece::Tambourine, L::LeftHand);
        case 81: return std::make_pair (Piece::Triangle, L::LeftHand);    // Open Triangle
        case 31: return std::make_pair (Piece::Sticks, L::RightHand); // GS / GM2 sticks (count-in)
        case 39: return std::make_pair (Piece::HandClap, L::LeftHand);
        case 60: return std::make_pair (Piece::Bongo, L::RightHand);      // High Bongo
        case 62: return std::make_pair (Piece::CongaHigh, L::RightHand);  // Mute High Conga
        case 63: return std::make_pair (Piece::CongaHigh, L::RightHand);  // Open High Conga
        case 64: return std::make_pair (Piece::CongaLow, L::LeftHand);
        case 65: return std::make_pair (Piece::Timbale, L::RightHand);    // High Timbale
        case 67: return std::make_pair (Piece::Agogo, L::RightHand);      // High Agogo
        case 69: return std::make_pair (Piece::Cabasa, L::LeftHand);
        case 70: return std::make_pair (Piece::Maracas, L::LeftHand);
        case 73: return std::make_pair (Piece::Guiro, L::RightHand);      // Short Guiro
        case 75: return std::make_pair (Piece::Claves, L::RightHand);
        case 76: return std::make_pair (Piece::WoodBlock, L::RightHand);  // Hi Wood Block
        default: return std::nullopt;
    }
}

ImportResult styleFromMidi (const std::vector<std::tuple<std::uint32_t, std::uint8_t, std::uint8_t>>& notes,
                            std::uint32_t ppq, std::uint8_t numerIn, std::uint8_t denomIn, const std::string& id,
                            const std::string& displayName)
{
    ImportResult r;
    if (notes.empty())
    {
        r.error = ImportError::Empty;
        return r;
    }
    if (ppq == 0)
    {
        r.error = ImportError::BadPpq;
        return r;
    }

    const std::uint64_t numer = std::max<std::uint8_t> (1, numerIn);
    const std::uint64_t denom = denomIn == 0 ? 4 : denomIn;
    const std::uint64_t ticksPerBeat = std::max<std::uint64_t> (1, (std::uint64_t) ppq * 4 / denom);
    const std::uint64_t ticksPerBarSrc = ticksPerBeat * numer;
    const std::size_t stepsPerBeat = std::max<std::size_t> (1, (std::size_t) (16 / denom));
    const std::size_t stepsPerBar = std::max<std::size_t> (1, stepsPerBeat * (std::size_t) numer);
    const double ticksPerStep = std::max (1.0, (double) ticksPerBarSrc / (double) stepsPerBar);

    struct Acc
    {
        Limb limb;
        std::vector<std::uint32_t> counts;
        std::uint8_t vmin, vmax;
    };
    std::map<Piece, Acc> lanes;
    std::uint64_t barsSeen = 0;
    bool anyPerc = false;

    for (const auto& [tick, note, vel] : notes)
    {
        auto pl = gmToPiece (note);
        if (! pl) continue;
        anyPerc = true;
        const std::uint64_t bar = (std::uint64_t) tick / ticksPerBarSrc;
        barsSeen = std::max (barsSeen, bar + 1);
        const std::uint64_t intoBar = (std::uint64_t) tick % ticksPerBarSrc;
        const std::size_t step = ((std::size_t) std::llround ((double) intoBar / ticksPerStep)) % stepsPerBar;
        auto it = lanes.find (pl->first);
        if (it == lanes.end())
            it =
                lanes.emplace (pl->first, Acc{ pl->second, std::vector<std::uint32_t> (stepsPerBar, 0), 127, 0 }).first;
        it->second.counts[step] += 1;
        it->second.vmin = std::min (it->second.vmin, vel);
        it->second.vmax = std::max (it->second.vmax, vel);
    }

    if (! anyPerc)
    {
        r.error = ImportError::NoPercussion;
        return r;
    }
    const float bars = (float) std::max<std::uint64_t> (1, barsSeen);

    StyleDef s;
    s.id = id;
    s.displayName = displayName;
    s.family = "Imported";
    s.timeSignature = { (std::uint8_t) numer, (std::uint8_t) denom };
    s.supportedTimeSignatures = { { (std::uint8_t) numer, (std::uint8_t) denom } };
    s.subdivision = 16;
    s.swing = 0.0f;
    for (auto& [piece, acc] : lanes)
    {
        Lane lane;
        lane.piece = piece;
        lane.limb = acc.limb;
        lane.weights.reserve (acc.counts.size());
        for (auto c : acc.counts) lane.weights.push_back (std::min (1.0f, (float) c / bars));
        lane.velocity = { std::min (acc.vmin, acc.vmax), acc.vmax };
        s.lanes.push_back (std::move (lane));
    }
    s.fillRules.lengthBars = 1;
    s.fillRules.density = 0.5f;
    s.fillRules.pieces = { Piece::Snare, Piece::HighTom, Piece::LowTom, Piece::FloorTom };
    return r = ImportResult{ std::move (s), ImportError::None };
}

} // namespace dp
