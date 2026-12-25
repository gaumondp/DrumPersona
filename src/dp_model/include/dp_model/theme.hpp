// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// UI theme definition. The model stays pure (no JUCE): colours are "#RRGGBB"/"#RRGGBBAA"
// strings, exposed as RGBA bytes via parseHexRgba. The plugin converts those to
// juce::Colour. A missing field falls back to the built-in default, so a
// partial theme only overrides what it names. Built-ins: Green, Amber, Blue and the Marble ones.

#include "dp_model/domain.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dp
{

using Rgba = std::array<std::uint8_t, 4>;

// One texture layer of a theme: the id of a grey image (the file name without its extension, in the
// plug-in or in the user's themes/surfaces folder), how strongly it shows, 0..1, and the angle
// the picture is turned by, in degrees (a picture of vertical streaks at 90 runs along the window).
struct SurfaceLayer
{
    std::string id;
    float strength{ 0.8f };
    float angle{ 0.0f };
};

/** @return whether `id` is a plain image name: 1 to 48 letters, digits, '-' or '_' (no folder, no dot). */
bool isSurfaceId (const std::string& id);

// Parse "#RRGGBB" or "#RRGGBBAA" (leading '#' optional) to RGBA. nullopt on any
// malformed input, so the caller falls back to a default rather than crash.
std::optional<Rgba> parseHexRgba (const std::string& s);

// A UI theme: per-section tint, accent, surfaces, widget states, pad colours
// and a few layout dimensions. All optional at the edges so a hand-written
// theme only overrides what it sets. The fields' defaults are the Green theme's.
struct ThemeDef
{
    std::uint32_t schemaVersion{ 1 };
    std::string name{ "Green" };            // shown in the picker
    std::map<SectionKind, std::string> sectionColors;
    std::string defaultPartColor{ "#4a4a55" };
    std::string accent{ "#35d07f" };
    std::string windowBg{ "#17181b" };
    std::string panelBg{ "#25282c" };
    std::string text{ "#cfd3d8" };
    std::string widgetBg{ "#121416" };
    std::string widgetHovered{ "#23272b" };
    std::string widgetActive{ "#3a3f46" };
    std::optional<std::string> padColor;      // rest; defaults to widgetBg
    std::optional<std::string> padColorOn;    // lit;  defaults to accent
    std::optional<std::string> hitLight;      // the mixer's hit light; defaults to green
    // The percussion layer's accent (its column, dials, dock), apart from the drums' `accent`.
    // Unset (a user's theme): the accent's hue turned, so the two layers still tell apart.
    std::optional<std::string> percussionAccent;
    std::optional<std::string> percussionPadColor;   // its pads at rest; defaults to the percussion accent, dimmed
    std::optional<std::string> percussionPadColorOn; // lit; defaults to the percussion accent
    // The card behind each section of the window (Global controls, Parts, Pads). Unset: between
    // windowBg and panelBg, Parts nearer the panel so it stands apart.
    std::optional<std::string> globalBg, partsBg, padsBg;
    // The colour of the readouts (the numbers under the dials) and of the glow round the lit parts (the
    // value ring, a lit switch). Unset: the readouts take the accent, and the ring has no halo.
    std::optional<std::string> glow;
    float fontSize{ 14.0f };
    // The texture of the surfaces (the window, and the cards, panels and pads unless `textureCards` is
    // off): up to two grey images, laid one over the other, each at its own strength. None: a flat colour.
    std::vector<SurfaceLayer> surfaces;
    // How much the edges of a raised surface are shaded (light on top, dark below), 0..1. 0: not at all.
    float shade{ 0.4f };
    // Whether the cards and panels carry the texture too (the default), or only the frame round them
    // (the window sheet, the header and the gaps): then the cards stay one flat colour.
    bool textureCards{ true };

    // Built-in themes: three flat colours, then the same three under the Marble texture (on the frame
    // only), the first of them once more with the picture turned 45 degrees.
    static ThemeDef green();
    static ThemeDef amber();
    static ThemeDef blue();
    static ThemeDef marbleGreen();
    static ThemeDef marbleBlue();
    static ThemeDef marbleAmber();
    static ThemeDef marbleBlue45();
    /** @return every built-in theme, in the picker's order. */
    static std::vector<ThemeDef> builtIns();

    /** @return the textures of the cards and panels: `surfaces`, or none when only the frame is textured. */
    std::vector<SurfaceLayer> cardSurfaces() const { return textureCards ? surfaces : std::vector<SurfaceLayer>{}; }
    // What the pickers show.
    std::string label() const { return name; }

    // RGBA getters (fall back to a sane default when a field is malformed).
    Rgba sectionRgba (SectionKind) const;
    Rgba accentRgba() const;
    Rgba windowBgRgba() const;
    Rgba panelBgRgba() const;
    Rgba textRgba() const;
    Rgba widgetBgRgba() const;
    Rgba widgetHoveredRgba() const;
    Rgba widgetActiveRgba() const;
    Rgba padColorRgba() const;
    Rgba padColorOnRgba() const;
    Rgba hitLightRgba() const;
    Rgba percussionAccentRgba() const;
    Rgba percussionPadColorRgba() const;
    Rgba percussionPadColorOnRgba() const;
    Rgba glowRgba() const; // the glow, else the accent
    Rgba globalBgRgba() const;
    Rgba partsBgRgba() const;
    Rgba padsBgRgba() const;
};

} // namespace dp
