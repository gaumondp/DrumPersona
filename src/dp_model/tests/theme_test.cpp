// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_model/theme.hpp"
#include "dp_model/io.hpp"

#include <algorithm>
#include <cmath>

using namespace dp;

TEST_CASE ("parseHexRgba handles rgb, rgba, '#' and junk", "[theme]")
{
    REQUIRE (parseHexRgba ("#3b82f6") == Rgba{ 0x3b, 0x82, 0xf6, 0xFF });
    REQUIRE (parseHexRgba ("3b82f6") == Rgba{ 0x3b, 0x82, 0xf6, 0xFF });
    REQUIRE (parseHexRgba ("#00112233") == Rgba{ 0x00, 0x11, 0x22, 0x33 });
    REQUIRE (! parseHexRgba ("nope").has_value());
    REQUIRE (! parseHexRgba ("#12").has_value());
    REQUIRE (! parseHexRgba ("#gggggg").has_value());
}

TEST_CASE ("built-in dark theme has a colour per section", "[theme]")
{
    auto t = ThemeDef::defaultDark();
    REQUIRE (! t.light);
    REQUIRE (t.accentRgba() == Rgba{ 0x3b, 0x82, 0xf6, 0xFF });
    for (auto k : { SectionKind::Intro, SectionKind::Verse, SectionKind::Chorus, SectionKind::Bridge,
                    SectionKind::Outro, SectionKind::DrumSolo })
        REQUIRE (t.sectionRgba (k)[3] == 0xFF); // opaque, parsed
    // A section with no explicit colour falls back to defaultPartColor.
    ThemeDef bare;
    bare.sectionColors.clear();
    REQUIRE (bare.sectionRgba (SectionKind::Verse) == parseHexRgba (bare.defaultPartColor));
}

TEST_CASE ("light theme is light with dark text", "[theme]")
{
    auto t = ThemeDef::lightTheme();
    REQUIRE (t.light);
    REQUIRE (t.windowBgRgba() == Rgba{ 0xf8, 0xfa, 0xfc, 0xFF });
    REQUIRE (t.textRgba() == Rgba{ 0x0f, 0x17, 0x2a, 0xFF });
}

TEST_CASE ("pad colours default to widget bg / accent when unset", "[theme]")
{
    auto t = ThemeDef::defaultDark();
    REQUIRE (! t.padColor.has_value());
    REQUIRE (t.padColorRgba() == t.widgetBgRgba());
    REQUIRE (t.padColorOnRgba() == t.accentRgba());
    t.padColor = "#112233";
    REQUIRE (t.padColorRgba() == Rgba{ 0x11, 0x22, 0x33, 0xFF });
}

TEST_CASE ("the hit light is green unless the theme gives its own colour", "[theme]")
{
    auto t = ThemeDef::defaultDark();
    REQUIRE_FALSE (t.hitLight.has_value());
    CHECK (t.hitLightRgba() == Rgba{ 0x22, 0xc5, 0x5e, 0xFF });
    CHECK (ThemeDef::lightTheme().hitLightRgba() == Rgba{ 0x22, 0xc5, 0x5e, 0xFF });

    auto r = loadThemeXml ("<ThemeDef schemaVersion=\"1\" name=\"Mine\" hitLight=\"#ff00aa\"/>");
    REQUIRE (std::holds_alternative<ThemeDef> (r));
    CHECK (std::get<ThemeDef> (r).hitLightRgba() == Rgba{ 0xff, 0x00, 0xaa, 0xFF });

    t.hitLight = "not a colour"; // a broken value keeps the default, it never paints black
    CHECK (t.hitLightRgba() == Rgba{ 0x22, 0xc5, 0x5e, 0xFF });
}

