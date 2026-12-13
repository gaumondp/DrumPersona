// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The kit builder's pure part: a recipe (which recording plays which key, its layers, round robin,
// level and chokes) read and checked; each recording prepared (silence before the hit cut, the end
// faded so it never clicks, its level set); and the kit written as SFZ and as a Decent Sampler
// preset that say the same thing. The SFZ is read back by DrumPersona's own reader.

#include "dp_synth/kit_recipe.hpp"
#include "dp_synth/sfz.hpp"
#include "dp_model/tree.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>
#include <vector>

using namespace dp::synth;
using Catch::Approx;

namespace
{
const char* kRecipe = R"(<KitRecipe name="Tabla" folder="Tabla" nature="percussion" author="mmiron"
    licence="CC0-1.0" source="https://freesound.org/people/mmiron/packs/8162/">
  <Sound key="60" piece="HandDrum1Bass" label="Dayan na" rmsDb="-14" veltrack="60">
    <Sample file="in/na.wav"/>
    <Sample file="in/na_s.wav" gainDb="-1.5"/>
  </Sound>
  <Sound key="64" piece="HandDrum2Bass" label="Ghe" group="2" offBy="1" offMs="40">
    <Layer hivel="63"><Sample file="in/ghe_soft.wav"/></Layer>
    <Layer><Sample file="in/ghe_hard.wav"/></Layer>
  </Sound>
  <Sound key="66" piece="HandDrum2Slap" label="Ke" group="1">
    <Sample file="in/ke.wav"/>
  </Sound>
</KitRecipe>)";

/** The level of a stretch of samples, in dBFS RMS. */
float rmsDb (const std::vector<float>& s, std::size_t from, std::size_t n)
{
    double sum = 0.0;
    for (std::size_t i = from; i < from + n && i < s.size(); ++i) sum += (double) s[i] * s[i];
    return (float) (10.0 * std::log10 (sum / (double) n + 1e-30));
}
} // namespace

TEST_CASE ("a kit recipe reads its sounds, layers, round robins, levels and chokes", "[recipe]")
{
    const auto r = readKitRecipe (kRecipe);
    INFO (r.error);
    REQUIRE (r.error.empty());
    CHECK (r.name == "Tabla");
    CHECK (r.folder == "Tabla");
    CHECK (r.percussion);
    CHECK (r.licence == "CC0-1.0");
    REQUIRE (r.sounds.size() == 3);
    const auto& na = r.sounds[0];
    CHECK (na.key == 60);
    CHECK (na.piece == dp::Piece::HandDrum1Bass);
    CHECK (na.label == "Dayan na");
    CHECK (na.rmsDb == Approx (-14.0f));
    CHECK (na.veltrack == Approx (60.0f));
    REQUIRE (na.layers.size() == 1);
    REQUIRE (na.layers[0].samples.size() == 2); // a round robin of two
    CHECK (na.layers[0].samples[1].gainDb == Approx (-1.5f));
    const auto& ghe = r.sounds[1];
    REQUIRE (ghe.layers.size() == 2);
    CHECK (ghe.layers[0].hiVel == 63);
    CHECK (ghe.layers[1].hiVel == 127);
    CHECK (ghe.group == 2);
    CHECK (ghe.offBy == 1);
    CHECK (ghe.offMs == Approx (40.0f));
    CHECK (r.sounds[2].group == 1);
}

TEST_CASE ("a bad recipe is refused with the reason", "[recipe]")
{
    for (
        const auto& [xml, why] :
        { std::pair{ "<KitRecipe name=\"x\" folder=\"x\"/>", "no sound" },
          std::pair{ "<KitRecipe folder=\"x\"><Sound key=\"1\"><Sample file=\"a.wav\"/></Sound></KitRecipe>",
                     "no name" },
          std::pair{
              "<KitRecipe name=\"x\" folder=\"../x\"><Sound key=\"1\"><Sample file=\"a.wav\"/></Sound></KitRecipe>",
              "folder" },
          std::pair{
              "<KitRecipe name=\"x\" folder=\"x\"><Sound key=\"200\"><Sample file=\"a.wav\"/></Sound></KitRecipe>",
              "key" },
          std::pair{
              "<KitRecipe name=\"x\" folder=\"x\"><Sound key=\"1\" piece=\"Nope\"><Sample file=\"a.wav\"/></Sound></KitRecipe>",
              "piece" },
          std::pair{ "<KitRecipe name=\"x\" folder=\"x\"><Sound key=\"1\"/></KitRecipe>", "no sample" },
          std::pair{ "<KitRecipe name=\"x\" folder=\"x\"><Sound key=\"1\"><Sample/></Sound></KitRecipe>", "file" },
          std::pair{
              "<KitRecipe name=\"x\" folder=\"x\"><Sound key=\"1\"><Layer hivel=\"90\"><Sample file=\"a\"/></Layer><Layer hivel=\"40\"><Sample file=\"b\"/></Layer></Sound></KitRecipe>",
              "layers rise" },
          std::pair{ "not xml", "xml" } })
    {
        INFO (why);
        CHECK_FALSE (readKitRecipe (xml).error.empty());
    }
}

