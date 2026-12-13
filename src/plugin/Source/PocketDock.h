// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "HoverTip.h"
#include "PluginProcessor.h"
#include "Readout.h"
#include "Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "ValueSlider.h"

// The Pocket dock (Feel stage): the three user-facing feel
// controls, edited PER PART (like Fill) without touching the drummer -- editing
// the drummer itself stays the persona module's job. Inherits the drummer's
// feel until a dial is moved, then this part owns a pocket override; linked
// parts inherit the head's override.
class PocketDock : public juce::Component
{
public:
    explicit PocketDock (DrumPersonaProcessor& proc) : proc_ (proc)
    {
        scopeLabel_.setFont (dp::theme::font (11.0f));
        scopeLabel_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (scopeLabel_);

        feelTitle_.setText (TRANS ("Feel"), juce::dontSendNotification);
        feelTitle_.setFont (dp::theme::font (10.0f, juce::Font::bold));
        addAndMakeVisible (feelTitle_);
        feelTitle_.attachToComponent (&pocketL_, false); // JUCE keeps the group title above its first caption
        refreshTheme();

        resetBtn_.setButtonText (TRANS ("Reset to drummer"));
        resetBtn_.setTooltip (TRANS ("Drop this part's own pocket and inherit the drummer's feel"));
        resetBtn_.onClick = [this] {
            proc_.clearPartPocketOverride (part_);
            load();
        };
        addAndMakeVisible (resetBtn_);

        auto setup = [this] (juce::Slider& s, juce::Label& lab, const juce::String& name, double lo, double hi,
                             double step, const juce::String& tip) {
            lab.setText (name, juce::dontSendNotification);
            lab.setFont (dp::theme::font (11.0f));
            addAndMakeVisible (lab);
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
            s.setRange (lo, hi, step);
            if (hi <= 1.0) dp::ui::hundredsReadout (s); // a fraction reads 0..100; ms stay ms
            s.setTooltip (tip);
            addAndMakeVisible (s);
        };
        setup (pocketS_, pocketL_, TRANS ("Pocket ms"), -50.0, 50.0, 0.5,
               TRANS ("Ahead (-) / behind (+) the beat for this part"));
        setup (timingS_, timingL_, TRANS ("Timing vary"), 0.0, 1.0, 0.01, TRANS ("Random timing fluctuation"));
        setup (powerS_, powerL_, TRANS ("Power vary"), 0.0, 1.0, 0.01, TRANS ("Random power (velocity) fluctuation"));

        shuffleL_.setText (TRANS ("Shuffle"), juce::dontSendNotification);
        shuffleL_.setFont (dp::theme::font (11.0f));
        addAndMakeVisible (shuffleL_);
        for (const char* s : { "off", "8th", "16th", "the style's" })
            shuffleBox_.addItem (TRANS (s), shuffleBox_.getNumItems() + 1);
        shuffleBox_.setTooltip (TRANS ("Groove shuffle: push the off-beats toward a triplet feel"));
        shuffleBox_.onChange = [this] {
            commit();
        };
        addAndMakeVisible (shuffleBox_);

        pocketS_.onValueChange = [this] {
            commit();
        };
        timingS_.onValueChange = [this] {
            commit();
        };
        powerS_.onValueChange = [this] {
            commit();
        };
    }

    void setPart (std::size_t i)
    {
        part_ = i;
        load();
    }

    void rebuildUiText()
    {
        feelTitle_.setText (TRANS ("Feel"), juce::dontSendNotification);
        resetBtn_.setButtonText (TRANS ("Reset to drummer"));
        resetBtn_.setTooltip (TRANS ("Drop this part's own pocket and inherit the drummer's feel"));
        pocketL_.setText (TRANS ("Pocket ms"), juce::dontSendNotification);
        timingL_.setText (TRANS ("Timing vary"), juce::dontSendNotification);
        powerL_.setText (TRANS ("Power vary"), juce::dontSendNotification);
        pocketS_.setTooltip (TRANS ("Ahead (-) / behind (+) the beat for this part"));
        timingS_.setTooltip (TRANS ("Random timing fluctuation"));
        powerS_.setTooltip (TRANS ("Random power (velocity) fluctuation"));
        shuffleL_.setText (TRANS ("Shuffle"), juce::dontSendNotification);
        shuffleBox_.changeItemText (1, TRANS ("off"));
        shuffleBox_.changeItemText (2, TRANS ("8th"));
        shuffleBox_.changeItemText (3, TRANS ("16th"));
        shuffleBox_.changeItemText (4, TRANS ("the style's"));
        shuffleBox_.setTooltip (TRANS ("Groove shuffle: push the off-beats toward a triplet feel"));
        refreshScope();
    }

