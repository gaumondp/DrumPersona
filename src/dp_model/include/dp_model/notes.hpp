// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// MIDI note names for the kit editor's note list: letters (C D E), solfege
// (Do Re Mi) or both, with middle C (note 60) called C3 or C4, plus the General
// MIDI percussion names for notes 35 to 81. Pure, no JUCE.

#include <string>
#include <string_view>

namespace dp
{

enum class MiddleC
{
    C3, // note 60 is C3 (Yamaha, Logic)
    C4  // note 60 is C4 (Reaper, Ableton, scientific pitch)
};

enum class Notation
{
    Auto,    // follows the interface language: letters in English, solfege in French / Spanish
    Letters, // C D E F G A B
    Solfege, // Do Re Mi Fa Sol La Si
    Both     // "C4 . Do4"
};

/**
 * The name of a MIDI note.
 * @param note 0..127 (clamped).
 * @param middleC which octave number note 60 gets.
 * @param notation Letters, Solfege or Both (Auto is read as Letters: resolve it first).
 * @return e.g. "C4", "F#6", "Do4", "C4 . Do4" (UTF-8; the separator is U+00B7).
 */
std::string noteName (int note, MiddleC middleC, Notation notation);

/**
 * The General MIDI percussion name of a note.
 * @param note a MIDI note.
 * @return the English name for 35..81 ("Acoustic Snare"), empty outside.
 */
std::string_view gmDrumName (int note);

/**
 * Turn Auto into a real notation for an interface language.
 * @param notation the setting.
 * @param languageCode "en", "fr" or "es".
 * @return Letters or Solfege for Auto ("en" letters, others solfege); the setting otherwise.
 */
Notation resolveNotation (Notation notation, const std::string& languageCode);

} // namespace dp
