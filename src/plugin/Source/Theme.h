// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "HoverTip.h"
#include "Surfaces.h"
#include "dp_model/theme.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <array>
#include <optional>

// Bridge from the pure dp::ThemeDef (dp_model) to a JUCE LookAndFeel. The model
// owns the palette (hex strings, built-in Default/Light, our own section
// tints); this maps a chosen ThemeDef onto JUCE's colour ids so every native
// widget (ComboBox, TextButton, Slider, PopupMenu, Tooltip) follows the theme.
// Changing theme = rebuild this with another ThemeDef and reapply it.
namespace dp::theme
{
inline juce::Colour toColour (Rgba c) { return juce::Colour (c[0], c[1], c[2], c[3]); }

// WCAG 2.x contrast ratio between two opaque colours (asserted in a test).
inline double contrastRatio (juce::Colour a, juce::Colour b)
{
    auto lum = [] (juce::Colour c) {
        auto ch = [] (double v) {
            v /= 255.0;
            return v <= 0.03928 ? v / 12.92 : std::pow ((v + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * ch (c.getRed()) + 0.7152 * ch (c.getGreen()) + 0.0722 * ch (c.getBlue());
    };
    const double la = lum (a), lb = lum (b);
    return (juce::jmax (la, lb) + 0.05) / (juce::jmin (la, lb) + 0.05);
}

/**
 * `colour`, moved toward `toward` just far enough to stand `ratio`:1 against `back` (a control's
 * outline seen on its panel, WCAG 1.4.11): unchanged when it already does.
 * @param colour the colour the theme gives.
 * @param back the colour behind it.
 * @param toward the colour to move toward (the theme's text, which stands out on its panel).
 * @param ratio the contrast to reach.
 * @return the colour.
 */
inline juce::Colour standOut (juce::Colour colour, juce::Colour back, juce::Colour toward, double ratio = 3.0)
{
    for (int step = 0; step < 20; ++step) // 5 % at a time toward `toward`
        if (const auto c = colour.interpolatedWith (toward, (float) step * 0.05f); contrastRatio (c, back) >= ratio)
            return c;
    return toward;
}

/**
 * Text to write on a colour of the theme (a part's kind tint): white or black, whichever reads
 * better. One of the two always reaches 4.58:1 (WCAG AA for small text), on any colour.
 * @param back the colour behind the text.
 * @return white or black.
 */
inline juce::Colour readableOn (juce::Colour back)
{
    return contrastRatio (back, juce::Colours::white) >= contrastRatio (back, juce::Colours::black)
        ? juce::Colours::white
        : juce::Colours::black;
}

/**
 * The UI font: same result as the deprecated juce::Font (height, style), which
 * uses legacy metrics and the default sans-serif face (juce_Font.cpp
 * legacyArgs). Plain FontOptions would switch to portable metrics and resize
 * every label.
 * @param height JUCE font height in pixels.
 * @param styleFlags juce::Font::plain / bold / italic.
 * @return the font.
 */
inline juce::Font font (float height, int styleFlags = juce::Font::plain)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), height, styleFlags)
                           .withMetricsKind (juce::TypefaceMetricsKind::legacy));
}

/**
 * Seeded brightness of each concentric ring on a Metal knob body (positive lighter, negative
 * darker), the round counterpart of the cards' grain. Built once.
 * @return one value per ring.
 */
inline const std::array<float, 64>& knobRings()
{
    static const std::array<float, 64> rings = [] {
        std::array<float, 64> r{};
        juce::Random rnd (0x6b6e6f62); // fixed seed
        for (auto& v : r) v = (rnd.nextFloat() - 0.5f) * 0.14f;
        return r;
    }();
    return rings;
}

/**
 * A colour with a theme's texture over it: the flat colour, then each layer of the theme's
 * surfaces (a grey picture laid down at kLogicalSize, tiled, at the layer's strength). The flat
 * colour stays what the text is measured against; the texture only lightens and darkens around
 * it (see dp_model/surface.hpp). No texture: the flat colour.
 * @param g the target.
 * @param area the surface.
 * @param base the colour of the surface.
 * @param radius the corner radius.
 * @param layers the theme's textures.
 * @param origin where the texture starts. Unset, it is the area's corner; the same point for
 *        several surfaces cuts them all from one sheet.
 */
inline void paintTexture (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour base, float radius,
                          const std::vector<dp::SurfaceLayer>& layers,
                          std::optional<juce::Point<float>> origin = std::nullopt)
{
    g.setColour (base);
    g.fillRoundedRectangle (area, radius);
    const auto start = origin.value_or (area.getPosition());
    for (const auto& layer : layers)
    {
        const auto& relief = SurfaceLibrary::get().relief (layer.id);
        if (! relief.isValid() || layer.strength <= 0.0f) continue;
        const float scale = (float) SurfaceLibrary::kLogicalSize / (float) relief.getWidth();
        juce::FillType fill (relief,
                             juce::AffineTransform::scale (scale)
                                 .rotated (juce::degreesToRadians (layer.angle))
                                 .translated (start.x, start.y));
        fill.setOpacity (layer.strength);
        g.setFillType (fill);
        g.fillRoundedRectangle (area, radius);
    }
}

