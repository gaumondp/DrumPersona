// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/notes.hpp"

#include <algorithm>
#include <array>

namespace dp
{
namespace
{
constexpr std::array<const char*, 12> kLetters{ "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
// "Re" carries its accent (UTF-8): the French solfege.
constexpr std::array<const char*, 12> kSolfege{ "Do",  "Do#", "R\xC3\xA9", "R\xC3\xA9#", "Mi",  "Fa",
                                                "Fa#", "Sol", "Sol#",      "La",         "La#", "Si" };

// General MIDI percussion map, notes 35..81.
constexpr std::array<const char*, 47> kGmDrums{
    "Acoustic Bass Drum", "Bass Drum 1",   "Side Stick",     "Acoustic Snare", "Hand Clap",      "Electric Snare",
    "Low Floor Tom",      "Closed Hi-Hat", "High Floor Tom", "Pedal Hi-Hat",   "Low Tom",        "Open Hi-Hat",
    "Low-Mid Tom",        "Hi-Mid Tom",    "Crash Cymbal 1", "High Tom",       "Ride Cymbal 1",  "Chinese Cymbal",
    "Ride Bell",          "Tambourine",    "Splash Cymbal",  "Cowbell",        "Crash Cymbal 2", "Vibraslap",
    "Ride Cymbal 2",      "Hi Bongo",      "Low Bongo",      "Mute Hi Conga",  "Open Hi Conga",  "Low Conga",
    "High Timbale",       "Low Timbale",   "High Agogo",     "Low Agogo",      "Cabasa",         "Maracas",
    "Short Whistle",      "Long Whistle",  "Short Guiro",    "Long Guiro",     "Claves",         "Hi Wood Block",
    "Low Wood Block",     "Mute Cuica",    "Open Cuica",     "Mute Triangle",  "Open Triangle"
};
} // namespace

std::string noteName (int note, MiddleC middleC, Notation notation)
{
    note = std::clamp (note, 0, 127);
    // Note 60 is C4 in scientific pitch (octave = note / 12 - 1), C3 in the other convention.
    const int octave = note / 12 - (middleC == MiddleC::C4 ? 1 : 2);
    const auto with = [&] (const char* name) {
        return std::string (name) + std::to_string (octave);
    };
    const auto pc = static_cast<std::size_t> (note % 12);
    switch (notation)
    {
        case Notation::Solfege: return with (kSolfege[pc]);
        case Notation::Both:    return with (kLetters[pc]) + " \xC2\xB7 " + with (kSolfege[pc]);
        default:                return with (kLetters[pc]);
    }
}

std::string_view gmDrumName (int note)
{
    if (note < 35 || note > 81) return {};
    return kGmDrums[static_cast<std::size_t> (note - 35)];
}

Notation resolveNotation (Notation notation, const std::string& languageCode)
{
    if (notation != Notation::Auto) return notation;
    return languageCode == "en" ? Notation::Letters : Notation::Solfege;
}

} // namespace dp
