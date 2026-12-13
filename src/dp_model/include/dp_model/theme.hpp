// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// UI theme definition. The model stays pure (no JUCE): colours are "#RRGGBB"/"#RRGGBBAA"
// strings, exposed as RGBA bytes via parseHexRgba. The plugin converts those to
// juce::Colour. A missing field falls back to the built-in default, so a
// partial theme only overrides what it names. Built-ins: Dark + Light.

#include "dp_model/domain.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace dp
{

using Rgba = std::array<std::uint8_t, 4>;

// Parse "#RRGGBB" or "#RRGGBBAA" (leading '#' optional) to RGBA. nullopt on any
// malformed input, so the caller falls back to a default rather than crash.
std::optional<Rgba> parseHexRgba (const std::string& s);

// A UI theme: per-section tint, accent, surfaces, widget states, pad colours,
// a light flag and a few layout dimensions. All optional at the edges so a
// hand-written theme only overrides what it sets.
struct ThemeDef
{
    std::uint32_t schemaVersion{ 1 };
    std::string name{ "Dark" };             // shown in the picker
    std::map<SectionKind, std::string> sectionColors;
    std::string defaultPartColor{ "#4a4a55" };
    std::string accent{ "#3b82f6" };
    std::string windowBg{ "#0f172a" }; // slate-900
    std::string panelBg{ "#1e293b" }; // slate-800
    std::string text{ "#f8fafc" }; // slate-50
    std::string widgetBg{ "#334155" }; // slate-700
    std::string widgetHovered{ "#475569" }; // slate-600
    std::string widgetActive{ "#64748b" }; // slate-500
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
    // The material: "Simple" (flat, the default) or "Metal" (bevelled knobs, brushed cards, wells).
    std::string style{ "Simple" };
    // The colour of the glow round a Metal theme's lit parts (the value ring, a lit switch). Unset: no
    // halo on the ring, and the accent on a switch.
    std::optional<std::string> glow;
    bool light{ false };
    float fontSize{ 14.0f };

    // Built-in themes.
    static ThemeDef defaultDark();
    static ThemeDef lightTheme();
    static ThemeDef graphite();
    static ThemeDef aluminum();
    static ThemeDef cyberAnalog();

    // What the pickers show: "<name> - <style>".
    std::string label() const { return name + " - " + style; }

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
