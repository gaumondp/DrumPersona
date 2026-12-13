// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/theme.hpp"

#include <cmath>

namespace dp
{
namespace
{
Rgba fallbackOr (const std::string& hex, Rgba fb)
{
    auto c = parseHexRgba (hex);
    return c ? *c : fb;
}

std::map<SectionKind, std::string> darkSectionColors()
{
    // Our OWN palette, deliberately apart from the accent blue so
    // a part tint never reads as "selected/playing".
    return {
        { SectionKind::Intro, "#2f9c9c" }, // cyan/teal
        { SectionKind::Verse, "#55915f" }, // green
        { SectionKind::PreChorus, "#9a8745" }, // gold
        { SectionKind::Chorus, "#b05f88" }, // magenta
        { SectionKind::Bridge, "#7363b0" }, // indigo-violet
        { SectionKind::Outro, "#6d6d7a" }, // slate grey
        { SectionKind::DrumSolo, "#c08050" }, // terracotta
        { SectionKind::Breakdown, "#a05555" }, // brick
        { SectionKind::Interlude, "#5f7f6f" }, // sage
        { SectionKind::Transition, "#8a7a5c" }, // khaki
        { SectionKind::StopTime, "#9a5c96" }, // plum
        { SectionKind::Generic, "#5a5a68" }, // neutral
    };
}

std::map<SectionKind, std::string> lightSectionColors()
{
    return {
        { SectionKind::Intro, "#5fc2bf" },     { SectionKind::Verse, "#7fc08a" },
        { SectionKind::PreChorus, "#d4bf72" }, { SectionKind::Chorus, "#e090b4" },
        { SectionKind::Bridge, "#a596dd" },    { SectionKind::Outro, "#b0b0bc" },
        { SectionKind::DrumSolo, "#e0a878" },  { SectionKind::Breakdown, "#d08a8a" },
        { SectionKind::Interlude, "#9fc0ae" }, { SectionKind::Transition, "#c4b48e" },
        { SectionKind::StopTime, "#c890c4" },  { SectionKind::Generic, "#c2c2cc" },
    };
}
} // namespace

std::optional<Rgba> parseHexRgba (const std::string& s)
{
    std::string h = s;
    // trim whitespace
    const auto b = h.find_first_not_of (" \t\n\r");
    const auto e = h.find_last_not_of (" \t\n\r");
    if (b == std::string::npos) return std::nullopt;
    h = h.substr (b, e - b + 1);
    if (! h.empty() && h.front() == '#') h.erase (h.begin());

    if (h.size() != 6 && h.size() != 8) return std::nullopt;
    auto hexByte = [] (const std::string& two, std::uint8_t& out) -> bool {
        std::uint8_t v = 0;
        for (char c : two)
        {
            v = static_cast<std::uint8_t> (v << 4);
            if (c >= '0' && c <= '9')
                v = static_cast<std::uint8_t> (v | (c - '0'));
            else if (c >= 'a' && c <= 'f')
                v = static_cast<std::uint8_t> (v | (c - 'a' + 10));
            else if (c >= 'A' && c <= 'F')
                v = static_cast<std::uint8_t> (v | (c - 'A' + 10));
            else
                return false;
        }
        out = v;
        return true;
    };
    Rgba out{ 0, 0, 0, 0xFF };
    if (! hexByte (h.substr (0, 2), out[0])) return std::nullopt;
    if (! hexByte (h.substr (2, 2), out[1])) return std::nullopt;
    if (! hexByte (h.substr (4, 2), out[2])) return std::nullopt;
    if (h.size() == 8 && ! hexByte (h.substr (6, 2), out[3])) return std::nullopt;
    return out;
}

ThemeDef ThemeDef::defaultDark()
{
    ThemeDef t;
    t.name = "Dark";
    t.sectionColors = darkSectionColors();
    t.percussionAccent = "#14b8a6"; // teal beside the blue
    t.light = false;
    return t; // other fields keep their dark defaults from the struct
}

ThemeDef ThemeDef::graphite()
{
    // Dark graphite, a blue ring: the Metal material in a dark colour.
    ThemeDef t = defaultDark();
    t.name = "Graphite";
    t.style = "Metal";
    t.accent = "#4aa3ff";
    t.windowBg = "#16181b";
    t.panelBg = "#262a2f";
    t.text = "#e6e9ed";
    t.widgetBg = "#363b42";
    t.widgetHovered = "#464c55";
    t.widgetActive = "#5a626d";
    return t;
}

ThemeDef ThemeDef::aluminum()
{
    // Light brushed aluminium, a blue ring: the Metal material in a light colour.
    ThemeDef t = lightTheme();
    t.name = "Aluminum";
    t.style = "Metal";
    t.accent = "#1f6fd0";
    t.windowBg = "#c3c9d0";
    t.panelBg = "#dde1e6";
    t.text = "#1b1f24";
    t.widgetBg = "#b4bbc3";
    t.widgetHovered = "#a5adb6";
    t.widgetActive = "#7f8993";
    return t;
}

ThemeDef ThemeDef::cyberAnalog()
{
    // Dark brown metal with an orange glow on everything lit.
    ThemeDef t = defaultDark();
    t.name = "Cyber Analog";
    t.style = "Metal";
    t.accent = "#ff7a1a";
    t.glow = "#ff7a1a";
    t.windowBg = "#1a1210";
    t.panelBg = "#2a1d17";
    t.text = "#f2e3d3";
    t.widgetBg = "#3b2a21";
    t.widgetHovered = "#4b362a";
    t.widgetActive = "#7a5640";
    t.padColorOn = "#ff9a3c";
    t.percussionAccent = "#facc15"; // yellow beside the orange
    return t;
}

ThemeDef ThemeDef::lightTheme()
{
    ThemeDef t;
    t.name = "Light";
    t.sectionColors = lightSectionColors();
    t.percussionAccent = "#0f766e"; // a darker teal: 3:1 on a light panel
    t.defaultPartColor = "#c2c2cc";
    t.accent = "#3b82f6";
    t.windowBg = "#f8fafc"; // slate-50
    t.panelBg = "#e2e8f0";  // slate-200
    t.text = "#0f172a";     // slate-900
    t.widgetBg = "#cbd5e1"; // slate-300
    t.widgetHovered = "#94a3b8";
    t.widgetActive = "#64748b";
    t.light = true;
    return t;
}

Rgba ThemeDef::sectionRgba (SectionKind s) const
{
    auto it = sectionColors.find (s);
    const std::string& hex = it != sectionColors.end() ? it->second : defaultPartColor;
    return fallbackOr (hex, Rgba{ 0x4a, 0x4a, 0x55, 0xFF });
}
Rgba ThemeDef::accentRgba() const { return fallbackOr (accent, { 0x3b, 0x82, 0xf6, 0xFF }); }
Rgba ThemeDef::windowBgRgba() const { return fallbackOr (windowBg, { 0x0f, 0x17, 0x2a, 0xFF }); }
Rgba ThemeDef::panelBgRgba() const { return fallbackOr (panelBg, { 0x1e, 0x29, 0x3b, 0xFF }); }
Rgba ThemeDef::textRgba() const { return fallbackOr (text, { 0xf8, 0xfa, 0xfc, 0xFF }); }
Rgba ThemeDef::widgetBgRgba() const { return fallbackOr (widgetBg, { 0x33, 0x41, 0x55, 0xFF }); }
Rgba ThemeDef::widgetHoveredRgba() const { return fallbackOr (widgetHovered, { 0x47, 0x55, 0x69, 0xFF }); }
Rgba ThemeDef::widgetActiveRgba() const { return fallbackOr (widgetActive, { 0x64, 0x74, 0x8b, 0xFF }); }
Rgba ThemeDef::padColorRgba() const { return padColor ? fallbackOr (*padColor, widgetBgRgba()) : widgetBgRgba(); }
Rgba ThemeDef::padColorOnRgba() const { return padColorOn ? fallbackOr (*padColorOn, accentRgba()) : accentRgba(); }
Rgba ThemeDef::glowRgba() const { return glow ? fallbackOr (*glow, accentRgba()) : accentRgba(); }

Rgba ThemeDef::percussionAccentRgba() const
{
    const auto a = accentRgba();
    const Rgba turned{ a[1], a[2], a[0], a[3] }; // the accent's hue turned a third of the way round
    return percussionAccent ? fallbackOr (*percussionAccent, turned) : turned;
}
Rgba ThemeDef::percussionPadColorOnRgba() const
{ return percussionPadColorOn ? fallbackOr (*percussionPadColorOn, percussionAccentRgba()) : percussionAccentRgba(); }
Rgba ThemeDef::percussionPadColorRgba() const
{
    // Its accent at 40 %, over the panel: a pad of the layer, not a lit one.
    const auto p = percussionAccentRgba(), bg = panelBgRgba();
    const auto mix = [] (std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t> ((x * 2 + y * 3) / 5);
    };
    const Rgba dimmed{ mix (p[0], bg[0]), mix (p[1], bg[1]), mix (p[2], bg[2]), 0xFF };
    return percussionPadColor ? fallbackOr (*percussionPadColor, dimmed) : dimmed;
}
Rgba ThemeDef::hitLightRgba() const
{
    constexpr Rgba green{ 0x22, 0xc5, 0x5e, 0xFF }; // green-500
    return hitLight ? fallbackOr (*hitLight, green) : green;
}

namespace
{
/**
 * A colour between two others.
 * @param a the colour at 0.
 * @param b the colour at 1.
 * @param t 0..1.
 * @return the mix (opaque).
 */
Rgba mix (Rgba a, Rgba b, float t)
{
    Rgba out{ 0, 0, 0, 0xFF };
    for (int i = 0; i < 3; ++i)
        out[(std::size_t) i] =
            (std::uint8_t) std::lround (a[(std::size_t) i] + (b[(std::size_t) i] - a[(std::size_t) i]) * t);
    return out;
}
} // namespace

Rgba ThemeDef::globalBgRgba() const
{
    const auto derived = mix (windowBgRgba(), panelBgRgba(), 0.35f);
    return globalBg ? fallbackOr (*globalBg, derived) : derived;
}
Rgba ThemeDef::partsBgRgba() const
{
    const auto derived = mix (windowBgRgba(), panelBgRgba(), 0.7f);
    return partsBg ? fallbackOr (*partsBg, derived) : derived;
}
Rgba ThemeDef::padsBgRgba() const
{
    const auto derived = mix (windowBgRgba(), panelBgRgba(), 0.35f);
    return padsBg ? fallbackOr (*padsBg, derived) : derived;
}

} // namespace dp