/**
 * The shading of a raised surface's edges: a light line and a soft light along the top, a dark
 * line and a deeper shadow along the bottom, the left a little lit and the right shaded.
 * @param g the target.
 * @param area the surface.
 * @param radius the corner radius.
 * @param shade how strong, 0..1 (0 draws nothing).
 */
inline void paintEdges (juce::Graphics& g, juce::Rectangle<float> area, float radius, float shade)
{
    if (shade <= 0.0f || area.isEmpty()) return;
    juce::Graphics::ScopedSaveState state (g);
    juce::Path shape;
    shape.addRoundedRectangle (area, radius);
    g.reduceClipRegion (shape);
    const float depth = juce::jlimit (3.0f, 16.0f, juce::jmin (area.getWidth(), area.getHeight()) * 0.14f);
    auto fade = [&] (juce::Colour edge, juce::Point<float> from, juce::Point<float> to, juce::Rectangle<float> band) {
        g.setGradientFill (juce::ColourGradient (edge, from, edge.withAlpha (0.0f), to, false));
        g.fillRect (band);
    };
    const auto white = juce::Colours::white, black = juce::Colours::black;
    fade (black.withAlpha (0.30f * shade), area.getBottomLeft(), area.getBottomLeft().translated (0.0f, -depth),
          area.withTop (area.getBottom() - depth));
    fade (white.withAlpha (0.10f * shade), area.getTopLeft(), area.getTopLeft().translated (0.0f, depth * 0.5f),
          area.withHeight (depth * 0.5f));
    fade (black.withAlpha (0.16f * shade), area.getTopRight(), area.getTopRight().translated (-depth * 0.6f, 0.0f),
          area.withLeft (area.getRight() - depth * 0.6f));
    fade (white.withAlpha (0.06f * shade), area.getTopLeft(), area.getTopLeft().translated (depth * 0.6f, 0.0f),
          area.withWidth (depth * 0.6f));
    g.setColour (white.withAlpha (0.17f * shade));
    g.fillRect (area.withHeight (1.0f));
    g.setColour (black.withAlpha (0.50f * shade));
    g.fillRect (area.withTop (area.getBottom() - 1.0f));
}

/**
 * A surface: its colour, its texture, and the shading of its edges.
 * @param g the target.
 * @param area the surface.
 * @param base the colour of the surface.
 * @param radius the corner radius.
 * @param layers the theme's textures.
 * @param shade the theme's edge shading.
 * @param origin where the texture starts (see paintTexture).
 */
inline void paintSurface (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour base, float radius,
                          const std::vector<dp::SurfaceLayer>& layers, float shade,
                          std::optional<juce::Point<float>> origin = std::nullopt)
{
    paintTexture (g, area, base, radius, layers, origin);
    paintEdges (g, area, radius, shade);
}

/** As above, with the textures and the shading of a theme. */
inline void paintSurface (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour base, float radius,
                          const dp::ThemeDef& t, std::optional<juce::Point<float>> origin = std::nullopt)
{ paintSurface (g, area, base, radius, t.cardSurfaces(), t.shade, origin); }

/**
 * A panel in the theme's panel colour, with the theme's texture and edges.
 * @param g the target.
 * @param area the panel.
 * @param t the theme.
 * @param radius the corner radius.
 * @param origin where the texture starts (the same point for panels that sit side by side).
 */
inline void paintPanel (juce::Graphics& g, juce::Rectangle<float> area, const dp::ThemeDef& t, float radius,
                        juce::Point<float> origin)
{ paintSurface (g, area, toColour (t.panelBgRgba()), radius, t, origin); }

/**
 * The title bar of a section: a plate a little lighter than the card, a pale
 * line along its top. The title and the fold chevron are drawn over it by the caller.
 * @param g the target.
 * @param bar the title row.
 * @param t the theme.
 */
inline void paintTitleBar (juce::Graphics& g, juce::Rectangle<float> bar, const dp::ThemeDef& t)
{
    bar = bar.reduced (0.0f, 1.0f);
    g.setColour (toColour (t.widgetActiveRgba()).withAlpha (0.35f));
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (bar.withHeight (1.0f).reduced (3.0f, 0.0f));
}

class DpLookAndFeel : public juce::LookAndFeel_V4
{
public:
    explicit DpLookAndFeel (const dp::ThemeDef& t) { apply (t); }

    /** @return the theme this look is drawn in (an alert window made for a component copies it). */
    const dp::ThemeDef& theme() const { return theme_; }

    /**
     * The colour of the round or triangular sign in an alert window. JUCE's own is a fixed teal;
     * here a notice or a question takes the theme's accent, a warning a red.
     * @param type the alert's icon.
     */
    juce::Colour alertIconColour (juce::MessageBoxIconType type) const
    {
        return type == juce::MessageBoxIconType::WarningIcon ? juce::Colour (0xffff2a00).withAlpha (0.4f)
                                                             : accent_.withAlpha (0.4f);
    }

