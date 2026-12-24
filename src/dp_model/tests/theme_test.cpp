// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "dp_model/theme.hpp"
#include "dp_model/io.hpp"

#include <algorithm>
#include <cmath>

using namespace dp;

namespace
{
/** WCAG relative luminance of an opaque colour. */
double luminance (Rgba c)
{
    auto ch = [] (double v) {
        v /= 255.0;
        return v <= 0.03928 ? v / 12.92 : std::pow ((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * ch (c[0]) + 0.7152 * ch (c[1]) + 0.0722 * ch (c[2]);
}
double contrast (Rgba a, Rgba b)
{
    const double la = luminance (a), lb = luminance (b);
    return (std::max (la, lb) + 0.05) / (std::min (la, lb) + 0.05);
}
} // namespace

TEST_CASE ("parseHexRgba handles rgb, rgba, '#' and junk", "[theme]")
{
    REQUIRE (parseHexRgba ("#3b82f6") == Rgba{ 0x3b, 0x82, 0xf6, 0xFF });
    REQUIRE (parseHexRgba ("3b82f6") == Rgba{ 0x3b, 0x82, 0xf6, 0xFF });
    REQUIRE (parseHexRgba ("#00112233") == Rgba{ 0x00, 0x11, 0x22, 0x33 });
    REQUIRE (! parseHexRgba ("nope").has_value());
    REQUIRE (! parseHexRgba ("#12").has_value());
    REQUIRE (! parseHexRgba ("#gggggg").has_value());
}

TEST_CASE ("the built-in themes: Green, Amber, Blue, then the same three in Marble, and Marble Blue 45",
           "[theme][surface]")
{
    const auto all = ThemeDef::builtIns();
    std::vector<std::string> names;
    for (const auto& t : all) names.push_back (t.name);
    CHECK (names
           == std::vector<std::string>{ "Green", "Amber", "Blue", "Marble Green", "Marble Blue", "Marble Amber",
                                        "Marble Blue 45" });
    for (const auto& t : all)
    {
        INFO (t.name);
        CHECK (t.label() == t.name); // the pickers show the name
        CHECK (t.shade > 0.0f); // every card is shaded at its edges
        CHECK (t.glow.has_value()); // the readouts' colour
        CHECK (t.percussionAccentRgba() == t.accentRgba()); // one colour on both layers
        CHECK (t.surfaces.size() <= 2);
        for (auto k : { SectionKind::Intro, SectionKind::Verse, SectionKind::Chorus, SectionKind::Bridge,
                        SectionKind::Outro, SectionKind::DrumSolo })
            CHECK (t.sectionRgba (k)[3] == 0xFF); // a colour per part kind, opaque
        const bool marble = t.name.rfind ("Marble", 0) == 0;
        CHECK (t.surfaces.empty() == ! marble); // the Marble ones carry the texture, on the frame only
        CHECK (t.textureCards == ! marble);
        CHECK (t.cardSurfaces().empty()); // the cards are flat in every built-in theme
        if (marble)
        {
            REQUIRE (t.surfaces.size() == 1);
            CHECK (t.surfaces[0].id == "surface-imperfections");
        }
    }
    auto find = [&] (const std::string& n) -> const ThemeDef& {
        const auto it = std::find_if (all.begin(), all.end(), [&] (const ThemeDef& t) { return t.name == n; });
        REQUIRE (it != all.end());
        return *it;
    };
    CHECK (find ("Marble Blue 45").surfaces[0].angle == Catch::Approx (45.0f));
    CHECK (find ("Marble Blue").surfaces[0].angle == Catch::Approx (0.0f));
    // The Marble ones are the flat ones with a texture: the same accent.
    CHECK (find ("Marble Green").accentRgba() == find ("Green").accentRgba());
    CHECK (find ("Marble Blue").accentRgba() == find ("Blue").accentRgba());
    CHECK (find ("Marble Amber").accentRgba() == find ("Amber").accentRgba());
    CHECK (find ("Green").accentRgba() != find ("Amber").accentRgba());
    CHECK (find ("Blue").accentRgba() != find ("Amber").accentRgba());
}

TEST_CASE ("every built-in theme reads: text on its surfaces and on its card colours, the accent on the panel",
           "[theme]")
{
    for (const auto& t : ThemeDef::builtIns())
    {
        INFO (t.name);
        for (const auto& bg :
             { t.windowBgRgba(), t.panelBgRgba(), t.widgetBgRgba(), t.globalBgRgba(), t.partsBgRgba(), t.padsBgRgba() })
            CHECK (contrast (t.textRgba(), bg) >= 4.5);
        CHECK (contrast (t.accentRgba(), t.panelBgRgba()) >= 3.0); // the ring stands out
        CHECK (contrast (t.glowRgba(), t.windowBgRgba()) >= 4.5); // the readouts read
    }
}

TEST_CASE ("pad colours default to widget bg / accent when unset", "[theme]")
{
    auto t = ThemeDef::green();
    REQUIRE (! t.padColor.has_value());
    REQUIRE (t.padColorRgba() == t.widgetBgRgba());
    REQUIRE (t.padColorOnRgba() == t.accentRgba());
    t.padColor = "#112233";
    REQUIRE (t.padColorRgba() == Rgba{ 0x11, 0x22, 0x33, 0xFF });
}

TEST_CASE ("the hit light is green unless the theme gives its own colour", "[theme]")
{
    auto t = ThemeDef::green();
    REQUIRE_FALSE (t.hitLight.has_value());
    CHECK (t.hitLightRgba() == Rgba{ 0x22, 0xc5, 0x5e, 0xFF });

    auto r = loadThemeXml ("<ThemeDef schemaVersion=\"1\" name=\"Mine\" hitLight=\"#ff00aa\"/>");
    REQUIRE (std::holds_alternative<ThemeDef> (r));
    CHECK (std::get<ThemeDef> (r).hitLightRgba() == Rgba{ 0xff, 0x00, 0xaa, 0xFF });

    t.hitLight = "not a colour"; // a broken value keeps the default, it never paints black
    CHECK (t.hitLightRgba() == Rgba{ 0x22, 0xc5, 0x5e, 0xFF });
}

TEST_CASE ("loadThemeXml parses a full theme + section colours", "[theme]")
{
    const std::string xml = "<ThemeDef schemaVersion=\"1\" name=\"Ember\" "
                            "windowBg=\"#1f1611\" accent=\"#e8732a\" padColor=\"#c98a52\" fontSize=\"13.0\">"
                            "<SectionColor kind=\"Verse\" color=\"#c86a2e\"/>"
                            "<SectionColor kind=\"Chorus\" color=\"#b84a28\"/>"
                            "</ThemeDef>";
    auto r = loadThemeXml (xml);
    auto* th = std::get_if<ThemeDef> (&r);
    REQUIRE (th != nullptr);
    REQUIRE (th->name == "Ember");
    REQUIRE (th->accentRgba() == Rgba{ 0xe8, 0x73, 0x2a, 0xFF });
    REQUIRE (th->windowBgRgba() == Rgba{ 0x1f, 0x16, 0x11, 0xFF });
    REQUIRE (th->padColorRgba() == Rgba{ 0xc9, 0x8a, 0x52, 0xFF });
    REQUIRE (th->sectionRgba (SectionKind::Verse) == Rgba{ 0xc8, 0x6a, 0x2e, 0xFF });
    // An unnamed surface falls back to the Green theme's.
    REQUIRE (th->panelBgRgba() == ThemeDef::green().panelBgRgba());
    // No section colours at all: the built-in set.
    auto bare = loadThemeXml ("<ThemeDef name=\"B\"/>");
    CHECK (std::get<ThemeDef> (bare).sectionRgba (SectionKind::Intro)
           == ThemeDef::green().sectionRgba (SectionKind::Intro));
}

TEST_CASE ("loadThemeXml rejects a non-ThemeDef root", "[theme]")
{
    auto r = loadThemeXml ("<KitDef id=\"x\"/>");
    REQUIRE (std::get_if<ThemeDef> (&r) == nullptr);
}

TEST_CASE ("a theme names the card colour of each section, or gets one from its own surfaces", "[theme]")
{
    auto r = loadThemeXml ("<ThemeDef name=\"Cards\" windowBg=\"#000000\" panelBg=\"#646464\" "
                           "globalBg=\"#101010\" partsBg=\"#202020\" padsBg=\"#303030\"/>");
    const auto* th = std::get_if<ThemeDef> (&r);
    REQUIRE (th != nullptr);
    CHECK (th->globalBgRgba() == Rgba{ 0x10, 0x10, 0x10, 0xFF });
    CHECK (th->partsBgRgba() == Rgba{ 0x20, 0x20, 0x20, 0xFF });
    CHECK (th->padsBgRgba() == Rgba{ 0x30, 0x30, 0x30, 0xFF });

    // Unnamed: between the window and the panel surface, Parts nearer the panel (set apart).
    auto plain = loadThemeXml ("<ThemeDef name=\"Plain\" windowBg=\"#000000\" panelBg=\"#646464\"/>");
    const auto* p = std::get_if<ThemeDef> (&plain);
    REQUIRE (p != nullptr);
    const auto g = p->globalBgRgba(), parts = p->partsBgRgba();
    CHECK (g[0] > 0x00);
    CHECK (g[0] < parts[0]);
    CHECK (parts[0] < 0x64);
    CHECK (p->padsBgRgba() == g);
}

TEST_CASE ("the glow is the readouts' colour; unset in a theme file, it is the accent and the ring has no halo",
           "[theme]")
{
    auto r = loadThemeXml ("<ThemeDef name=\"G\" accent=\"#102030\" glow=\"#ff8800\"/>");
    const auto* g = std::get_if<ThemeDef> (&r);
    REQUIRE (g != nullptr);
    CHECK (g->glowRgba() == Rgba{ 0xff, 0x88, 0x00, 0xFF });
    auto none = loadThemeXml ("<ThemeDef name=\"N\" accent=\"#102030\"/>");
    const auto& n = std::get<ThemeDef> (none);
    CHECK (! n.glow.has_value());
    CHECK (n.glowRgba() == n.accentRgba());
}

TEST_CASE ("a theme file names up to two textures, each with a strength; textureCards and shade are read",
           "[theme][surface]")
{
    auto r = loadThemeXml ("<ThemeDef name=\"S\" shade=\"0.6\" textureCards=\"false\">"
                           "<Surface id=\"surface-imperfections\" strength=\"0.7\"/>"
                           "<Surface id=\"other\"/>"
                           "<Surface id=\"third-one\"/>"
                           "</ThemeDef>");
    const auto* t = std::get_if<ThemeDef> (&r);
    REQUIRE (t != nullptr);
    REQUIRE (t->surfaces.size() == 2); // a third is ignored
    CHECK (t->surfaces[0].id == "surface-imperfections");
    CHECK (t->surfaces[0].strength == Catch::Approx (0.7f));
    CHECK (t->surfaces[1].strength == Catch::Approx (0.8f)); // the default
    CHECK (t->shade == Catch::Approx (0.6f));
    CHECK_FALSE (t->textureCards);
    CHECK (t->cardSurfaces().empty());

    // A strength or a shade outside 0..1 is brought back; a name that is not a plain id is skipped
    // (it becomes a file name: no folder, no dot).
    auto odd = loadThemeXml ("<ThemeDef name=\"O\" shade=\"7\">"
                             "<Surface id=\"../etc\" strength=\"0.5\"/><Surface id=\"\"/>"
                             "<Surface id=\"Ok_1-b\" strength=\"-3\"/></ThemeDef>");
    const auto* o = std::get_if<ThemeDef> (&odd);
    REQUIRE (o != nullptr);
    CHECK (o->shade == Catch::Approx (1.0f));
    REQUIRE (o->surfaces.size() == 1);
    CHECK (o->surfaces[0].id == "Ok_1-b");
    CHECK (o->surfaces[0].strength == Catch::Approx (0.0f));

    // No surface, no shade, no textureCards: flat, shaded as the built-ins are, textured cards if it gets a texture.
    auto plain = loadThemeXml ("<ThemeDef name=\"P\"/>");
    CHECK (std::get<ThemeDef> (plain).surfaces.empty());
    CHECK (std::get<ThemeDef> (plain).shade == Catch::Approx (0.4f));
    CHECK (std::get<ThemeDef> (plain).textureCards);
}

TEST_CASE ("a surface layer has an angle, in degrees, 0 unless the theme turns it", "[theme][surface]")
{
    auto r = loadThemeXml ("<ThemeDef name=\"A\"><Surface id=\"a\"/><Surface id=\"b\" angle=\"90\"/></ThemeDef>");
    const auto* t = std::get_if<ThemeDef> (&r);
    REQUIRE (t != nullptr);
    REQUIRE (t->surfaces.size() == 2);
    CHECK (t->surfaces[0].angle == Catch::Approx (0.0f));
    CHECK (t->surfaces[1].angle == Catch::Approx (90.0f));
    // A turn is kept to one lap each way; a number that is not one is no turn.
    auto odd = loadThemeXml (
        "<ThemeDef name=\"O\"><Surface id=\"a\" angle=\"1000\"/><Surface id=\"b\" angle=\"x\"/></ThemeDef>");
    const auto* o = std::get_if<ThemeDef> (&odd);
    REQUIRE (o != nullptr);
    CHECK (o->surfaces[0].angle == Catch::Approx (360.0f));
    CHECK (o->surfaces[1].angle == Catch::Approx (0.0f));
}

TEST_CASE ("a theme of the user's without a percussion accent gets a colour of its own, never the drums'",
           "[theme][layers]")
{
    auto r = loadThemeXml ("<ThemeDef schemaVersion=\"1\" name=\"Mine\" accent=\"#3b82f6\"/>");
    REQUIRE (std::holds_alternative<ThemeDef> (r));
    const auto& mine = std::get<ThemeDef> (r);
    CHECK_FALSE (mine.percussionAccent.has_value());
    CHECK (mine.percussionAccentRgba() != mine.accentRgba());
    auto set = loadThemeXml ("<ThemeDef schemaVersion=\"1\" name=\"Mine\" percussionAccent=\"#00ff00\"/>");
    CHECK (std::get<ThemeDef> (set).percussionAccentRgba() == Rgba{ 0x00, 0xff, 0x00, 0xFF });
    for (const auto& t : ThemeDef::builtIns())
        CHECK (t.percussionPadColorOnRgba() == t.percussionAccentRgba()); // the pads light in the layer's colour
}
