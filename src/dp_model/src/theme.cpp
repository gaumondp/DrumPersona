// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/theme.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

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

bool isSurfaceId (const std::string& id)
{
    if (id.empty() || id.size() > 48) return false;
    for (const char c : id)
        if (! ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return false;
    return true;
}

namespace
{
/**
 * One of the three colours: the fields' defaults (a dark, flat console), with an accent and a glow.
 * The percussion layer takes the same accent: its column is told apart by its frame.
 * @param name the theme's name.
 * @param accent the colour of everything lit.
 * @param glow the colour of the readouts and of the halo round the lit parts.
 * @return the theme, flat.
 */
ThemeDef colour (const char* name, const char* accent, const char* glow)
{
    ThemeDef t;
    t.name = name;
    t.sectionColors = darkSectionColors();
    t.accent = accent;
    t.percussionAccent = accent;
    t.glow = glow;
    return t;
}

/**
 * A colour under the Marble texture, on the frame only: the window sheet, the header and the gaps
 * between the cards. The cards stay flat.
 * @param t the flat theme.
 * @param name the new name.
 * @return the theme, with its frame textured.
 */
ThemeDef marble (ThemeDef t, const char* name)
{
    t.name = name;
    t.surfaces = { { "surface-imperfections", 0.65f, 0.0f } };
    t.textureCards = false;
    return t;
}
} // namespace

ThemeDef ThemeDef::green() { return colour ("Green", "#35d07f", "#4be28f"); }
ThemeDef ThemeDef::amber() { return colour ("Amber", "#f59e0b", "#ffb340"); }
ThemeDef ThemeDef::blue() { return colour ("Blue", "#3b9cff", "#6cb8ff"); }
ThemeDef ThemeDef::marbleGreen() { return marble (green(), "Marble Green"); }
ThemeDef ThemeDef::marbleBlue() { return marble (blue(), "Marble Blue"); }
ThemeDef ThemeDef::marbleAmber() { return marble (amber(), "Marble Amber"); }

ThemeDef ThemeDef::marbleBlue45()
{
    ThemeDef t = marble (blue(), "Marble Blue 45");
    t.surfaces[0].angle = 45.0f; // the picture turned
    return t;
}

std::vector<ThemeDef> ThemeDef::builtIns()
{ return { green(), amber(), blue(), marbleGreen(), marbleBlue(), marbleAmber(), marbleBlue45() }; }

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
