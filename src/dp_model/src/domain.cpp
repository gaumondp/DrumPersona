// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/domain.hpp"

#include <array>
#include <utility>

namespace dp
{
namespace
{
// A name table: index == enum ordinal, value == canonical name (as
// written in the XML assets). Keep in ENUM ORDER.
template <typename E, std::size_t N>
std::string_view nameOf (E e, const std::array<std::string_view, N>& table) noexcept
{
    const auto i = static_cast<std::size_t> (e);
    return i < N ? table[i] : std::string_view{};
}

template <typename E, std::size_t N>
std::optional<E> valueOf (std::string_view s, const std::array<std::string_view, N>& table) noexcept
{
    for (std::size_t i = 0; i < N; ++i)
        if (table[i] == s) return static_cast<E> (i);
    return std::nullopt;
}

constexpr std::array<std::string_view, kNumPieces> kPieceNames{
    "Kick",          "Kick2",         "Snare",         "SnareRimshot",  "SideStick",     "ClosedHat",
    "PedalHat",      "OpenHat",       "HighTom",       "HighMidTom",    "LowMidTom",     "LowTom",
    "FloorTom",      "LowFloorTom",   "Ride",          "RideBell",      "Crash1",        "Crash2",
    "China",         "Splash",        "Cowbell",       "Tambourine",    "Triangle",      "CongaHigh",
    "CongaLow",      "Bongo",         "Timbale",       "Maracas",       "Cabasa",        "Claves",
    "Guiro",         "Agogo",         "WoodBlock",     "HandClap",      "Sticks",        "Snare2",
    "HalfOpenHat",   "Ride2",         "Rototom1",      "Rototom2",      "Rototom3",      "Rototom4",
    "BrushSweep",    "HandDrum1Bass", "HandDrum1Open", "HandDrum1Slap", "HandDrum1Mute", "HandDrum2Bass",
    "HandDrum2Open", "HandDrum2Slap", "HandDrum2Mute", "HandDrum3Bass", "HandDrum3Open", "HandDrum3Slap",
    "HandDrum3Mute", "HandDrum4Bass", "HandDrum4Open", "HandDrum4Slap", "HandDrum4Mute", "Perc1Main",
    "Perc1Alt",      "Perc2Main",     "Perc2Alt",      "Perc3Main",     "Perc3Alt",      "Perc4Main",
    "Perc4Alt",      "Perc5Main",     "Perc5Alt",      "Perc6Main",     "Perc6Alt",      "Perc7Main",
    "Perc7Alt",      "Perc8Main",     "Perc8Alt"
};
static_assert (static_cast<int> (Piece::Perc8Alt) + 1 == kNumPieces, "kNumPieces counts every Piece");
static_assert (static_cast<int> (Piece::HandDrum1Bass) == kNumDrumPieces, "the slots start after the drum pieces");

constexpr std::array<std::string_view, kNumLimbs> kLimbNames{ "LeftHand", "RightHand", "LeftFoot", "RightFoot",
                                                              "Percussion" };

constexpr std::array<std::string_view, 8> kArticulationNames{ "Single", "Double", "Bounce", "Brush",
                                                              "Roll",   "Flam",   "Grace",  "Mallet" };
static_assert (kArticulationNames.size() == static_cast<std::size_t> (Articulation::Mallet) + 1,
               "add the new Articulation's name here (enum order)");

constexpr std::array<std::string_view, 3> kCategoryNames{ "Generic", "Inspired", "Custom" };

constexpr std::array<std::string_view, kNumSectionKinds> kSectionKindNames{ "Intro",      "Verse",     "PreChorus",
                                                                            "Chorus",     "Bridge",    "Outro",
                                                                            "DrumSolo",   "Breakdown", "Interlude",
                                                                            "Transition", "StopTime",  "Generic" };

constexpr std::array<std::string_view, 41> kRudimentNames{ "SingleStrokeRoll",
                                                           "DoubleStrokeOpenRoll",
                                                           "TripleStrokeRoll",
                                                           "SixStrokeRoll",
                                                           "SingleParadiddle",
                                                           "DoubleParadiddle",
                                                           "ParadiddleDiddle",
                                                           "Flam",
                                                           "FlamTap",
                                                           "Drag",
                                                           "SingleRatamacue",
                                                           "SingleStrokeFour",
                                                           "SingleStrokeSeven",
                                                           "MultipleBounceRoll",
                                                           "FiveStrokeRoll",
                                                           "SevenStrokeRoll",
                                                           "NineStrokeRoll",
                                                           "TenStrokeRoll",
                                                           "ElevenStrokeRoll",
                                                           "ThirteenStrokeRoll",
                                                           "FifteenStrokeRoll",
                                                           "SeventeenStrokeRoll",
                                                           "TripleParadiddle",
                                                           "SingleParadiddleDiddle",
                                                           "FlamAccent",
                                                           "Flamacue",
                                                           "FlamParadiddle",
                                                           "SingleFlammedMill",
                                                           "FlamParadiddleDiddle",
                                                           "Pataflafla",
                                                           "SwissArmyTriplet",
                                                           "InvertedFlamTap",
                                                           "FlamDrag",
                                                           "SingleDragTap",
                                                           "DoubleDragTap",
                                                           "Lesson25",
                                                           "SingleDragadiddle",
                                                           "DragParadiddle1",
                                                           "DragParadiddle2",
                                                           "DoubleRatamacue",
                                                           "TripleRatamacue" };
} // namespace

std::uint8_t gmNote (Piece p) noexcept
{
    switch (p)
    {
        case Piece::Kick:         return 36;
        case Piece::Kick2:        return 35;
        case Piece::Snare:        return 38;
        case Piece::SnareRimshot: return 40;
        case Piece::SideStick:    return 37;
        case Piece::ClosedHat:    return 42;
        case Piece::PedalHat:     return 44;
        case Piece::OpenHat:      return 46;
        case Piece::HighTom:      return 50;
        case Piece::HighMidTom:   return 48;
        case Piece::LowMidTom:    return 47;
        case Piece::LowTom:       return 45;
        case Piece::FloorTom:     return 43;
        case Piece::LowFloorTom:  return 41;
        case Piece::Ride:         return 51;
        case Piece::RideBell:     return 53;
        case Piece::Crash1:       return 49;
        case Piece::Crash2:       return 57;
        case Piece::China:        return 52;
        case Piece::Splash:       return 55;
        case Piece::Cowbell:      return 56;
        case Piece::Tambourine:   return 54;
        case Piece::Triangle:     return 81;
        case Piece::CongaHigh:    return 63;
        case Piece::CongaLow:     return 64;
        case Piece::Bongo:        return 60;
        case Piece::Timbale:      return 65;
        case Piece::Maracas:      return 70;
        case Piece::Cabasa:       return 69;
        case Piece::Claves:       return 75;
        case Piece::Guiro:        return 73;
        case Piece::Agogo:        return 67;
        case Piece::WoodBlock:    return 76;
        case Piece::HandClap:     return 39;
        case Piece::Sticks:       return 31; // GS / GM2 "Sticks"
        case Piece::Snare2:       return 40; // GM Electric Snare: GM has no 2nd snare
        case Piece::HalfOpenHat:  return 46; // GM has no half-open hat: the open one
        case Piece::Ride2:        return 59; // GM Ride Cymbal 2
        case Piece::Rototom1:     return 50; // GM has no rototom: the high toms, high to low
        case Piece::Rototom2:     return 48;
        case Piece::Rototom3:     return 47;
        case Piece::Rototom4:     return 45;
        case Piece::BrushSweep:   return 40; // GM2 brush set: the swirl on 40
        default:                  break;
    }
    // A percussion slot: hand drums on 96-111, percussions on 112-127, in slot order.
    if (isSlotPiece (p)) return static_cast<std::uint8_t> (96 + (static_cast<int> (p) - kNumDrumPieces));
    return 0;
}

std::optional<std::pair<int, DrumSound>> handDrumOf (Piece p) noexcept
{
    const int i = static_cast<int> (p) - kNumDrumPieces;
    if (i < 0 || i >= kHandDrums * kDrumSounds) return std::nullopt;
    return std::pair{ i / kDrumSounds + 1, static_cast<DrumSound> (i % kDrumSounds) };
}

std::optional<std::pair<int, PercSound>> percOf (Piece p) noexcept
{
    const int i = static_cast<int> (p) - kNumDrumPieces - kHandDrums * kDrumSounds;
    if (i < 0 || i >= kPercSlots * kPercSounds) return std::nullopt;
    return std::pair{ i / kPercSounds + 1, static_cast<PercSound> (i % kPercSounds) };
}

std::string_view toString (Piece p) noexcept { return nameOf (p, kPieceNames); }
std::string_view toString (Limb l) noexcept { return nameOf (l, kLimbNames); }
std::string_view toString (Articulation a) noexcept { return nameOf (a, kArticulationNames); }
std::string_view toString (Category c) noexcept { return nameOf (c, kCategoryNames); }
std::string_view toString (SectionKind s) noexcept { return nameOf (s, kSectionKindNames); }
std::string_view toString (RudimentKind r) noexcept { return nameOf (r, kRudimentNames); }

std::optional<Piece> pieceFromString (std::string_view s) noexcept { return valueOf<Piece> (s, kPieceNames); }
std::optional<Limb> limbFromString (std::string_view s) noexcept { return valueOf<Limb> (s, kLimbNames); }
std::optional<Articulation> articulationFromString (std::string_view s) noexcept
{ return valueOf<Articulation> (s, kArticulationNames); }
std::optional<Category> categoryFromString (std::string_view s) noexcept
{ return valueOf<Category> (s, kCategoryNames); }
std::optional<SectionKind> sectionKindFromString (std::string_view s) noexcept
{ return valueOf<SectionKind> (s, kSectionKindNames); }
std::optional<RudimentKind> rudimentKindFromString (std::string_view s) noexcept
{ return valueOf<RudimentKind> (s, kRudimentNames); }

bool isActive (RudimentKind r) noexcept
{
    switch (r)
    {
        case RudimentKind::SingleStrokeRoll:
        case RudimentKind::DoubleStrokeOpenRoll:
        case RudimentKind::TripleStrokeRoll:
        case RudimentKind::SixStrokeRoll:
        case RudimentKind::SingleParadiddle:
        case RudimentKind::DoubleParadiddle:
        case RudimentKind::ParadiddleDiddle:
        case RudimentKind::Flam:
        case RudimentKind::FlamTap:
        case RudimentKind::Drag:
        case RudimentKind::SingleRatamacue:      return true;
        default:                                 return false;
    }
}

} // namespace dp