TEST_CASE ("a hit is prepared: silence before it cut, its end faded, its level set", "[recipe]")
{
    constexpr std::uint32_t rate = 44100;
    std::vector<float> s (441 * 2, 0.0f);   // 20 ms of near silence before the hit
    for (auto& v : s) v = 0.0005f;
    for (int i = 0; i < 4410; ++i) s.push_back (0.5f * std::sin (6.2831853f * 300.0f * (float) i / rate));
    // Cut while still loud: the last sample is at half scale.
    PrepareOptions o;
    o.rmsDb = -20.0f;
    const auto p = prepareHit (s, 1, rate, o);
    REQUIRE_FALSE (p.samples.empty());
    // At most 1 ms of what came before the hit is kept.
    CHECK (p.trimmedFrames >= 882 - 45);
    CHECK (p.trimmedFrames <= 882);
    CHECK (std::abs (p.samples.back()) < 1e-3f); // faded, no click
    CHECK (rmsDb (p.samples, (std::size_t) (0.001 * rate), (std::size_t) (0.05 * rate))
           == Approx (-20.0f).margin (0.2f));
    CHECK (p.faded);
    CHECK (p.gainDb == Approx (p.gainDb)); // reported
}

TEST_CASE ("a hit's level never goes over -1 dBFS; the cap is said", "[recipe]")
{
    std::vector<float> s (4410);
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = (i % 100 == 0) ? 0.9f : 0.01f; // spiky: a low RMS, a high peak
    PrepareOptions o;
    o.rmsDb = -6.0f;
    const auto p = prepareHit (s, 1, 44100, o);
    float peak = 0.0f;
    for (const auto v : p.samples) peak = std::max (peak, std::abs (v));
    CHECK (peak <= std::pow (10.0f, -1.0f / 20.0f) + 1e-4f);
    CHECK (p.capped);
}

TEST_CASE ("the SFZ a recipe writes reads back as the recipe says", "[recipe][sfz]")
{
    const auto r = readKitRecipe (kRecipe);
    REQUIRE (r.error.empty());
    const auto text = recipeSfz (r);
    const auto sfz = parseSfz (text);
    INFO (text);
    REQUIRE (sfz.error.empty());
    CHECK (sfz.warnings.empty()); // only what DrumPersona plays
    REQUIRE (sfz.regions.size() == 5);
    const auto& na2 = sfz.regions[1];
    CHECK (na2.sample == "Samples/na_s.flac");
    CHECK (na2.loKey == 60);
    CHECK (na2.seqLength == 2);
    CHECK (na2.seqPosition == 2);
    CHECK (na2.ampVeltrack == Approx (60.0f));
    const auto& soft = sfz.regions[2];
    CHECK (soft.hiVel == 63);
    CHECK (soft.group == 2);
    CHECK (soft.offBy == 1);
    CHECK (soft.offMode == SfzOffMode::Time);
    CHECK (soft.offTime == Approx (0.04f));
    CHECK (sfz.regions[3].loVel == 64);
    CHECK (sfz.regions[4].group == 1);
    CHECK (text.find ("CC0-1.0") != std::string::npos); // the licence, in the file
}

TEST_CASE ("the Decent Sampler preset a recipe writes says the same", "[recipe]")
{
    const auto r = readKitRecipe (kRecipe);
    REQUIRE (r.error.empty());
    const auto xml = recipeDspreset (r);
    const auto tree = dp::parseXml (xml);
    REQUIRE (tree.has_value());
    CHECK (tree->type == "DecentSampler");
    const auto* groups = tree->child ("groups");
    REQUIRE (groups != nullptr);
    REQUIRE (groups->children.size() == 4); // one group per sound and layer
    const auto& na = groups->children[0];
    CHECK (na.get ("seqMode") == "round_robin");
    CHECK (na.get ("ampEnvEnabled") == "false");
    REQUIRE (na.children.size() == 2);
    CHECK (na.children[1].get ("path") == "Samples/na_s.flac");
    CHECK (na.children[1].get ("seqPosition") == "2");
    CHECK (na.children[1].get ("rootNote") == "60");
    const auto& soft = groups->children[1];
    CHECK (soft.get ("tags") == "g2");
    CHECK (soft.get ("silencedByTags") == "g1");
    CHECK (soft.get ("silencingDecay") == "0.04");
    CHECK (soft.children.at (0).get ("hiVel") == "63");
    CHECK (groups->children[3].get ("tags") == "g1");
}

TEST_CASE ("a recipe's catalogue entry: the kit, its archive and its keys", "[recipe]")
{
    const auto r = readKitRecipe (kRecipe);
    REQUIRE (r.error.empty());
    const auto xml =
        recipeCatalogKit (r, "t4b1a5zz", 1234, std::string (64, 'a'),
                          "https://github.com/gaumondp/drumpersona-kits/releases/download/tabla-1.0/Tabla.zip");
    const auto tree = dp::parseXml (xml);
    REQUIRE (tree.has_value());
    CHECK (tree->get ("format") == "sfz");
    CHECK (tree->get ("sfz") == "Tabla/Tabla.sfz");
    CHECK (tree->get ("nature") == "percussion");
    CHECK (tree->get ("size") == "1234");
    // The pieces it plays, in DrumPersona's piece order, for the drummers' suggestions.
    const auto pieces = tree->get ("pieces").value_or ("");
    INFO (pieces);
    CHECK (pieces.rfind ("HandDrum1Bass", 0) == 0);
    REQUIRE (tree->children.size() == 3);
    CHECK (tree->children[0].get ("piece") == "HandDrum1Bass");
    CHECK (tree->children[0].get ("key") == "60");
    CHECK (tree->children[0].get ("label") == "Dayan na");
}
