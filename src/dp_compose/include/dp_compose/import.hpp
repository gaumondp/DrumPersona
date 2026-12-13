// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// MIDI import: turn a drum MIDI clip's note-ons into a user StyleDef.
// PURE -- no file I/O, no JUCE: the plugin reads the .mid with juce::MidiFile and
// hands the note-ons here. Hits are quantized to a 16th grid in
// the clip's meter and folded across bars, so a repeated groove reinforces its
// own weights. Weights are the per-step hit fraction over the bars seen.

#include "dp_model/def.hpp"
#include "dp_model/domain.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace dp
{

// Map a GM drum note to our (Piece, Limb), or nullopt for a non-drum note.
// Two GM notes may fold onto one piece.
std::optional<std::pair<Piece, Limb>> gmToPiece (std::uint8_t note) noexcept;

// Why an import produced no style.
enum class ImportError
{
    None,
    Empty,
    BadPpq,
    NoPercussion
};

// Build a StyleDef from drum note-ons. `notes` is (absoluteTick, note, vel);
// `ppq` the file's ticks-per-quarter; `numer`/`denom` the clip's meter. Returns
// the style on success, or the ImportError in the variant's error slot.
struct ImportResult
{
    StyleDef style;
    ImportError error{ ImportError::None };
};
ImportResult styleFromMidi (const std::vector<std::tuple<std::uint32_t, std::uint8_t, std::uint8_t>>& notes,
                            std::uint32_t ppq, std::uint8_t numer, std::uint8_t denom, const std::string& id,
                            const std::string& displayName);

} // namespace dp
