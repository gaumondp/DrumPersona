// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace dp::ui
{
/**
 * A TabbedComponent whose content frame is a rounded plate, like the section cards around it.
 * JUCE's own paint() fills the whole component (the bar too) and strokes a square frame, which
 * leaves a dark strip right of the tabs and square corners. Here the bar is left unpainted, so
 * the card behind shows through; the plate has rounded corners (square under the first tab),
 * and the line along its top is left out under the front tab so the tab and the plate read as
 * one piece. The tabs themselves are drawn by DpLookAndFeel (apart, round at the top).
 */
class FramedTabs : public juce::TabbedComponent
{
public:
    /**
     * @param orientation where the tab bar sits (the look is made for the top).
     */
    explicit FramedTabs (juce::TabbedButtonBar::Orientation orientation = juce::TabbedButtonBar::TabsAtTop)
        : juce::TabbedComponent (orientation)
    {
        setOutline (0);
        setIndent (3); // keeps the content off the round corners (r 8: the arc is 2.3 px in at 45 degrees)
    }

    /**
     * Draw the plate under the content, and its outline.
     * @param g the target.
     */
    void paint (juce::Graphics& g) override
    {
        const int barDepth = getTabBarDepth();
        const auto plate = getLocalBounds().toFloat().withTrimmedTop ((float) barDepth).reduced (0.5f);
        juce::Path p;
        p.addRoundedRectangle (plate.getX(), plate.getY(), plate.getWidth(), plate.getHeight(), 8.0f, 8.0f, false, true,
                               true, true);
        const auto* lnf = dynamic_cast<const dp::theme::DpLookAndFeel*> (&getLookAndFeel());
        if (lnf != nullptr)
        {
            // The same texture as the part tabs' content, from this component's corner; the edges are
            // the frame's own outline, so no shading here.
            juce::Graphics::ScopedSaveState textured (g);
            g.reduceClipRegion (p);
            dp::theme::paintTexture (g, plate, getTabBackgroundColour (getCurrentTabIndex()), 0.0f,
                                     lnf->theme().cardSurfaces(), juce::Point<float> (0.0f, 0.0f));
        }
        else
        {
            g.setColour (getTabBackgroundColour (getCurrentTabIndex()));
            g.fillPath (p);
        }

        juce::Graphics::ScopedSaveState state (g);
        if (auto* front = getTabbedButtonBar().getTabButton (getCurrentTabIndex()))
            g.excludeClipRegion (juce::Rectangle<int> (getTabbedButtonBar().getX() + front->getX() + 1, barDepth - 1,
                                                       front->getWidth() - 2, 3));
        g.setColour (findColour (outlineColourId));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }
};
} // namespace dp::ui
