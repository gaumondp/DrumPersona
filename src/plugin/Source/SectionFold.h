// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

/**
 * The fold arrow of a section. Flat (a plain triangle) in a Simple theme. In a Metal theme it is a
 * small raised plate, brushed at the theme's angle: a shadow under it, a lit edge along its top and
 * left, a shaded one along its bottom and right (swapped while it is pressed), and the arrow
 * engraved on it.
 */
class FoldChevron : public juce::ShapeButton
{
public:
    using juce::ShapeButton::ShapeButton;

    /**
     * Choose the look.
     * @param metal true for the raised brushed plate.
     * @param plate the plate colour (the theme's panel colour, a little paler on screen).
     */
    void setMetal (bool metal, juce::Colour plate)
    {
        if (metal == metal_ && plate == plate_) return;
        metal_ = metal;
        plate_ = plate;
        repaint();
    }

    /**
     * The arrow's shape and colour, for the raised look.
     * @param p the arrow, in its own coordinates.
     * @param colour its colour.
     */
    void setGlyph (const juce::Path& p, juce::Colour colour)
    {
        glyph_ = p;
        glyphColour_ = colour;
        repaint();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        if (! metal_)
        {
            juce::ShapeButton::paintButton (g, highlighted, down);
            return;
        }
        const auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (juce::Colours::black.withAlpha (down ? 0.15f : 0.35f));
        g.fillRoundedRectangle (r.translated (0.0f, down ? 0.0f : 1.0f), 4.0f);
        auto base = plate_.interpolatedWith (glyphColour_, highlighted ? 0.16f : 0.10f);
        if (down) base = base.darker (0.15f);
        dp::theme::paintBrushed (g, r, base, 4.0f, dp::theme::kBrushAngle,
                                 juce::Point<float> ((float) -getX(), (float) -getY()));
        // Left and right edges (paintBrushed gives the top and bottom ones): lit left, shaded right.
        g.setColour ((down ? juce::Colours::black : juce::Colours::white).withAlpha (down ? 0.25f : 0.14f));
        g.fillRect (r.getX(), r.getY() + 3.0f, 1.0f, r.getHeight() - 6.0f);
        g.setColour ((down ? juce::Colours::white : juce::Colours::black).withAlpha (down ? 0.10f : 0.25f));
        g.fillRect (r.getRight() - 1.0f, r.getY() + 3.0f, 1.0f, r.getHeight() - 6.0f);
        // The arrow, engraved: a pale edge under it, then the arrow itself.
        const auto fit = glyph_.getTransformToScaleToFit (r.withSizeKeepingCentre (12.0f, 6.0f), true);
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.fillPath (glyph_, fit.translated (0.6f, 0.9f));
        g.setColour (glyphColour_);
        g.fillPath (glyph_, fit);
    }

private:
    bool metal_{ false };
    juce::Colour plate_;
    juce::Colour glyphColour_{ juce::Colours::white };
    juce::Path glyph_;
};

// The fold of one section of the editor (Global controls, Parts, Pads): a chevron button at the
// right of the section's title bar, and the title bar itself, which a click folds too. The canvas
// paints the title and the card; this only catches the clicks. The chevron is a real button: Tab
// reaches it, Space or Return presses it, and its title says what it does ("Collapse Parts").
class SectionFold
{
public:
    /** The title bar's click area, behind the controls that share its row (the pads' buttons). */
    struct Bar : juce::Component
    {
        std::function<void()> onClick;
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (onClick && e.mouseWasClicked() && contains (e.getPosition())) onClick();
        }
    };

    /**
     * @param id the chevron's component id ("section.parts", for the tests).
     * @param name the section's name as the user reads it ("Parts").
     */
    SectionFold (const juce::String& id, const juce::String& name) : name_ (name)
    {
        chevron.setComponentID (id);
        chevron.setClickingTogglesState (true);
        chevron.setToggleState (true, juce::dontSendNotification);
        chevron.onClick = [this] {
            changed();
        };
        bar.onClick = [this] {
            chevron.setToggleState (! chevron.getToggleState(), juce::sendNotificationSync);
        };
        bar.setMouseCursor (juce::MouseCursor::PointingHandCursor);
        refresh();
    }

    /** Called with the new state when the user folds or opens the section. */
    std::function<void (bool open)> onToggle;

    /**
     * The section's name in the current language (after a language change).
     * @param name the name.
     */
    void setName (const juce::String& name)
    {
        name_ = name;
        refresh();
    }

    /** @return whether the section is open. */
    bool isOpen() const { return chevron.getToggleState(); }

    /**
     * Show a state without telling anyone (a project load).
     * @param open the state.
     */
    void setOpen (bool open)
    {
        chevron.setToggleState (open, juce::dontSendNotification);
        refresh();
    }

    /**
     * The chevron's colour, from the theme's text.
     * @param c the colour.
     */
    void setColour (juce::Colour c)
    {
        chevron.setColours (c.withAlpha (0.8f), c, c.withAlpha (0.6f));
        glyphColour_ = c;
        chevron.setGlyph (glyph_, c);
        chevron.repaint();
    }

    Bar bar;
    FoldChevron chevron{ "fold", juce::Colours::white, juce::Colours::white, juce::Colours::white };

private:
    void changed()
    {
        refresh();
        if (onToggle) onToggle (isOpen());
    }

    /** The arrow points up while open (it folds), down while folded; title and tip follow. */
    void refresh()
    {
        juce::Path p;
        if (isOpen())
            p.addTriangle (0.0f, 6.0f, 6.0f, 0.0f, 12.0f, 6.0f);
        else
            p.addTriangle (0.0f, 0.0f, 12.0f, 0.0f, 6.0f, 6.0f);
        chevron.setShape (p, false, true, false);
        glyph_ = p;
        chevron.setGlyph (p, glyphColour_);
        const auto what = (isOpen() ? TRANS ("Collapse") : TRANS ("Expand")) + " " + name_;
        chevron.setTitle (what);
        chevron.setTooltip (what);
    }

    juce::Path glyph_;
    juce::Colour glyphColour_{ juce::Colours::white };
    juce::String name_;
};
