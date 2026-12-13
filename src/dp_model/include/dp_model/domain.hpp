// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Core domain enums: generic drumming terms only. Each enum has a canonical
// string name for ValueTree/XML serialization (fromString VALIDATES and
// returns std::optional).

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

namespace dp
{

// A drum-kit piece. Maps to a GM percussion note through a KitDef.
enum class Piece
{
    Kick,
    Kick2,
    Snare,
    SnareRimshot,
    SideStick,
    ClosedHat,
    PedalHat,
    OpenHat,
    HighTom,
    HighMidTom,
    LowMidTom,
    LowTom,
    FloorTom,
    LowFloorTom,
    Ride,
    RideBell,
    Crash1,
    Crash2,
    China,
    Splash,
    Cowbell,
    Tambourine,
    Triangle,
    // GM hand / Latin percussion (all GM 35-81)
    CongaHigh,
    CongaLow,
    Bongo,
    Timbale,
    Maracas,
    Cabasa,
    Claves,
    Guiro,
    Agogo,
    WoodBlock,
    HandClap,
    // Two sticks clicked together: the count-in (GS / GM2 note 31, outside GM1).
    // Appended last so every older ordinal (saved bar edits) keeps its meaning.
    Sticks,
    // A second snare (a lighter or brighter drum for a verse). GM has no 2nd
    // snare: it defaults to GM 40 (Electric Snare); the kit editor sets its note.
    Snare2,
    // The hi-hat half open (between closed and open; on a kit without it, the open hat).
    HalfOpenHat,
    // A second ride (GM 59, Ride Cymbal 2).
    Ride2,
    // Four rototoms, high to low, above the toms (on a kit without them, the high toms).
    Rototom1,
    Rototom2,
    Rototom3,
    Rototom4,
    // A brush swept on the snare: a stroke that lasts (dropped on a kit without it). A brush tap is
    // the snare struck with Articulation::Brush.
    BrushSweep,
    // The percussion slots (appended: every drum piece above keeps its ordinal). A slot is a
    // role, not an instrument: the kit says what plays it ("Darbouka" on hand drum 1). Four
    // hand drums of four sounds each (Bass = the drum's centre, Open, Slap, Mute), then eight
    // percussions of two (Main, Alt). Their default notes are above General MIDI (96-127).
    HandDrum1Bass,
    HandDrum1Open,
    HandDrum1Slap,
    HandDrum1Mute,
    HandDrum2Bass,
    HandDrum2Open,
    HandDrum2Slap,
    HandDrum2Mute,
    HandDrum3Bass,
    HandDrum3Open,
    HandDrum3Slap,
    HandDrum3Mute,
    HandDrum4Bass,
    HandDrum4Open,
    HandDrum4Slap,
    HandDrum4Mute,
    Perc1Main,
    Perc1Alt,
    Perc2Main,
    Perc2Alt,
    Perc3Main,
    Perc3Alt,
    Perc4Main,
    Perc4Alt,
    Perc5Main,
    Perc5Alt,
    Perc6Main,
    Perc6Alt,
    Perc7Main,
    Perc7Alt,
    Perc8Main,
    Perc8Alt
};

// The drum pieces (Kick .. BrushSweep), before the percussion slots (43). An ordinal is never saved
// (projects and kits name their pieces), so a piece may be added anywhere.
inline constexpr int kNumDrumPieces = 43;
// The percussion slots: hand drums x their sounds, then percussions x their sounds.
inline constexpr int kHandDrums = 4, kDrumSounds = 4, kPercSlots = 8, kPercSounds = 2;

// Count of Piece values (ordinal == index) (75).
inline constexpr int kNumPieces = kNumDrumPieces + kHandDrums * kDrumSounds + kPercSlots * kPercSounds;

// A hand drum's sounds, in slot order.
enum class DrumSound
{
    Bass,
    Open,
    Slap,
    Mute
};

// A percussion slot's sounds, in slot order.
enum class PercSound
{
    Main,
    Alt
};

/**
 * @param p a piece.
 * @return whether it is a percussion slot (a hand drum or a percussion), not a drum piece.
 */
constexpr bool isSlotPiece (Piece p) noexcept
{ return static_cast<int> (p) >= kNumDrumPieces && static_cast<int> (p) < kNumPieces; }

/**
 * @param p a piece.
 * @return whether General MIDI gives it a key of its own (the full General MIDI kit has it). Not the
 *         half-open hat, the rototoms, the brush sweep nor the slots: a kit plays them only on a key it
 *         names, else another piece's sound would play.
 */
constexpr bool hasOwnGmKey (Piece p) noexcept
{
    return ! isSlotPiece (p) && p != Piece::HalfOpenHat && p != Piece::BrushSweep
        && (p < Piece::Rototom1 || p > Piece::Rototom4);
}

/**
 * The piece of a hand drum's sound.
 * @param drum 1..kHandDrums (held in range).
 * @param sound the sound.
 * @return the piece.
 */
constexpr Piece handDrumPiece (int drum, DrumSound sound) noexcept
{
    const int d = drum < 1 ? 1 : (drum > kHandDrums ? kHandDrums : drum);
    return static_cast<Piece> (kNumDrumPieces + (d - 1) * kDrumSounds + static_cast<int> (sound));
}

/**
 * The piece of a percussion slot's sound.
 * @param slot 1..kPercSlots (held in range).
 * @param sound the sound.
 * @return the piece.
 */
constexpr Piece percPiece (int slot, PercSound sound) noexcept
{
    const int n = slot < 1 ? 1 : (slot > kPercSlots ? kPercSlots : slot);
    return static_cast<Piece> (kNumDrumPieces + kHandDrums * kDrumSounds + (n - 1) * kPercSounds
                               + static_cast<int> (sound));
}

/**
 * @param p a piece.
 * @return its hand drum (1..kHandDrums) and sound, or nullopt when it is no hand drum.
 */
std::optional<std::pair<int, DrumSound>> handDrumOf (Piece p) noexcept;

/**
 * @param p a piece.
 * @return its percussion slot (1..kPercSlots) and sound, or nullopt when it is no percussion slot.
 */
std::optional<std::pair<int, PercSound>> percOf (Piece p) noexcept;

// A limb that strikes. The drummer's two hands and two feet, then Percussion:
// the hands of the percussion section beside the drummer (claves, congas,
// shakers a drummer cannot also play), one player per piece, so two pieces on
// it never take a stroke from each other (manual: "the limbs of the drummer
// (and percussionist)").
enum class Limb
{
    LeftHand,
    RightHand,
    LeftFoot,
    RightFoot,
    Percussion
};

// Count of Limb values (ordinal == index).
inline constexpr int kNumLimbs = 5;

// How a note is struck.
// Grace = the soft ornament note of a flam, on the same tick and piece as its
// main stroke and a fixed few ms ahead of it (it is not a stroke of its own).
// Brush = a stroke with a brush, Mallet = with a soft mallet: a kit may sound them
// apart (KitArticulation); on a kit without, the plain stroke plays at the same velocity.
enum class Articulation
{
    Single,
    Double,
    Bounce,
    Brush,
    Roll,
    Flam,
    Grace,
    Mallet
};

/**
 * @param a an articulation.
 * @return whether a kit may give it a sound of its own (Brush, Mallet): a stroke with another stick.
 */
constexpr bool isStickArticulation (Articulation a) noexcept
{ return a == Articulation::Brush || a == Articulation::Mallet; }

// Persona origin category.
enum class Category
{
    Generic,
    Inspired,
    Custom
};

// Song-section type.
enum class SectionKind
{
    Intro,
    Verse,
    PreChorus,
    Chorus,
    Bridge,
    Outro,
    DrumSolo,
    Breakdown,
    Interlude,  // a contrasting passage, half time by default
    Transition, // a short passage between two sections: its fill leads on
    StopTime,   // one hit on each downbeat, silence in between
    Generic     // "Other": always last (the menus list the kinds in this order)
};

/** How many part kinds there are (SectionKind 0 .. kNumSectionKinds - 1). */
inline constexpr int kNumSectionKinds = 12;

// The 40 PAS rudiments. Order is the canonical one; never reorder.
enum class RudimentKind
{
    // Active (generated in v1).
    SingleStrokeRoll,
    DoubleStrokeOpenRoll,
    TripleStrokeRoll,
    SixStrokeRoll,
    SingleParadiddle,
    DoubleParadiddle,
    ParadiddleDiddle,
    Flam,
    FlamTap,
    Drag,
    SingleRatamacue,
    // Declared (full vocabulary, not auto-generated in v1).
    SingleStrokeFour,
    SingleStrokeSeven,
    MultipleBounceRoll,
    FiveStrokeRoll,
    SevenStrokeRoll,
    NineStrokeRoll,
    TenStrokeRoll,
    ElevenStrokeRoll,
    ThirteenStrokeRoll,
    FifteenStrokeRoll,
    SeventeenStrokeRoll,
    TripleParadiddle,
    SingleParadiddleDiddle,
    FlamAccent,
    Flamacue,
    FlamParadiddle,
    SingleFlammedMill,
    FlamParadiddleDiddle,
    Pataflafla,
    SwissArmyTriplet,
    InvertedFlamTap,
    FlamDrag,
    SingleDragTap,
    DoubleDragTap,
    Lesson25,
    SingleDragadiddle,
    DragParadiddle1,
    DragParadiddle2,
    DoubleRatamacue,
    TripleRatamacue
};

// --- Piece ------------------------------------------------------------------

// Canonical General-MIDI percussion note for a piece (pad audition default); a percussion
// slot, which General MIDI has not, gets its own note above it (96-127).
std::uint8_t gmNote (Piece p) noexcept;

std::string_view toString (Piece) noexcept;
std::string_view toString (Limb) noexcept;
std::string_view toString (Articulation) noexcept;
std::string_view toString (Category) noexcept;
std::string_view toString (SectionKind) noexcept;
std::string_view toString (RudimentKind) noexcept;

// Validating parse: returns nullopt for an unknown string. The caller
// rejects unknown assets instead of silently accepting them.
std::optional<Piece> pieceFromString (std::string_view) noexcept;
std::optional<Limb> limbFromString (std::string_view) noexcept;
std::optional<Articulation> articulationFromString (std::string_view) noexcept;
std::optional<Category> categoryFromString (std::string_view) noexcept;
std::optional<SectionKind> sectionKindFromString (std::string_view) noexcept;
std::optional<RudimentKind> rudimentKindFromString (std::string_view) noexcept;

// True for the 11 rudiments the v1 fill generator plays automatically.
bool isActive (RudimentKind) noexcept;

} // namespace dp
