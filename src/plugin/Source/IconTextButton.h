// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// A text button with a small icon before its words, drawn in the theme's own button colours: the
// background is the look-and-feel's (as TextButton::paintButton), the icon and the words take the
// button's text colour. The icon is a juce::Path, as the plug-in's other icon buttons (PanelIconButton).

#include <juce_gui_basics/juce_gui_basics.h>

#include <utility>

namespace dp::ui
{
class IconTextButton : public juce::TextButton
{
public:
    static constexpr int kIconSize = 14; ///< the icon's box, in pixels
    static constexpr int kGap = 6;       ///< between the icon and the words
    static constexpr int kPad = 10;      ///< before the icon and after the words

    /** @param icon a path of any size: it is scaled to fit the icon box. */
    explicit IconTextButton (juce::Path icon) : icon_ (std::move (icon)) {}

    /** @return whether there is an icon to draw. */
    bool hasIcon() const { return ! icon_.isEmpty(); }

    /** @return the width that holds the icon and the words, in the current font. */
    int preferredWidth()
    {
        const auto font = getLookAndFeel().getTextButtonFont (*this, getHeight());
        return kPad + kIconSize + kGap + juce::GlyphArrangement::getStringWidthInt (font, getButtonText()) + kPad;
    }

    /** A four-pointed star, the Song wizard's. */
    static juce::Path sparkleIcon()
    {
        juce::Path p;
        p.addStar ({ 0.42f, 0.58f }, 4, 0.1f, 0.42f);
        p.addStar ({ 0.82f, 0.2f }, 4, 0.05f, 0.18f);
        return p;
    }

    /** Three rows of notes at different places, the Bar Lab's. */
    static juce::Path notesIcon()
    {
        juce::Path p;
        // A piano roll: a row of notes of different lengths, each row starting elsewhere.
        const float rows[] = { 0.06f, 0.4f, 0.74f };
        const float xs[][2] = { { 0.0f, 0.55f }, { 0.22f, 0.78f }, { 0.08f, 0.62f } };
        const float ws[][2] = { { 0.42f, 0.32f }, { 0.4f, 0.22f }, { 0.4f, 0.38f } };
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 2; ++j) p.addRoundedRectangle (xs[i][j], rows[i], ws[i][j], 0.2f, 0.05f);
        return p;
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto& lf = getLookAndFeel();
        lf.drawButtonBackground (g, *this, findColour (getToggleState() ? buttonOnColourId : buttonColourId), over,
                                 down);
        g.setColour (findColour (getToggleState() ? textColourOnId : textColourOffId)
                         .withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
        auto r = getLocalBounds().withTrimmedLeft (kPad).withTrimmedRight (kPad);
        const auto box = r.removeFromLeft (kIconSize).withSizeKeepingCentre (kIconSize, kIconSize).toFloat();
        g.fillPath (icon_, icon_.getTransformToScaleToFit (box, true));
        r.removeFromLeft (kGap);
        g.setFont (lf.getTextButtonFont (*this, getHeight()));
        g.drawFittedText (getButtonText(), r, juce::Justification::centredLeft, 1);
    }

private:
    juce::Path icon_;
};
} // namespace dp::ui
