// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The kit builder's pure part (the dp_kit_build tool reads and writes the files). A recipe is an
// XML file that says which recording plays which key, in which velocity layer and round robin, at
// which level, and which sounds cut which:
//
//   <KitRecipe name="Tabla" folder="Tabla" nature="percussion" author="..." licence="CC0-1.0" source="https://...">
//     <Sound key="60" piece="HandDrum1Bass" label="Dayan na" rmsDb="-14" veltrack="60">
//       <Sample file="in/na.wav"/>                      <!-- two Samples: a round robin, in turn -->
//       <Sample file="in/na_s.wav" gainDb="-1.5"/>
//     </Sound>
//     <Sound key="64" piece="HandDrum2Bass" label="Ghe" group="2" offBy="1" offMs="40">
//       <Layer hivel="63"><Sample file="in/ghe_soft.wav"/></Layer>   <!-- velocity layers, rising -->
//       <Layer><Sample file="in/ghe_hard.wav"/></Layer>
//     </Sound>
//   </KitRecipe>
//
// group / offBy are SFZ's: a sound whose offBy names another sound's group is cut when that sound
// plays, fading over offMs. Each recording is prepared (prepareHit), then the kit is written as SFZ,
// as a Decent Sampler preset, and as the drumpersona-kits catalogue entry that installs it.
//
// Pure C++, no JUCE.

#include "dp_model/domain.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dp::synth
{

struct RecipeSample
{
    std::string file; // the recording, relative to the recipe
    float gainDb{ 0.0f };
};

struct RecipeLayer
{
    int hiVel{ 127 };
    std::vector<RecipeSample> samples; // several: a round robin, played in turn
};

struct RecipeSound
{
    int key{ 0 };
    std::optional<dp::Piece> piece; // the DrumPersona pad it is for (a slot needs one)
    std::string label;              // its pad's name in DrumPersona
    std::optional<float> rmsDb;     // each recording set to this level over its first 50 ms
    float veltrack{ 100.0f };       // SFZ amp_veltrack, %
    std::int64_t group{ 0 }, offBy{ 0 };
    float offMs{ 6.0f };
    std::vector<RecipeLayer> layers;
};

struct KitRecipe
{
    std::string name, folder, author, licence, source;
    bool percussion{ false };
    std::vector<RecipeSound> sounds;
    std::string error; // why it is refused; empty when read
};

/**
 * Read a recipe.
 * @param xml the recipe's text.
 * @return the recipe, or one with an error.
 */
KitRecipe readKitRecipe (const std::string& xml);

/** How a recording is prepared. */
struct PrepareOptions
{
    float leadSilenceDb{ -40.0f };  // under the peak: before the first sample this loud, it is silence
    float preRollMs{ 1.0f };        // kept before the hit
    float tailDb{ -70.0f };         // under the peak: after the last sample this loud, it is silence
    float fadeMs{ 5.0f };           // the end always fades over this
    std::optional<float> rmsDb;     // the level over the first 50 ms of the hit
    float gainDb{ 0.0f };           // then this
    float ceilingDb{ -1.0f };       // never louder than this peak
};

struct PreparedHit
{
    std::vector<float> samples; // interleaved, as given
    std::size_t trimmedFrames{ 0 };
    bool faded{ false };  // the recording ended loud: the fade is what keeps it from clicking
    bool capped{ false }; // the level asked would have passed the ceiling
    float gainDb{ 0.0f }; // the gain applied
};

/**
 * Prepare a recording: the silence before the hit cut (keeping preRollMs), the silence after it
 * cut, the end faded, the level set.
 * @param samples interleaved.
 * @param channels at least 1.
 * @param rate Hz.
 * @param o how.
 * @return the prepared recording; an empty one for silence.
 */
PreparedHit prepareHit (const std::vector<float>& samples, int channels, std::uint32_t rate, const PrepareOptions& o);

/**
 * @param file a recipe's sample file.
 * @return where the kit holds it once prepared: "Samples/<its name>.flac".
 */
std::string recipeSamplePath (const std::string& file);

/**
 * @param r a recipe.
 * @return the kit's .sfz, its path in the archive: "<folder>/<folder>.sfz".
 */
std::string recipeSfzPath (const KitRecipe& r);

/** @return the kit as SFZ (its samples under Samples/, beside it). */
std::string recipeSfz (const KitRecipe& r);

/** @return the kit as a Decent Sampler preset (.dspreset). */
std::string recipeDspreset (const KitRecipe& r);

/**
 * The drumpersona-kits catalogue entry that installs the kit.
 * @param r the recipe.
 * @param id the kit's catalogue id (8 Crockford base32 characters, never reused).
 * @param size the archive's size in bytes.
 * @param sha256 the archive's SHA-256, lowercase hex.
 * @param url the archive's release asset.
 * @return the <Kit> element.
 */
std::string recipeCatalogKit (const KitRecipe& r, const std::string& id, std::uint64_t size, const std::string& sha256,
                              const std::string& url);

} // namespace dp::synth
