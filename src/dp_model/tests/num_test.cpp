// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Numbers in asset files and the saved project read and write the same on any
// system: a host that switched the C locale to French (decimal comma) must not
// turn "0.5" into 0, and a saved value must come back exactly.

#include <catch2/catch_test_macros.hpp>

#include "dp_model/io.hpp"
#include "dp_model/num.hpp"
#include "dp_model/song_structure.hpp"

#include <clocale>
#include <string>

using namespace dp;

namespace
{
/** Switch the C locale to one with a decimal comma for the scope (when the system has one). */
struct CommaLocale
{
    std::string before;
    bool active = false;
    CommaLocale()
    {
        before = std::setlocale (LC_ALL, nullptr);
        for (const char* name : { "fr_FR.UTF-8", "fr_FR.ISO8859-1", "fr_FR", "de_DE.UTF-8", "French_France.1252" })
            if (std::setlocale (LC_ALL, name) != nullptr)
            {
                active = true;
                break;
            }
    }
    ~CommaLocale() { std::setlocale (LC_ALL, before.c_str()); }
};
} // namespace

TEST_CASE ("numbers parse and print the same whatever the locale", "[num]")
{
    const CommaLocale fr;
    if (! fr.active) WARN ("no decimal-comma locale on this system: the locale half is not exercised");
    CHECK (parseNumber ("0.5") == 0.5f);
    CHECK (parseNumber ("-12.25") == -12.25f);
    CHECK (parseNumber ("3") == 3.0f);
    CHECK_FALSE (parseNumber ("0,5").has_value()); // a comma is not ours
    CHECK_FALSE (parseNumber ("").has_value());
    CHECK_FALSE (parseNumber ("1.5x").has_value());
    CHECK_FALSE (parseNumber ("nan").has_value());
    // The shortest text that reads back as the very same float.
    for (const float v : { 0.0f, 0.1f, 0.35f, 1.0f / 3.0f, -7.125f, 123456.789f })
    {
        INFO (v);
        const auto text = formatNumber (v);
        CHECK (text.find (',') == std::string::npos);
        CHECK (parseNumber (text) == v);
    }
    CHECK (formatNumber (0.35f) == "0.35");
    CHECK (formatNumber (2.0f) == "2");
}

TEST_CASE ("a drummer file and a saved fill override read right under a decimal-comma locale", "[num][io]")
{
    const CommaLocale fr;
    PersonaDef p;
    p.id = "numtest1";
    p.displayName = "Num";
    p.fillDefaults.densityScale = 0.35f;
    p.fillDefaults.endCrash = 1.0f / 3.0f;
    const auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (std::get<PersonaDef> (back).fillDefaults.densityScale == 0.35f);
    CHECK (std::get<PersonaDef> (back).fillDefaults.endCrash == 1.0f / 3.0f); // exact, not 6 digits

    // The saved project: a part's own fill dials and pocket come back exact.
    Part part{ SectionKind::Verse, 4, 1 };
    FillDials d;
    d.tomFocus = 0.42f;
    d.endCrash = 1.0f / 3.0f;
    part.fillOverride = d;
    PartPocket pk;
    pk.pocketMs = -12.5f;
    part.pocketOverride = pk;
    const auto song = parseStructure (serializeStructure (SongStructure ({ part })));
    REQUIRE (song.size() == 1);
    REQUIRE (song.parts()[0].fillOverride.has_value());
    CHECK (song.parts()[0].fillOverride->tomFocus == 0.42f);
    CHECK (song.parts()[0].fillOverride->endCrash == 1.0f / 3.0f);
    REQUIRE (song.parts()[0].pocketOverride.has_value());
    CHECK (song.parts()[0].pocketOverride->pocketMs == -12.5f);
}
