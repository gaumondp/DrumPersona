// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// A patch: one reusable sound. An engine, a model of that engine, the engine's
// parameters and the five macros every pad exposes. A kit's pad points at a
// patch by its id (KitPiece::voicePatch).
//
// Pure model, no JUCE.

#include "dp_model/def.hpp"
#include "dp_model/io.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dp
{

// The ways a sound is made. Only these are loaded; a file naming another is refused.
// FM: a DX7-compatible 6-operator voice (the msfa core, as Dexed): its sounds are testable 1:1
// against a DX7 sysex rendered elsewhere.
// SoundFont: a note of a SoundFont 2 file the user imported; the patch's model is that file's
// asset id, its params the bank, preset and key.
// Sfz: a key of an SFZ kit (its samples on disk); the patch's model is the kit's asset id, its
// params the key and, for each controller the pad plays at (a hi-hat's openness), ccN.
enum class EngineKind
{
    Fm,
    SoundFont,
    Sfz
};

// The kind of pad a patch suits; the pad picker offers the matching ones first.
enum class PatchCategory
{
    Kick,
    Snare,
    HiHat,
    Tom,
    Cymbal,
    Percussion,
    Other
};

// Where a patch comes from. A shipped patch is read-only; "Duplicate" makes a user one.
enum class PatchOrigin
{
    Shipped,
    User,
    Imported
};

std::string_view toString (EngineKind) noexcept;
std::optional<EngineKind> engineKindFromString (std::string_view) noexcept;
std::string_view toString (PatchCategory) noexcept;
std::optional<PatchCategory> patchCategoryFromString (std::string_view) noexcept;
std::string_view toString (PatchOrigin) noexcept;
std::optional<PatchOrigin> patchOriginFromString (std::string_view) noexcept;

// The five quick settings of a pad, each 0..1 (0.5 = neutral).
struct MacroSet
{
    float level{ 0.5f };
    float pan{ 0.5f };
    float tune{ 0.5f };
    float decay{ 0.5f };
    float tone{ 0.5f };
};

struct PatchDef
{
    std::uint32_t schemaVersion{ kCurrentSchemaVersion };
    std::string id;
    std::string displayName;
    EngineKind engine{ EngineKind::Fm };
    std::string model; // a model of the engine; the engine's own table says which exist
    PatchCategory category{ PatchCategory::Other };
    PatchOrigin origin{ PatchOrigin::User };
    std::string author;
    std::string license;
    MacroSet macros;
    std::vector<std::pair<std::string, float>> params; // the engine's parameters, in file order
};

/**
 * The macro with this name.
 * @param m the macros.
 * @param name level, pan, tune, decay or tone.
 * @return its slot, or nullptr for any other name.
 */
float* macroByName (MacroSet& m, std::string_view name) noexcept;

LoadResult<PatchDef> loadPatch (const Tree&);
LoadResult<PatchDef> loadPatchXml (const std::string& xml);

/**
 * The XML of a patch (the inverse of loadPatchXml).
 */
std::string patchToXml (const PatchDef&);

} // namespace dp