    void refreshTheme()
    {
        feelTitle_.setColour (juce::Label::textColourId, dp::theme::toColour (proc_.currentTheme().accentRgba()));
        repaint();
    }

    // The captions JUCE attaches take their height from the look-and-feel, which
    // arrives with the editor: lay out again then (Component callbacks).
    void parentHierarchyChanged() override { resized(); }
    void lookAndFeelChanged() override { resized(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        resetBtn_.setBounds (r.removeFromTop (22));
        r.removeFromTop (2);
        scopeLabel_.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        pocketL_.setBounds (r.withSize (84, 24)); // JUCE sizes the title attached above it...
        r.removeFromTop (feelTitle_.getHeight()); // ...and the rows start under it
        auto row = [&r] (TipLabel& lab, juce::Slider& s) {
            lab.tipFrom (s); // hovering the caption explains the field
            auto line = r.removeFromTop (24);
            lab.setBounds (line.removeFromLeft (84));
            s.setBounds (line);
            r.removeFromTop (6);
        };
        row (pocketL_, pocketS_);
        row (timingL_, timingS_);
        row (powerL_, powerS_);
        {
            auto line = r.removeFromTop (24);
            shuffleL_.tipFrom (shuffleBox_);
            shuffleL_.setBounds (line.removeFromLeft (84));
            shuffleBox_.setBounds (line.removeFromLeft (120));
        }
    }

    void paint (juce::Graphics& g) override
    {
        // Brushed in a Metal theme, the grain anchored at the tabs' corner so every tab shows the same sheet.
        dp::theme::paintPanel (g, getLocalBounds().toFloat(), proc_.currentTheme(), 6.0f,
                               juce::Point<float> ((float) -getX(), (float) -getY()));
    }

private:
    void load()
    {
        const auto pk = proc_.resolvedPocket (part_);
        pocketS_.setValue (pk.pocketMs, juce::dontSendNotification);
        timingS_.setValue (pk.timingVary, juce::dontSendNotification);
        powerS_.setValue (pk.powerVary, juce::dontSendNotification);
        shuffleBox_.setSelectedId (pk.shuffle + 1, juce::dontSendNotification);
        refreshScope();
    }
    void commit()
    {
        dp::PartPocket pk;
        pk.pocketMs = (float) pocketS_.getValue();
        pk.timingVary = (float) timingS_.getValue();
        pk.powerVary = (float) powerS_.getValue();
        pk.shuffle = (std::uint8_t) juce::jlimit (0, (int) dp::kShuffleFromStyle, shuffleBox_.getSelectedId() - 1);
        pk.shuffleDepth = pk.shuffle == 1 || pk.shuffle == 2 ? 0.66f : 0.0f; // sensible default depth when on
        proc_.setPartPocketOverride (part_, pk);
        refreshScope();
    }
    void refreshScope()
    {
        scopeLabel_.setText (proc_.partHasPocketOverride (part_)
                                 ? TRANS ("This part has its own pocket (overrides the drummer).")
                                 : TRANS ("Inheriting the drummer's feel - move a dial to override this part."),
                             juce::dontSendNotification);
    }

    DrumPersonaProcessor& proc_;
    std::size_t part_{ 0 };
    juce::Label scopeLabel_;
    juce::Label feelTitle_;
    juce::TextButton resetBtn_;
    ValueSlider pocketS_, timingS_, powerS_;
    TipLabel pocketL_, timingL_, powerL_;
    juce::ComboBox shuffleBox_;
    TipLabel shuffleL_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PocketDock)
};
