// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// User preferences that are not part of the music: how MIDI notes are named.
// Kept either for every project (a file in the user data folder) or in the
// project itself; the project's value wins when it has one. Also the personal
// names given to drummers (their own file, this computer only). Pure, no JUCE.

#include "dp_model/notes.hpp"

#include <map>
#include <optional>
#include <string>

namespace dp
{

struct Prefs
{
    MiddleC middleC{ MiddleC::C4 };
    Notation notation{ Notation::Auto };
    std::string theme{ "Green" };   // a theme's name (shipped or the user's own)
    std::string language{ "en" };  // the interface language: en, fr or es
    // How far ahead (+) or behind (-) of the sound the rhythm visualizer draws, in ms, on top of
    // the screen's own delay: this computer's screen and audio interface, so kept for every project.
    int visualOffsetMs{ 0 };
};

/** The range of Prefs::visualOffsetMs. */
inline constexpr int kVisualOffsetMinMs = -500, kVisualOffsetMaxMs = 500;

/**
 * @param p the preferences.
 * @return their XML, e.g. <Prefs middleC="C4" notation="Auto"/>.
 */
std::string prefsToXml (const Prefs& p);

/**
 * Read preferences back. A missing attribute keeps its default, an unknown one
 * is ignored; a bad value, another element or malformed XML refuses the whole.
 * @param xml the text.
 * @return the preferences, or nullopt.
 */
std::optional<Prefs> loadPrefsXml (const std::string& xml);

/**
 * The names a user gave to drummers on this computer, keyed by the drummer's
 * internal id. Only what is shown changes: the drummer's file keeps its own name.
 */
using Names = std::map<std::string, std::string>;

/**
 * @param names the personal names.
 * @return their XML, e.g. <Names><Name id="v2fvs0d7" name="…"/></Names>.
 */
std::string namesToXml (const Names& names);

/**
 * Read personal names back. An entry without an id or a name, or a foreign
 * element, is skipped so one hand-broken line keeps the others; another root
 * element or malformed XML refuses the whole.
 * @param xml the text.
 * @return the names, or nullopt.
 */
std::optional<Names> loadNamesXml (const std::string& xml);

} // namespace dp