    /** As JUCE's LookAndFeel_V4 draws an alert, with the sign in alertIconColour(). */
    void drawAlertBox (juce::Graphics& g, juce::AlertWindow& alert, const juce::Rectangle<int>& textArea,
                       juce::TextLayout& textLayout) override
    {
        const float cornerSize = 4.0f;
        g.setColour (alert.findColour (juce::AlertWindow::outlineColourId));
        g.drawRoundedRectangle (alert.getLocalBounds().toFloat(), cornerSize, 2.0f);

        const auto bounds = alert.getLocalBounds().reduced (1);
        g.reduceClipRegion (bounds);
        g.setColour (alert.findColour (juce::AlertWindow::backgroundColourId));
        g.fillRoundedRectangle (bounds.toFloat(), cornerSize);

        int iconSpaceUsed = 0;
        const int iconWidth = 80;
        int iconSize = juce::jmin (iconWidth + 50, bounds.getHeight() + 20);
        if (alert.containsAnyExtraComponents() || alert.getNumButtons() > 2)
            iconSize = juce::jmin (iconSize, textArea.getHeight() + 50);
        const juce::Rectangle<int> iconRect (iconSize / -10, iconSize / -10, iconSize, iconSize);

        const auto type = alert.getAlertType();
        if (type != juce::MessageBoxIconType::NoIcon)
        {
            juce::Path icon;
            char character = '?';
            if (type == juce::MessageBoxIconType::WarningIcon)
            {
                character = '!';
                icon.addTriangle ((float) iconRect.getX() + (float) iconRect.getWidth() * 0.5f, (float) iconRect.getY(),
                                  (float) iconRect.getRight(), (float) iconRect.getBottom(), (float) iconRect.getX(),
                                  (float) iconRect.getBottom());
                icon = icon.createPathWithRoundedCorners (5.0f);
            }
            else
            {
                if (type == juce::MessageBoxIconType::InfoIcon) character = 'i';
                icon.addEllipse (iconRect.toFloat());
            }
            juce::GlyphArrangement ga;
            ga.addFittedText (juce::Font (juce::FontOptions ((float) iconRect.getHeight() * 0.9f, juce::Font::bold)),
                              juce::String::charToString ((juce::juce_wchar) (juce::uint8) character),
                              (float) iconRect.getX(), (float) iconRect.getY(), (float) iconRect.getWidth(),
                              (float) iconRect.getHeight(), juce::Justification::centred, false);
            ga.createPath (icon);
            icon.setUsingNonZeroWinding (false);
            g.setColour (alertIconColour (type));
            g.fillPath (icon);
            iconSpaceUsed = iconWidth;
        }

        g.setColour (alert.findColour (juce::AlertWindow::textColourId));
        const juce::Rectangle<int> alertBounds (bounds.getX() + iconSpaceUsed, 30, bounds.getWidth(),
                                                bounds.getHeight() - getAlertWindowButtonHeight() - 20);
        textLayout.draw (g, alertBounds.toFloat());
    }

    void apply (const dp::ThemeDef& t)
    {
        fontSize_ = t.fontSize > 1.0f ? t.fontSize : 14.0f;
        const auto window = toColour (t.windowBgRgba());
        const auto panel = toColour (t.panelBgRgba());
        const auto widget = toColour (t.widgetBgRgba());
        const auto border = toColour (t.widgetActiveRgba());
        const auto text = toColour (t.textRgba());
        const auto accent = toColour (t.accentRgba());
        // Readable text on the accent: white or near-black by luminance.
        const auto onAccent =
            contrastRatio (accent, juce::Colours::white) >= contrastRatio (accent, juce::Colour (0xff0f172a))
            ? juce::Colours::white
            : juce::Colour (0xff0f172a);

        setColour (juce::ResizableWindow::backgroundColourId, window);
        setColour (juce::Label::textColourId, text);
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, text);
        setColour (juce::ToggleButton::tickDisabledColourId, text.withAlpha (0.4f));
        setColour (juce::Slider::textBoxBackgroundColourId, widget.withAlpha (0.0f));

