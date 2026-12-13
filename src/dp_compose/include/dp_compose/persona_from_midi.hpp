// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// MIDI -> Persona: measure a drummer's FEEL from drum MIDI and build a
// PersonaDef carrying the measurable traits. PURE -- no file I/O, no JUCE: the
// plugin reads the .mid(s) with juce::MidiFile and hands the note-ons here.
//
// What is MEASURED (reliable from MIDI): per-piece pocket ms + timing std (vs
// each clip's 16th grid), velocity spread -> powerVary, low-velocity snare
// share -> ghost density. What is NOT measurable (name, category, section
// overrides, fill shape, rudiments) is left to the caller / the editor.
//
// A folder is handed as MANY clips of the SAME player: offsets are measured
// RELATIVE TO EACH CLIP'S GRID, then aggregated (weighted by strike count), so
// clips of different ppq/meter mix correctly.

#include "dp_model/def.hpp"
#include "dp_compose/import.hpp" // ImportError, note tuple shape

#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

namespace dp
{

// One MIDI clip's drum note-ons + its grid. notes = (absoluteTick, note, vel).
struct MidiClip
{
    std::vector<std::tuple<std::uint32_t, std::uint8_t, std::uint8_t>> notes;
    std::uint32_t ppq{ 480 };
    std::uint8_t numer{ 4 };
    std::uint8_t denom{ 4 };
};

struct PersonaFromMidiResult
{
    PersonaDef persona;
    ImportError error{ ImportError::None };
    // True when the input is heavily quantized (near-zero timing spread): the
    // measured feel then UNDER-states the real player, so the caller should not
    // flatten the persona to it (benchmark lesson). Advisory only.
    bool quantized{ false };
    std::uint32_t drumNotes{ 0 }; // total drum note-ons seen (for the UI)
};

// Build a persona from one or more clips of the SAME drummer. Fills a Feel
// element (pocket + timing + powerVary) and, when ghosts are present, a
// GhostLayer element. Empty / no-drum input -> error set, neutral persona.
PersonaFromMidiResult personaFromMidi (const std::vector<MidiClip>& clips, const std::string& id,
                                       const std::string& displayName);

} // namespace dp