TEST_CASE ("loadThemeXml parses a full theme + section colours", "[theme]")
{
    const std::string xml = "<ThemeDef schemaVersion=\"1\" name=\"Ember\" light=\"false\" "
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
    // An unnamed surface falls back to the dark default.
    REQUIRE (th->panelBgRgba() == ThemeDef::defaultDark().panelBgRgba());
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

TEST_CASE ("a theme is Simple unless it says it is a Metal one, and a built-in Graphite is Metal", "[theme]")
{
    CHECK (ThemeDef::defaultDark().style == "Simple");
    CHECK (ThemeDef::lightTheme().style == "Simple");
    CHECK (ThemeDef::graphite().style == "Metal");
    CHECK (ThemeDef::graphite().name == "Graphite");
    CHECK (! ThemeDef::graphite().light);

    auto r = loadThemeXml ("<ThemeDef name=\"M\" style=\"Metal\"/>");
    const auto* m = std::get_if<ThemeDef> (&r);
    REQUIRE (m != nullptr);
    CHECK (m->style == "Metal");

    // No attribute, or one we do not know: Simple (an old theme file keeps its flat look).
    auto old = loadThemeXml ("<ThemeDef name=\"Old\"/>");
    CHECK (std::get_if<ThemeDef> (&old)->style == "Simple");
    auto odd = loadThemeXml ("<ThemeDef name=\"Odd\" style=\"Shiny\"/>");
    CHECK (std::get_if<ThemeDef> (&odd)->style == "Simple");

    CHECK (ThemeDef::graphite().label() == "Graphite - Metal");
    CHECK (ThemeDef::defaultDark().label() == "Dark - Simple");
}

TEST_CASE ("Aluminum is a light Metal theme, Cyber Analog a dark Metal one with its own glow", "[theme]")
{
    const auto al = ThemeDef::aluminum();
    CHECK (al.name == "Aluminum");
    CHECK (al.style == "Metal");
    CHECK (al.light);
    CHECK (al.label() == "Aluminum - Metal");
    CHECK (! al.glow.has_value());

    const auto cy = ThemeDef::cyberAnalog();
    CHECK (cy.name == "Cyber Analog");
    CHECK (cy.style == "Metal");
    CHECK (! cy.light);
    CHECK (cy.label() == "Cyber Analog - Metal");
    REQUIRE (cy.glow.has_value());
    CHECK (cy.glowRgba() == cy.accentRgba()); // the glow of the ring is the accent unless a theme says otherwise

    // The glow is read from a theme file, and a broken one falls back to the accent.
    auto r = loadThemeXml ("<ThemeDef name=\"G\" style=\"Metal\" accent=\"#102030\" glow=\"#ff8800\"/>");
    const auto* g = std::get_if<ThemeDef> (&r);
    REQUIRE (g != nullptr);
    CHECK (g->glowRgba() == Rgba{ 0xff, 0x88, 0x00, 0xFF });
    g = nullptr;
    auto none = loadThemeXml ("<ThemeDef name=\"N\" accent=\"#102030\"/>");
    CHECK (! std::get_if<ThemeDef> (&none)->glow.has_value());
    CHECK (std::get_if<ThemeDef> (&none)->glowRgba() == std::get_if<ThemeDef> (&none)->accentRgba());
}

TEST_CASE ("every built-in theme reads: text on its surfaces and on its card colours", "[theme]")
{
    auto ratio = [] (Rgba a, Rgba b) {
        auto lum = [] (Rgba c) {
            auto ch = [] (double v) {
                v /= 255.0;
                return v <= 0.03928 ? v / 12.92 : std::pow ((v + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * ch (c[0]) + 0.7152 * ch (c[1]) + 0.0722 * ch (c[2]);
        };
        const double la = lum (a), lb = lum (b);
        return (std::max (la, lb) + 0.05) / (std::min (la, lb) + 0.05);
    };
    for (const auto& t : { ThemeDef::defaultDark(), ThemeDef::lightTheme(), ThemeDef::graphite(), ThemeDef::aluminum(),
                           ThemeDef::cyberAnalog() })
    {
        INFO (t.name);
        for (const auto& bg :
             { t.windowBgRgba(), t.panelBgRgba(), t.widgetBgRgba(), t.globalBgRgba(), t.partsBgRgba(), t.padsBgRgba() })
            CHECK (ratio (t.textRgba(), bg) >= 4.5);
        if (t.style == "Metal") CHECK (ratio (t.accentRgba(), t.panelBgRgba()) >= 3.0); // the ring stands out
    }
}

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
/** The difference of two colours' hues, in degrees (0..180). */
double hueApart (Rgba a, Rgba b)
{
    auto hue = [] (Rgba c) {
        const double r = c[0] / 255.0, g = c[1] / 255.0, bl = c[2] / 255.0;
        const double mx = std::max ({ r, g, bl }), mn = std::min ({ r, g, bl }), d = mx - mn;
        if (d <= 0.0) return 0.0;
        double h = mx == r ? std::fmod ((g - bl) / d, 6.0) : mx == g ? (bl - r) / d + 2.0 : (r - g) / d + 4.0;
        return std::fmod (h * 60.0 + 360.0, 360.0);
    };
    const double diff = std::abs (hue (a) - hue (b));
    return std::min (diff, 360.0 - diff);
}
double contrast (Rgba a, Rgba b)
{
    const double la = luminance (a), lb = luminance (b);
    return (std::max (la, lb) + 0.05) / (std::min (la, lb) + 0.05);
}
} // namespace

TEST_CASE ("every shipped theme has a percussion accent that reads and stands apart from the drums'", "[theme][layers]")
{
    for (const auto& t : { ThemeDef::defaultDark(), ThemeDef::lightTheme(), ThemeDef::graphite(), ThemeDef::aluminum(),
                           ThemeDef::cyberAnalog() })
    {
        INFO (t.name);
        REQUIRE (t.percussionAccent.has_value()); // chosen, not derived
        CHECK (contrast (t.percussionAccentRgba(), t.panelBgRgba()) >= 3.0);
        const auto a = t.accentRgba(), p = t.percussionAccentRgba();
        CHECK (hueApart (a, p) >= 20.0); // the two layers side by side tell apart (orange and yellow: 22)
        CHECK (t.percussionPadColorOnRgba() == p); // the pads light in the layer's colour
    }
    CHECK (ThemeDef::cyberAnalog().percussionAccentRgba() == Rgba{ 0xfa, 0xcc, 0x15, 0xFF });

    // A theme of the user's without one: a colour of its own, never the drums' accent.
    auto r = loadThemeXml ("<ThemeDef schemaVersion=\"1\" name=\"Mine\" accent=\"#3b82f6\"/>");
    REQUIRE (std::holds_alternative<ThemeDef> (r));
    const auto& mine = std::get<ThemeDef> (r);
    CHECK_FALSE (mine.percussionAccent.has_value());
    CHECK (mine.percussionAccentRgba() != mine.accentRgba());
    auto set = loadThemeXml ("<ThemeDef schemaVersion=\"1\" name=\"Mine\" percussionAccent=\"#00ff00\"/>");
    CHECK (std::get<ThemeDef> (set).percussionAccentRgba() == Rgba{ 0x00, 0xff, 0x00, 0xFF });
}