        setColour (juce::ComboBox::backgroundColourId, panel);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::outlineColourId, border);
        setColour (juce::ComboBox::arrowColourId, text);
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
        setColour (juce::PopupMenu::highlightedTextColourId, onAccent);
        // Lists (the note picker, the kit pads): the panel surface, the theme's text.
        setColour (juce::ListBox::backgroundColourId, panel);
        setColour (juce::ListBox::textColourId, text);
        setColour (juce::ListBox::outlineColourId, border);

        setColour (juce::TextButton::buttonColourId, widget);
        setColour (juce::TextButton::textColourOffId, text);
        // A button that is "on" (a selected choice) is the accent, with its readable text on it.
        // Without this JUCE keeps its own dark default, and the on-text is unreadable on it.
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOnId, onAccent);

        // Tabs follow the theme: the bar background, idle tab text, and the
        // selected ('front') tab text. Without this the TabbedComponent keeps
        // JUCE's default dark colours and looks wrong in the Light theme.
        setColour (juce::TabbedComponent::backgroundColourId, window);
        setColour (juce::TabbedComponent::outlineColourId, border);
        setColour (juce::TabbedButtonBar::tabOutlineColourId, border);
        setColour (juce::TabbedButtonBar::tabTextColourId, text);
        setColour (juce::TabbedButtonBar::frontOutlineColourId, accent);
        setColour (juce::TabbedButtonBar::frontTextColourId, accent);

        // A dial's empty arc and a linear slider's empty track: the border, seen on the panel (3:1);
        // the filled part in the accent. Without the slider's two JUCE keeps its own scheme's
        // (LookAndFeel_V4 initialiseColours), a dark track nearly lost on a dark panel.
        const auto track = standOut (border, panel, text);
        setColour (juce::Slider::rotarySliderFillColourId, accent);
        setColour (juce::Slider::rotarySliderOutlineColourId, track);
        setColour (juce::Slider::backgroundColourId, track);
        setColour (juce::Slider::trackColourId, accent);
        setColour (juce::Slider::thumbColourId, accent);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, border);

        // A tooltip floats over the panel: white on a light theme, darker than the panel on a dark
        // one, its text black or white (the more readable), edged in the text colour so the box
        // stands out from whatever is under it.
        const bool lightPanel =
            contrastRatio (panel, juce::Colours::black) > contrastRatio (panel, juce::Colours::white);
        const auto tipBack = lightPanel ? juce::Colours::white : panel.interpolatedWith (juce::Colours::black, 0.6f);
        setColour (juce::TooltipWindow::backgroundColourId, tipBack);
        setColour (juce::TooltipWindow::textColourId, readableOn (tipBack));
        setColour (juce::TooltipWindow::outlineColourId, text);

        // A text box (the About text, a name field) and an alert window: without these they keep
        // JUCE's default dark blue-grey, whatever the theme is.
        setColour (juce::TextEditor::backgroundColourId, panel);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, border);
        setColour (juce::TextEditor::focusedOutlineColourId, accent);
        setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
        setColour (juce::TextEditor::highlightedTextColourId, text);
        setColour (juce::CaretComponent::caretColourId, text);
        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, border);

        // Cached for the dpSwitch toggle (not JUCE colour ids).
        theme_ = t;
        hasGlow_ = t.glow.has_value();
        glow_ = toColour (t.glowRgba());
        windowBg_ = window;
        setColour (juce::ScrollBar::thumbColourId, accent);
        panelBg_ = panel;
        border_ = border;
        accent_ = accent;
    }

    // Drive the base widget fonts from the theme's fontSize (a theme can
    // scale the whole UI type). Labels, combos and buttons pick this up.
    // A label keeps the font it asked for (Label::setFont, as LookAndFeel_V2
    // does): its style (a bold title) and its size, never below the theme's
    // size so a caption stays readable.
    juce::Font getLabelFont (juce::Label& label) override
    {
        const auto own = label.getFont();
        return dp::theme::font (std::max (fontSize_, own.getHeight()), own.getStyleFlags());
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return dp::theme::font (fontSize_); }
    juce::Font getTextButtonFont (juce::TextButton&, int /*buttonHeight*/) override
    { return dp::theme::font (fontSize_); }

    /**
     * The font of one menu entry: a sub-menu that holds the ticked (selected) entry, at any
     * depth, is titled in bold, so the folder of the current style, drummer or kit stands
     * out; every other entry keeps the plain menu font.
     * @param item the entry about to be drawn.
     * @return its font.
     */
    juce::Font popupMenuFontFor (const juce::PopupMenu::Item& item)
    {
        const auto plain = juce::LookAndFeel_V4::getPopupMenuFont();
        return item.subMenu != nullptr && holdsTicked (*item.subMenu) ? plain.boldened() : plain;
    }

    juce::Font getPopupMenuFont() override
    { return drawing_ != nullptr ? popupMenuFontFor (*drawing_) : juce::LookAndFeel_V4::getPopupMenuFont(); }

    /**
     * V4's drawing, with the entry's own font (popupMenuFontFor): V4 asks getPopupMenuFont
     * while it draws, so the entry is kept in hand for that call.
     */
    void drawPopupMenuItemWithOptions (juce::Graphics& g, const juce::Rectangle<int>& area, bool isHighlighted,
                                       const juce::PopupMenu::Item& item,
                                       const juce::PopupMenu::Options& options) override
    {
        drawing_ = &item;
        juce::LookAndFeel_V4::drawPopupMenuItemWithOptions (g, area, isHighlighted, item, options);
        drawing_ = nullptr;
    }

    /**
     * A rotary dial: a value ring around a silver body turned from one piece of metal (lit top-left,
     * shaded bottom-right, fine concentric rings, a dark rim, a soft highlight) with a pointer at the
     * value, and a shadow under the body. The text box below is a display (see drawLabel).
     */
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const float ringW = juce::jmax (2.0f, radius * 0.12f);
        const float ringR = radius - ringW * 0.5f;
        const float alpha = slider.isEnabled() ? 1.0f : 0.5f;

        auto arc = [&] (float from, float to) {
            juce::Path p;
            p.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, from, to, true);
            return p;
        };
        const juce::PathStrokeType stroke (ringW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (slider.findColour (juce::Slider::rotarySliderOutlineColourId).withMultipliedAlpha (alpha));
        g.strokePath (arc (rotaryStartAngle, rotaryEndAngle), stroke);
        if (slider.isEnabled() && sliderPos > 0.0f)
        {
            if (hasGlow_)
                for (const auto [widthScale, alphaGlow] : { std::pair{ 2.8f, 0.14f }, std::pair{ 1.9f, 0.22f } })
                {
                    g.setColour (glow_.withAlpha (alphaGlow));
                    g.strokePath (arc (rotaryStartAngle, angle),
                                  juce::PathStrokeType (ringW * widthScale, juce::PathStrokeType::curved,
                                                        juce::PathStrokeType::rounded));
                }
            g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId));
            g.strokePath (arc (rotaryStartAngle, angle), stroke);
        }

        // The body, turned from one piece of metal: a gentler lit-to-shade gradient, fine concentric
        // rings (a seeded grain, like the cards' but round), and two opposite light wedges that
        // stay put while the pointer turns, as the sheen on a machined knob does.
        const auto body = juce::Rectangle<float> (radius * 1.5f, radius * 1.5f).withCentre (centre);
        {
            // The shadow the body casts on the plate: a soft dark disc, a little lower than the body
            // (the light comes from the top left, above the window).
            const float bodyR = body.getWidth() * 0.5f;
            const auto shadowCentre = centre.translated (0.0f, bodyR * 0.07f);
            juce::ColourGradient shadow (juce::Colours::black.withAlpha (0.55f * alpha), shadowCentre,
                                         juce::Colours::black.withAlpha (0.0f),
                                         shadowCentre.translated (bodyR * 1.14f, 0.0f), true);
            shadow.addColour (0.88, juce::Colours::black.withAlpha (0.45f * alpha));
            g.setGradientFill (shadow);
            g.fillEllipse (juce::Rectangle<float> (bodyR * 2.3f, bodyR * 2.3f).withCentre (shadowCentre));
        }
        {
            juce::Graphics::ScopedSaveState state (g);
            juce::Path disc;
            disc.addEllipse (body);
            g.reduceClipRegion (disc);
            g.setGradientFill (juce::ColourGradient (bodyColour_.brighter (0.3f), body.getTopLeft(),
                                                     bodyColour_.darker (0.3f), body.getBottomRight(), false));
            g.fillEllipse (body);
            const float outer = body.getWidth() * 0.5f;
            const auto& rings = knobRings();
            for (int i = 1; (float) i * 1.5f < outer; ++i)
            {
                const float v = rings[(std::size_t) i % rings.size()];
                const float d = 2.0f * (float) i * 1.5f;
                g.setColour ((v > 0 ? juce::Colours::white : juce::Colours::black).withAlpha (std::abs (v)));
                g.drawEllipse (juce::Rectangle<float> (d, d).withCentre (centre), 1.0f);
            }
            const float sheen = juce::MathConstants<float>::pi / 4.0f; // lit from the top left
            for (const float half : { 0.7f, 0.3f }) // a wide faint wedge, a narrow brighter one
                for (const float side : { 0.0f, juce::MathConstants<float>::pi })
                {
                    juce::Path wedge;
                    wedge.addPieSegment (body.expanded (2.0f), -sheen + side - half, -sheen + side + half, 0.0f);
                    g.setColour (juce::Colours::white.withAlpha ((half > 0.5f ? 0.05f : 0.08f) * alpha));
                    g.fillPath (wedge);
                }
        }
        g.setColour (juce::Colours::black.withAlpha (0.55f * alpha));
        g.drawEllipse (body, 1.2f);
        g.setColour (juce::Colours::white.withAlpha (0.14f * alpha));
        g.drawEllipse (body.reduced (1.5f), 1.0f);

        const float a = angle - juce::MathConstants<float>::halfPi;
        const juce::Point<float> from (centre.x + std::cos (a) * body.getWidth() * 0.18f,
                                       centre.y + std::sin (a) * body.getWidth() * 0.18f);
        const juce::Point<float> to (centre.x + std::cos (a) * body.getWidth() * 0.42f,
                                     centre.y + std::sin (a) * body.getWidth() * 0.42f);
        g.setColour (slider.findColour (juce::Slider::thumbColourId).withMultipliedAlpha (alpha));
        g.drawLine ({ from, to }, juce::jmax (2.0f, radius * 0.07f));
    }

    // Tabs: apart (3 px), round at the top, the front one joined to the plate under it. No shadow
    // or dark line behind the bar: the card behind shows through (see dp::ui::FramedTabs).
    int getTabButtonOverlap (int /*tabDepth*/) override { return -3; }
    int getTabButtonSpaceAroundImage() override { return 0; }

    /**
     * The width of a tab: its word, with room on both sides.
     * @param button the tab.
     * @param tabDepth the bar's height.
     * @return the width in pixels.
     */
    int getTabButtonBestWidth (juce::TabBarButton& button, int tabDepth) override
    {
        const auto font = getTabButtonFont (button, (float) tabDepth);
        return juce::GlyphArrangement::getStringWidthInt (font, button.getButtonText().trim()) + 24;
    }

    /**
     * One tab: a plate with round top corners. The front one has the colour of the plate under it
     * and no line along its foot; the others are darker, and a little lighter under the mouse.
     */
    void drawTabButton (juce::TabBarButton& button, juce::Graphics& g, bool isMouseOver, bool isMouseDown) override
    {
        const auto area = button.getActiveArea().toFloat();
        const bool front = button.isFrontTab();
        const auto plate = button.getTabBackgroundColour();
        auto fill = front ? plate : plate.interpolatedWith (windowBg_, 0.55f);
        if (! front && (isMouseOver || isMouseDown)) fill = fill.brighter (0.12f);
        juce::Path shape;
        shape.addRoundedRectangle (area.getX(), area.getY(), area.getWidth(), area.getHeight(), 6.0f, 6.0f, true, true,
                                   false, false);
        g.setColour (fill);
        g.fillPath (shape);
        {
            juce::Graphics::ScopedSaveState state (g);
            if (front) g.excludeClipRegion (button.getActiveArea().removeFromBottom (1));
            g.setColour (button
                             .findColour (front ? juce::TabbedButtonBar::frontOutlineColourId
                                                : juce::TabbedButtonBar::tabOutlineColourId,
                                          false)
                             .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));
            g.strokePath (shape, juce::PathStrokeType (front ? 1.0f : 0.5f));
        }
        if (front)
        {
            g.setColour (fill);
            g.fillRect (button.getActiveArea().removeFromBottom (1));
        }
        drawTabButtonText (button, g, isMouseOver, isMouseDown);
    }

    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&, int, int) override {}

    /**
     * A value box (the number under a dial, beside a slider) is a display: a near-black well with a
     * shadow along its top edge, the number in the theme's glow colour. Every other label is V4's.
     */
    void drawLabel (juce::Graphics& g, juce::Label& label) override
    {
        if (dynamic_cast<juce::Slider*> (label.getParentComponent()) != nullptr)
        {
            // A display: a near-black well, the number in the glow colour with a soft halo.
            const auto r = label.getLocalBounds().toFloat();
            g.setColour (juce::Colour (0xff08090a));
            g.fillRoundedRectangle (r, 3.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.6f), r.getX(), r.getY(),
                                                     juce::Colours::transparentBlack, r.getX(), r.getY() + 6.0f,
                                                     false));
            g.fillRoundedRectangle (r, 3.0f);
            if (! label.isBeingEdited())
            {
                const auto area = label.getBorderSize().subtractedFrom (label.getLocalBounds());
                g.setFont (getLabelFont (label));
                g.setColour (glow_.withAlpha (0.25f));
                g.drawFittedText (label.getText(), area.translated (0, 1), label.getJustificationType(), 1, 1.0f);
                g.drawFittedText (label.getText(), area.translated (1, 0), label.getJustificationType(), 1, 1.0f);
                g.setColour (glow_);
                g.drawFittedText (label.getText(), area, label.getJustificationType(), 1, 1.0f);
            }
            return;
        }
        juce::LookAndFeel_V4::drawLabel (g, label);
    }

    /**
     * A ToggleButton with the "dpRadio" property draws its box as a round radio: a ring, and the
     * accent dot when it is the one chosen. The others keep LookAndFeel_V4's rounded tick box.
     * LookAndFeel_V4::drawToggleButton calls this, so the layout, the text and the keyboard focus
     * stay JUCE's.
     */
    void drawTickBox (juce::Graphics& g, juce::Component& c, float x, float y, float w, float h, bool ticked,
                      bool enabled, bool highlighted, bool down) override
    {
        if (! (bool) c.getProperties()["dpRadio"])
        {
            juce::LookAndFeel_V4::drawTickBox (g, c, x, y, w, h, ticked, enabled, highlighted, down);
            return;
        }
        const float alpha = enabled ? 1.0f : 0.5f;
        const auto ring = juce::Rectangle<float> (x, y, w, h).reduced (1.0f);
        g.setColour ((highlighted ? accent_ : border_).withMultipliedAlpha (alpha));
        g.drawEllipse (ring, highlighted ? 2.0f : 1.5f);
        if (ticked)
        {
            g.setColour (accent_.withMultipliedAlpha (alpha));
            g.fillEllipse (ring.reduced (ring.getWidth() * 0.25f));
        }
    }

    /**
     * A ToggleButton with the "dpSwitch" property draws as an on/off switch (a
     * track and a knob, the accent when on) instead of a tick box; the others
     * keep LookAndFeel_V4's. Only the drawing changes: the button keeps its
     * toggle role for the keyboard and screen readers. Layout follows V4's
     * drawToggleButton (text after the control, same font size).
     */
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool down) override
    {
        if (! (bool) button.getProperties()["dpSwitch"])
        {
            juce::LookAndFeel_V4::drawToggleButton (g, button, highlighted, down);
            return;
        }
        const float fontSize = juce::jmin (15.0f, (float) button.getHeight() * 0.75f);
        const float h = fontSize * 1.1f, w = h * 1.8f;
        const juce::Rectangle<float> track (4.0f, ((float) button.getHeight() - h) * 0.5f, w, h);
        const bool on = button.getToggleState();
        const float alpha = button.isEnabled() ? 1.0f : 0.5f;
        if (on && button.isEnabled())
        {
            // The LED: a soft glow of the accent around the lit track.
            g.setGradientFill (juce::ColourGradient ((hasGlow_ ? glow_ : accent_).withAlpha (0.45f), track.getCentre(),
                                                     (hasGlow_ ? glow_ : accent_).withAlpha (0.0f),
                                                     track.getCentre().translated (w * 0.85f, 0.0f), true));
            g.fillEllipse (track.expanded (w * 0.45f, h * 0.9f));
        }
        g.setColour ((on ? accent_ : panelBg_.contrasting (highlighted ? 0.20f : 0.12f)).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (track, h * 0.5f);
        g.setColour ((button.hasKeyboardFocus (true) ? accent_.brighter (0.4f) : border_).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (track, h * 0.5f, button.hasKeyboardFocus (true) ? 2.0f : 1.0f);
        const float k = h - 4.0f;
        g.setColour (juce::Colours::white.withMultipliedAlpha (alpha));
        g.fillEllipse (on ? track.getRight() - k - 2.0f : track.getX() + 2.0f, track.getY() + 2.0f, k, k);

        g.setColour (button.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (alpha));
        g.setFont (fontSize);
        g.drawFittedText (button.getButtonText(),
                          button.getLocalBounds().withTrimmedLeft (juce::roundToInt (w) + 10).withTrimmedRight (2),
                          juce::Justification::centredLeft, 10);
    }

private:
    dp::ThemeDef theme_;      // the theme this look was applied with
    juce::Colour windowBg_;
    juce::Colour glow_;
    bool hasGlow_{ false }; // the theme gives its lit parts a halo
    juce::Colour bodyColour_{ 0xff8a9099 }; // the knob body: silver
    /**
     * Whether a menu holds the ticked entry, in itself or in one of its sub-menus.
     * @param menu the menu.
     * @return true when an entry inside is ticked.
     */
    static bool holdsTicked (const juce::PopupMenu& menu)
    {
        for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
            if (it.getItem().isTicked) return true;
        return false;
    }

    const juce::PopupMenu::Item* drawing_{ nullptr };
    float fontSize_{ 14.0f };
    juce::Colour panelBg_{ 0xff1e293b }, border_{ 0xff64748b }, accent_{ 0xff3b82f6 };
};

/**
 * A single-click header for a ConcertinaPanel group (installed with
 * ConcertinaPanel::setCustomPanelHeader): JUCE's own header toggles on a
 * DOUBLE click and starts a drag on a single one (juce_ConcertinaPanel.cpp,
 * PanelHolder), which no user guesses. Draws the title and an open/closed
 * chevron, themed; a click opens the group fully or closes it.
 */
struct AccordionHeader : juce::Component
{
    /**
     * @param p the concertina.
     * @param c the group's content (what opens and closes).
     * @param t the title.
     * @param th the current theme, read at each paint.
     */
    AccordionHeader (juce::ConcertinaPanel& p, juce::Component& c, juce::String t, std::function<dp::ThemeDef()> th)
        : panel_ (p), content_ (c), title_ (std::move (t)), theme_ (std::move (th))
    {
        juce::Component::setTitle (title_); // what a screen reader says for the header
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! panel_.expandPanelFully (&content_, true)) panel_.setPanelSize (&content_, 0, true);
    }

    /**
     * The title drawn, and the one a screen reader says (Component::setTitle), which a method
     * of that name here would hide.
     * @param t the new title (after a language change).
     */
    void setHeading (juce::String t)
    {
        title_ = std::move (t);
        juce::Component::setTitle (title_);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto th = theme_();
        const bool open = content_.getHeight() > 0;
        g.setColour (toColour (th.panelBgRgba()).contrasting (0.05f));
        g.fillRect (getLocalBounds());
        g.setColour (toColour (th.widgetActiveRgba()));
        g.drawRect (getLocalBounds());
        auto r = getLocalBounds().reduced (8, 0);
        g.setColour (toColour (th.accentRgba()));
        g.setFont (font (12.0f, juce::Font::bold));
        g.drawText (open ? juce::String::fromUTF8 ("\xE2\x96\xBE") : juce::String::fromUTF8 ("\xE2\x96\xB8"),
                    r.removeFromLeft (16), juce::Justification::centredLeft);
        g.setColour (toColour (th.textRgba()));
        g.setFont (font ((float) getHeight() * 0.62f, juce::Font::bold));
        g.drawFittedText (title_, r, juce::Justification::centredLeft, 1);
    }

private:
    juce::ConcertinaPanel& panel_;
    juce::Component& content_;
    juce::String title_;
    std::function<dp::ThemeDef()> theme_;
};

/**
 * An alert window in the theme. An alert is a window of its own on the desktop, so it would draw
 * with JUCE's default LookAndFeel (Component::getLookAndFeel walks up the parents only). This one
 * holds a DpLookAndFeel made from the theme of the component it is about (the default theme when
 * there is none), so it may outlive the editor that opened it. Same constructor as
 * juce::AlertWindow: swap the class where a window is built by hand.
 */
class ThemedAlertWindow : public juce::AlertWindow
{
public:
    /**
     * @param title the title.
     * @param message the message.
     * @param icon the sign.
     * @param about the component the alert is about: its theme, and where the alert is centred.
     */
    ThemedAlertWindow (const juce::String& title, const juce::String& message, juce::MessageBoxIconType icon,
                       juce::Component* about)
        : juce::AlertWindow (title, message, icon, about), lnf_ (themeOf (about))
    {
        setLookAndFeel (&lnf_); // lookAndFeelChanged lays the buttons and the text out again
    }

    ~ThemedAlertWindow() override { setLookAndFeel (nullptr); }

private:
    static dp::ThemeDef themeOf (juce::Component* about)
    {
        if (about != nullptr)
            if (auto* look = dynamic_cast<DpLookAndFeel*> (&about->getLookAndFeel())) return look->theme();
        return dp::ThemeDef{};
    }

    DpLookAndFeel lnf_;
};

/**
 * An alert window in the theme, with the buttons of `options` (up to three) as
 * LookAndFeel_V2::createAlertWindow gives them: the first is the answer 1 (Return), the second
 * 2 or 0 (Escape when there are two), the last always 0 (Escape).
 * @param options title, message, sign, buttons and the component it is about.
 * @return the window, not yet shown (the caller owns it).
 */
inline juce::AlertWindow* makeAlert (const juce::MessageBoxOptions& options)
{
    auto* aw = new ThemedAlertWindow (options.getTitle(), options.getMessage(), options.getIconType(),
                                      options.getAssociatedComponent());
    const int n = options.getNumButtons();
    const auto b = [&] (int i) {
        return options.getButtonText (i);
    };
    const auto shortcut = [] (const juce::String& s) {
        return juce::KeyPress ((int) juce::CharacterFunctions::toLowerCase (s[0]), 0, 0);
    };
    if (n <= 1)
    {
        aw->addButton (n == 1 ? b (0) : juce::String ("OK"), 0, juce::KeyPress (juce::KeyPress::escapeKey),
                       juce::KeyPress (juce::KeyPress::returnKey));
    }
    else
    {
        const auto s1 = shortcut (b (0));
        auto s2 = shortcut (b (1));
        if (s1 == s2) s2 = juce::KeyPress();
        if (n == 2)
        {
            aw->addButton (b (0), 1, juce::KeyPress (juce::KeyPress::returnKey), s1);
            aw->addButton (b (1), 0, juce::KeyPress (juce::KeyPress::escapeKey), s2);
        }
        else
        {
            aw->addButton (b (0), 1, s1);
            aw->addButton (b (1), 2, s2);
            aw->addButton (b (2), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        }
    }
    return aw;
}

/**
 * juce::AlertWindow::showAsync, in the theme of the component the alert is about.
 * @param options title, message, sign, buttons and the component it is about.
 * @param callback told which button was pressed (may be null).
 */
inline void showAlert (const juce::MessageBoxOptions& options, std::function<void (int)> callback = {})
{
    auto* aw = makeAlert (options);
    aw->enterModalState (true, callback ? juce::ModalCallbackFunction::create (std::move (callback)) : nullptr, true);
}

/**
 * The content of a dialog window, in the theme. A dialog (DialogWindow::launchAsync) is a window
 * of its own on the desktop, not a child of the editor, so it would draw with JUCE's default
 * LookAndFeel (Component::getLookAndFeel walks up the parents only). This holds its own
 * DpLookAndFeel, so the dialog may outlive the editor that opened it.
 */
class ThemedDialogContent : public juce::Component
{
public:
    /**
     * @param content the dialog's panel, sized already.
     * @param theme the theme to draw it in.
     */
    ThemedDialogContent (std::unique_ptr<juce::Component> content, const dp::ThemeDef& theme)
        : lnf_ (theme), content_ (std::move (content))
    {
        addAndMakeVisible (*content_);
        setLookAndFeel (&lnf_); // after the panel is in: lookAndFeelChanged reaches it
        // The dialog's tooltips: juce::TooltipWindow stays inert in a host's plug-in window
        // (HoverTip.h), and a dialog is a window of its own, so it carries its own overlay.
        tip_.attachTo (*this);
        setSize (content_->getWidth(), content_->getHeight());
    }

    ~ThemedDialogContent() override { setLookAndFeel (nullptr); }

    void resized() override { content_->setBounds (getLocalBounds()); }

    /** The panel resized itself (a section opened): the dialog follows. */
    void childBoundsChanged (juce::Component* child) override
    {
        if (child == content_.get()) setSize (child->getWidth(), child->getHeight());
    }

private:
    DpLookAndFeel lnf_;                     // declared first: outlives the panel that uses it
    std::unique_ptr<juce::Component> content_;
    HoverTip tip_; // last: it stops listening before the panel goes
};

/**
 * Show a menu in the theme of the component it belongs to. A juce::PopupMenu opens in its own
 * window, which takes the default look-and-feel unless the menu is given one; a juce::ComboBox
 * gives its menu its own (juce_ComboBox.cpp, menu.setLookAndFeel), and every menu of ours does
 * the same through here.
 * @param menu the menu.
 * @param owner the component whose look-and-feel (theme) the menu takes.
 * @param options where it opens (its target).
 * @param done called with the chosen item id, 0 when dismissed.
 */
inline void showMenu (juce::PopupMenu menu, juce::Component& owner, const juce::PopupMenu::Options& options,
                      std::function<void (int)> done)
{
    menu.setLookAndFeel (&owner.getLookAndFeel());
    menu.showMenuAsync (options, std::move (done));
}

} // namespace dp::theme
