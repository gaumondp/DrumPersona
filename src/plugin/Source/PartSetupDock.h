// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "HoverTip.h"
#include "PluginProcessor.h"
#include "Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "ValueSlider.h"

// The Part setup dock (first tab): the per-part ASSIGNMENT/identity controls
// that are neither feel (Pocket) nor fills (Fill) -- style, drummer and mood
// overrides, trigger note, and the linked-group colour. Moved off the crowded
// part row so each row stays structural (kind/bars/reps/link/move/delete).
class PartSetupDock : public juce::Component, private juce::Timer
{
public:
    explicit PartSetupDock (DrumPersonaProcessor& proc) : proc_ (proc)
    {
        // All controls live on `content_` inside a Viewport (same pattern as
        // FillDock), so if the controls exceed the panel height the user scrolls
        // instead of a button being clipped off the bottom.
        viewport_.setViewedComponent (&content_, false);
        viewport_.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport_);

        identityTitle_.setText (TRANS ("Identity"), juce::dontSendNotification);
        midiTitle_.setText (TRANS ("MIDI"), juce::dontSendNotification);
        for (auto* t : { &identityTitle_, &midiTitle_ })
        {
            t->setFont (dp::theme::font (10.0f, juce::Font::bold));
            content_.addAndMakeVisible (*t);
        }

        styleL_.setText (TRANS ("Style"), juce::dontSendNotification);
        drummerL_.setText (TRANS ("Drummer"), juce::dontSendNotification);
        buildStyleChoiceText();
        trgL_.setText (TRANS ("Trigger note"), juce::dontSendNotification);
        colourL_.setText (TRANS ("Group colour"), juce::dontSendNotification);
        for (auto* l : { &styleL_, &drummerL_, &trgL_, &colourL_ })
        {
            l->setFont (dp::theme::font (11.0f));
            content_.addAndMakeVisible (*l);
        }

        styleBox_.setTooltip (TRANS ("Override the global style for this part (styles on its grid)"));
        drummerBox_.setTooltip (TRANS ("Override the global drummer for this part"));
        drummerIds_ = DrumPersonaProcessor::personaIds();
        rebuildStyleList();
        buildOverrideBox (drummerBox_, TRANS ("- inherit -"), drummerIds_, &DrumPersonaProcessor::personaLabel);
        styleBox_.onChange = [this] {
            proc_.setPartStyleOverride (part_, selectedId (styleBox_, styleIds_));
        };
        drummerBox_.onChange = [this] {
            proc_.setPartPersonaOverride (part_, selectedId (drummerBox_, drummerIds_));
            loadMoods(); // another drummer: its own moods
        };
        content_.addAndMakeVisible (styleBox_);
        content_.addAndMakeVisible (drummerBox_);
        // The part's percussion style: what its percussionist plays (a drummer ignores it).
        percussionL_.setText (TRANS ("Percussion style"), juce::dontSendNotification);
        percussionL_.setFont (dp::theme::font (11.0f));
        content_.addAndMakeVisible (percussionL_);
        percussionBox_.setComponentID ("part.percussion");
        percussionBox_.setTooltip (TRANS ("The rhythm this part's percussionist plays, instead of the song's"));
        for (const auto& [family, ids] : DrumPersonaProcessor::percussionStyleGroups()) percussionIds_.addArray (ids);
        buildOverrideBox (percussionBox_, TRANS ("- inherit -"), percussionIds_,
                          &DrumPersonaProcessor::percussionStyleLabel);
        percussionBox_.onChange = [this] {
            proc_.setPartPercussionStyle (part_, selectedId (percussionBox_, percussionIds_));
        };
        content_.addAndMakeVisible (percussionBox_);

        // The part's mood (as the song, Normal, or one of its drummer's), and its section's on top.
        moodL_.setFont (dp::theme::font (11.0f));
        content_.addAndMakeVisible (moodL_);
        moodBox_.setComponentID ("part.mood");
        moodBox_.onChange = [this] {
            const int id = moodBox_.getSelectedId(), k = id - 3;
            proc_.setPartMood (part_,
                               id == 2                             ? juce::String (dp::kNoMood)
                                   : k >= 0 && k < moodIds_.size() ? moodIds_[k]
                                                                   : juce::String());
        };
        content_.addAndMakeVisible (moodBox_);
        sectionMoodBtn_.setComponentID ("part.sectionMood");
        sectionMoodBtn_.onClick = [this] {
            proc_.setPartSectionMood (part_, sectionMoodBtn_.getToggleState());
        };
        content_.addAndMakeVisible (sectionMoodBtn_);
        buildMoodText();

        // The style's patterns and options, for this part (shown when the style has them).
        patternL_.setFont (dp::theme::font (11.0f));
        patternL_.tipFrom (patternBox_); // the caption explains the field even while the pair is hidden
        content_.addChildComponent (patternL_);
        patternBox_.onChange = [this] {
            const int i = patternBox_.getSelectedId() - 2;
            proc_.setPartStylePattern (part_, i >= 0 && i < patternNames_.size() ? patternNames_[i] : juce::String());
        };
        content_.addChildComponent (patternBox_);
        optionsTitle_.setFont (dp::theme::font (10.0f, juce::Font::bold));
        content_.addChildComponent (optionsTitle_);

        // The part's drums: the 2nd kick and snare instead of the main ones.
        secondBtn_.onClick = [this] {
            proc_.setPartSecondKickSnare (part_, secondBtn_.getToggleState());
        };
        content_.addAndMakeVisible (secondBtn_);
        halfTimeBtn_.onClick = [this] {
            proc_.setPartHalfTime (part_, halfTimeBtn_.getToggleState());
        };
        content_.addAndMakeVisible (halfTimeBtn_);
        // Phrase over the bar: the groove runs in another meter across the host's bars.
        phraseBox_.setComponentID ("part.phrase");
        phraseBox_.onChange = [this] {
            const int k = phraseBox_.getSelectedId() - 2;
            if (k >= 0 && k < (int) std::size (kPhrases))
                proc_.setPartPhrase (part_, kPhrases[k].first, kPhrases[k].second);
            else
                proc_.setPartPhrase (part_, 0, 0);
            refreshPhraseLimbs();
        };
        phraseL_.setFont (dp::theme::font (11.0f));
        content_.addAndMakeVisible (phraseL_);
        content_.addAndMakeVisible (phraseBox_);
        // The limbs the phrase moves (a 3/4 kick under 4/4 hands), under the meter it runs in.
        phraseLimbsBox_.setComponentID ("part.phraseLimbs");
        phraseLimbsBox_.onChange = [this] {
            const int k = phraseLimbsBox_.getSelectedId() - 1;
            if (k >= 0 && k <= 2) proc_.setPartPhraseLimbs (part_, (dp::PhraseLimbs) k);
        };
        content_.addAndMakeVisible (phraseLimbsBox_);
        // The part's power: added to the Power dial while it plays (-50..+50 %), and the power its
        // last bar reaches (a ramp; equal to Part power: none).
        const auto percentSlider = [this] (TipLabel& l, ValueSlider& s, const juce::String& id) {
            l.setFont (dp::theme::font (11.0f));
            content_.addAndMakeVisible (l);
            s.setComponentID (id);
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 92, 18);
            s.setRange (-50.0, 50.0, 1.0);
            // The offset, then the power the part plays at: "+20 → 80 %" with the Power dial at 60.
            s.textFromValueFunction = [this] (double v) {
                const int offset = juce::roundToInt (v);
                const int heard = juce::jlimit (0, 100, juce::roundToInt (powerDial() * 100.0f) + offset);
                return (offset > 0 ? "+" : "") + juce::String (offset) + juce::String::fromUTF8 (" \xE2\x86\x92 ")
                    + juce::String (heard) + " %";
            };
            s.valueFromTextFunction = [] (const juce::String& t) { // typed: the offset, before the arrow
                return t.upToFirstOccurrenceOf (juce::String::fromUTF8 ("\xE2\x86\x92"), false, false)
                    .retainCharacters ("-0123456789")
                    .getDoubleValue();
            };
            s.updateText(); // the box was written by setRange, before the formatter
            content_.addAndMakeVisible (s);
        };
        percentSlider (powerL_, powerS_, "part.power");
        powerS_.setDoubleClickReturnValue (true, 0.0);
        powerS_.onValueChange = [this] {
            proc_.setPartPowerOffset (part_, (float) powerS_.getValue() / 100.0f);
            loadPowerEnd(); // with no ramp, the end follows
        };
        percentSlider (powerEndL_, powerEndS_, "part.powerEnd");
        powerEndS_.onValueChange = [this] {
            proc_.setPartPowerEnd (part_, (float) powerEndS_.getValue() / 100.0f);
        };
        shownPower_ = juce::roundToInt (powerDial() * 100.0f);
        startTimerHz (10); // the Power dial moves (a host's automation): the powers shown follow

        // The percussion in this part (shown while the instance has a percussionist): whether it
        // plays, its percussionist, its Part power (linked: the drums', greyed).
        percTitle_.setText (TRANS ("Percussion"), juce::dontSendNotification);
        percTitle_.setFont (dp::theme::font (10.0f, juce::Font::bold));
        percPlaysBtn_.setButtonText (TRANS ("Plays in this part"));
        percPlayerL_.setText (TRANS ("Percussionist"), juce::dontSendNotification);
        percPowerL_.setText (TRANS ("Part power"), juce::dontSendNotification);
        content_.addChildComponent (percTitle_);
        percPlaysBtn_.setComponentID ("part.percPlays");
        percPlaysBtn_.onClick = [this] {
            proc_.setPartPercussionPlays (part_, percPlaysBtn_.getToggleState());
        };
        content_.addChildComponent (percPlaysBtn_);
        percPlayerL_.setFont (dp::theme::font (11.0f));
        content_.addChildComponent (percPlayerL_);
        percPlayerBox_.setComponentID ("part.percussionist");
        for (const auto& [title, ids] : DrumPersonaProcessor::personaGroups())
            if (title == "Percussionists") percPlayerIds_ = ids;
        buildOverrideBox (percPlayerBox_, TRANS ("- inherit -"), percPlayerIds_, &DrumPersonaProcessor::personaLabel);
        percPlayerBox_.onChange = [this] {
            proc_.setPartPercussionist (part_, selectedId (percPlayerBox_, percPlayerIds_));
        };
        content_.addChildComponent (percPlayerBox_);
        percentSlider (percPowerL_, percPowerS_, "part.percPower");
        percPowerS_.setVisible (false);
        percPowerL_.setVisible (false);
        percPowerS_.setDoubleClickReturnValue (true, 0.0);
        percPlaysBtn_.setTooltip (TRANS ("Whether the percussion plays in this part (and its linked parts)"));
        percPlayerBox_.setTooltip (TRANS ("The percussionist of this part, instead of the song's"));
        percPowerS_.setTooltip (TRANS ("The percussion's power in this part; linked, the drums' part power plays"));
        percPlayerL_.tipFrom (percPlayerBox_);
        percPowerL_.tipFrom (percPowerS_);
        // The power its percussion plays at: linked, the drums' Power and part power plus its offset.
        percPowerS_.textFromValueFunction = [this] (double v) {
            using LayerId = DrumPersonaProcessor::LayerId;
            const int offset = juce::roundToInt (v);
            const int heard =
                juce::jlimit (0, 100, juce::roundToInt (proc_.layerPower (LayerId::Percussion) * 100.0f) + offset);
            return (proc_.powerLinked() ? TRANS ("the drums'") + " " : juce::String()) + (offset > 0 ? "+" : "")
                + juce::String (offset) + juce::String::fromUTF8 (" \xE2\x86\x92 ") + juce::String (heard) + " %";
        };
        percPowerS_.onValueChange = [this] {
            proc_.setPartPercussionPower (part_, (float) percPowerS_.getValue() / 100.0f);
        };

        // A locked part ignores its composition settings: say so above them.
        lockedNote_.setFont (dp::theme::font (11.0f, juce::Font::italic));
        lockedNote_.setJustificationType (juce::Justification::topLeft);
        lockedNote_.setMinimumHorizontalScale (1.0f);
        content_.addChildComponent (lockedNote_);
        buildSecondText();

        trgBtn_.setTooltip (TRANS ("Trigger note: click to cycle off / C1(36) / D1(38)"));
        trgBtn_.onClick = [this] {
            const auto* p = proc_.structure_.at (proc_.structure_.groupHead (part_));
            const int cur = p ? p->triggerNote : -1;
            const int next = cur < 0 ? 36 : cur == 36 ? 38 : -1;
            proc_.setPartTrigger (part_, next);
            refreshTrg();
        };
        content_.addAndMakeVisible (trgBtn_);

        colourBtn_.setButtonText (TRANS ("Pick / reset"));
        colourBtn_.setTooltip (TRANS ("Set a colour for this linked group (click again to reset)"));
        colourBtn_.onClick = [this] {
            const auto* p = proc_.structure_.at (part_);
            if (p && ! headColorHex().isEmpty())
            {
                proc_.setPartColor (part_, {});
                return;
            }
            auto picker = std::make_unique<PartColourPicker> (*this, part_);
            picker->setSize (220, 240);
            picker->setCurrentColour (juce::Colour (0xff3b82f6));
            juce::CallOutBox::launchAsynchronously (std::move (picker), colourBtn_.getScreenBounds(), nullptr);
        };
        content_.addAndMakeVisible (colourBtn_);

        // Intro (Intro parts only): count-in, body, roll into the song. Item 1
        // follows the drummer (clears the override); the others pin a value.
        introTitle_.setText ("Intro", juce::dontSendNotification);
        introTitle_.setFont (dp::theme::font (10.0f, juce::Font::bold));
        content_.addAndMakeVisible (introTitle_);
        for (auto* l : { &countInL_, &bodyL_, &rollL_ })
        {
            l->setFont (dp::theme::font (11.0f));
            content_.addAndMakeVisible (*l);
        }
        for (auto* b : { &countInBox_, &bodyBox_, &rollBox_ })
        {
            b->onChange = [this, b] {
                applyIntroChoice (*b);
            };
            content_.addAndMakeVisible (*b);
        }
        buildIntroText();
        // The song's ending (on its last part): item 1 follows the drummer.
        endingL_.setFont (dp::theme::font (11.0f));
        content_.addAndMakeVisible (endingL_);
        endingBox_.setComponentID ("part.ending");
        endBarsL_.setFont (dp::theme::font (11.0f));
        content_.addAndMakeVisible (endBarsL_);
        endBarsBox_.setComponentID ("part.endingBars");
        for (auto* b : { &endingBox_, &endBarsBox_ })
        {
            b->onChange = [this, b] {
                applyEndingChoice (*b);
            };
            content_.addAndMakeVisible (*b);
        }

        // Each caption sits above its field, and each group title above its first
        // caption: JUCE keeps them there and sizes them from the font the
        // look-and-feel really draws (Label::attachToComponent, onLeft = false).
        for (auto [lab, field] : { std::pair<juce::Label*, juce::Component*>{ &styleL_, &styleBox_ },
                                   { &drummerL_, &drummerBox_ },
                                   { &percussionL_, &percussionBox_ },
                                   { &moodL_, &moodBox_ },
                                   { &patternL_, &patternBox_ },
                                   { &phraseL_, &phraseBox_ },
                                   { &powerL_, &powerS_ },
                                   { &powerEndL_, &powerEndS_ },
                                   { &percPlayerL_, &percPlayerBox_ },
                                   { &percPowerL_, &percPowerS_ },
                                   { &percTitle_, &percPlaysBtn_ },
                                   { &trgL_, &trgBtn_ },
                                   { &colourL_, &colourBtn_ },
                                   { &countInL_, &countInBox_ },
                                   { &bodyL_, &bodyBox_ },
                                   { &rollL_, &rollBox_ },
                                   { &endingL_, &endingBox_ },
                                   { &endBarsL_, &endBarsBox_ },
                                   { &identityTitle_, &styleL_ },
                                   { &introTitle_, &countInL_ },
                                   { &midiTitle_, &exportBtn_ } })
            lab->attachToComponent (field, false);

        exportBtn_.setButtonText (TRANS ("Export this part..."));
        exportBtn_.setTooltip (TRANS ("Write this part's bars to a .mid file"));
        exportBtn_.onClick = [this] {
            chooser_ = std::make_unique<juce::FileChooser> (TRANS ("Export this part"), juce::File(), "*.mid");
            chooser_->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                                   [this] (const juce::FileChooser& fc) {
                                       auto f = fc.getResult();
                                       if (f != juce::File())
                                           juce::NativeMessageBox::showMessageBoxAsync (
                                               juce::AlertWindow::InfoIcon, TRANS ("MIDI export"),
                                               proc_.exportPartMidi (part_, f, 120.0), this);
                                   });
        };
        importBtn_.setButtonText (TRANS ("Import to this part..."));
        importBtn_.setTooltip (TRANS ("Fold a .mid into a style and assign it to this part"));
        importBtn_.onClick = [this] {
            chooser_ = std::make_unique<juce::FileChooser> (TRANS ("Import a MIDI groove for this part"), juce::File(),
                                                            "*.mid");
            chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                   [this] (const juce::FileChooser& fc) {
                                       auto f = fc.getResult();
                                       if (f != juce::File())
                                       {
                                           const auto msg = proc_.importMidiToPart (part_, f);
                                           load();
                                           juce::NativeMessageBox::showMessageBoxAsync (
                                               juce::AlertWindow::InfoIcon, TRANS ("MIDI import"), msg, this);
                                       }
                                   });
        };
        content_.addAndMakeVisible (exportBtn_);
        content_.addAndMakeVisible (importBtn_);
        refreshTheme();
    }

    void setPart (std::size_t i)
    {
        part_ = i;
        load();
    }

    /** Re-list the drummers (one saved, deleted or renamed), keeping the part's pick. */
    void rebuildDrummerList()
    {
        drummerIds_ = DrumPersonaProcessor::personaIds();
        buildOverrideBox (drummerBox_, TRANS ("- inherit -"), drummerIds_, &DrumPersonaProcessor::personaLabel);
        load();
    }

    /**
     * Grey what a locked part ignores (style, drummer, intro, MIDI import) and
     * show the note saying why. The 2nd kick and snare, the trigger, the colour
     * and the export stay live.
     * @param locked whether the shown part is locked.
     */
    void setPartLocked (bool locked)
    {
        for (auto* c : lockedFields()) c->setEnabled (! locked);
        refreshPhraseLimbs();
        if (lockedNote_.isVisible() != locked)
        {
            lockedNote_.setVisible (locked);
            resized();
        }
    }

    /**
     * @param c a component of the editor.
     * @return whether it is one of the fields a lock greys.
     */
    bool greysWhenLocked (const juce::Component* c) const
    {
        for (const auto* f : const_cast<PartSetupDock*> (this)->lockedFields())
            if (f == c || f->isParentOf (c)) return true;
        return false;
    }

    // Re-resolve every TRANS() string after a language change (called by the
    // editor's rebuildUiText). The static labels/buttons are set once in the
    // ctor, so they must be re-set here to follow the new language.
    void rebuildUiText()
    {
        identityTitle_.setText (TRANS ("Identity"), juce::dontSendNotification);
        midiTitle_.setText (TRANS ("MIDI"), juce::dontSendNotification);
        styleL_.setText (TRANS ("Style"), juce::dontSendNotification);
        drummerL_.setText (TRANS ("Drummer"), juce::dontSendNotification);
        trgL_.setText (TRANS ("Trigger note"), juce::dontSendNotification);
        colourL_.setText (TRANS ("Group colour"), juce::dontSendNotification);
        styleBox_.setTooltip (TRANS ("Override the global style for this part (styles on its grid)"));
        drummerBox_.setTooltip (TRANS ("Override the global drummer for this part"));
        styleBox_.changeItemText (1, TRANS ("- inherit -"));
        drummerBox_.changeItemText (1, TRANS ("- inherit -"));
        percussionL_.setText (TRANS ("Percussion style"), juce::dontSendNotification);
        percussionBox_.setTooltip (TRANS ("The rhythm this part's percussionist plays, instead of the song's"));
        percussionBox_.changeItemText (1, TRANS ("- inherit -"));
        percTitle_.setText (TRANS ("Percussion"), juce::dontSendNotification);
        percPlaysBtn_.setButtonText (TRANS ("Plays in this part"));
        percPlayerL_.setText (TRANS ("Percussionist"), juce::dontSendNotification);
        percPowerL_.setText (TRANS ("Part power"), juce::dontSendNotification);
        percPlayerBox_.changeItemText (1, TRANS ("- inherit -"));
        trgBtn_.setTooltip (TRANS ("Trigger note: click to cycle off / C1(36) / D1(38)"));
        colourBtn_.setButtonText (TRANS ("Pick / reset"));
        colourBtn_.setTooltip (TRANS ("Set a colour for this linked group (click again to reset)"));
        exportBtn_.setButtonText (TRANS ("Export this part..."));
        exportBtn_.setTooltip (TRANS ("Write this part's bars to a .mid file"));
        importBtn_.setButtonText (TRANS ("Import to this part..."));
        importBtn_.setTooltip (TRANS ("Fold a .mid into a style and assign it to this part"));
        buildStyleChoiceText();
        patternNames_.clear(); // re-lists "- drawn for this part -" in the new language
        loadStyleChoices (proc_.structure_.at (proc_.structure_.groupHead (part_)));
        buildIntroText();
        buildSecondText();
        buildMoodText();
        loadMoods();
        refreshTrg(); // "Note N" / "off"
        loadIntro();
    }

    // Re-tint the group titles with the current theme accent (called on a theme
    // change so the titles follow Dark / Light / Graphite ...).
    void refreshTheme()
    {
        const auto accent = dp::theme::toColour (proc_.currentTheme().accentRgba());
        identityTitle_.setColour (juce::Label::textColourId, accent);
        midiTitle_.setColour (juce::Label::textColourId, accent);
        introTitle_.setColour (juce::Label::textColourId, accent);
        optionsTitle_.setColour (juce::Label::textColourId, accent);
        percTitle_.setColour (juce::Label::textColourId,
                              dp::theme::toColour (proc_.currentTheme().percussionAccentRgba()));
        repaint();
    }

    // The captions JUCE attaches take their height from the look-and-feel, which
    // arrives with the editor: lay out again then (Component callbacks).
    void parentHierarchyChanged() override { resized(); }
    void lookAndFeelChanged() override { resized(); }

    void resized() override
    {
        viewport_.setBounds (getLocalBounds());
        auto r = juce::Rectangle<int> (0, 0, viewport_.getMaximumVisibleWidth(), 100000).reduced (8, 8);
        const int top = r.getY();
        // One spacing for the whole tab: a control, the captions JUCE keeps
        // above it (attachToComponent), then a field gap; a wider gap before a group.
        // static: MSVC will not let a lambda read a local constexpr it does not capture.
        static constexpr int kControlH = 24, kFieldGap = 6, kGroupGap = 10;
        // Place `c` under what is attached above it (its caption, a group title
        // above that): set it once so JUCE sizes them, then leave their room.
        auto under = [&r] (juce::Component& c, std::initializer_list<juce::Label*> above) {
            c.setBounds (r.getX(), r.getY(), r.getWidth(), kControlH);
            int room = 0;
            for (auto* l : above) room += l->getHeight();
            c.setBounds (r.removeFromTop (room + kControlH).withTrimmedTop (room));
        };
        auto field = [&] (TipLabel& lab, juce::Component& c, juce::Label* title = nullptr) {
            lab.tipFrom (c); // hovering the caption explains the field
            if (title != nullptr)
                under (c, { &lab, title });
            else
                under (c, { &lab });
            r.removeFromTop (kFieldGap);
        };
        if (lockedNote_.isVisible())
        {
            lockedNote_.setBounds (r.removeFromTop (34));
            r.removeFromTop (4);
        }
        field (styleL_, styleBox_, &identityTitle_);
        field (drummerL_, drummerBox_);
        field (percussionL_, percussionBox_);
        field (moodL_, moodBox_);
        sectionMoodBtn_.setBounds (r.removeFromTop (kControlH));
        r.removeFromTop (kFieldGap);
        if (patternBox_.isVisible()) field (patternL_, patternBox_);
        if (! optionSliders_.empty())
        {
            r.removeFromTop (kGroupGap - kFieldGap);
            optionsTitle_.setBounds (r.removeFromTop (16));
            for (std::size_t k = 0; k < optionSliders_.size(); ++k)
            {
                optionLabels_[k]->setBounds (r.removeFromTop (16));
                optionSliders_[k]->setBounds (r.removeFromTop (kControlH));
                r.removeFromTop (kFieldGap);
            }
            r.removeFromTop (kGroupGap - kFieldGap);
        }
        secondBtn_.setBounds (r.removeFromTop (kControlH));
        halfTimeBtn_.setBounds (r.removeFromTop (kControlH));
        r.removeFromTop (kFieldGap);
        field (phraseL_, phraseBox_);
        phraseLimbsBox_.setBounds (r.removeFromTop (kControlH));
        r.removeFromTop (kFieldGap);
        field (powerL_, powerS_);
        field (powerEndL_, powerEndS_);
        if (percTitle_.isVisible()) // the percussion in this part
        {
            r.removeFromTop (kGroupGap - kFieldGap);
            under (percPlaysBtn_, { &percTitle_ });
            r.removeFromTop (kFieldGap);
            field (percPlayerL_, percPlayerBox_);
            field (percPowerL_, percPowerS_);
            r.removeFromTop (kGroupGap - kFieldGap);
        }
        field (trgL_, trgBtn_);
        field (colourL_, colourBtn_);
        r.removeFromTop (kGroupGap - kFieldGap);
        if (countInBox_.isVisible()) // an Intro part: its intro settings
        {
            field (countInL_, countInBox_, &introTitle_);
            field (bodyL_, bodyBox_);
            field (rollL_, rollBox_);
            r.removeFromTop (kGroupGap - kFieldGap);
        }
        if (endingBox_.isVisible()) // the song's last part: how it ends
        {
            field (endingL_, endingBox_);
            field (endBarsL_, endBarsBox_);
            r.removeFromTop (kGroupGap - kFieldGap);
        }
        under (exportBtn_, { &midiTitle_ });
        r.removeFromTop (kFieldGap);
        importBtn_.setBounds (r.removeFromTop (kControlH));
        // Size the viewed content to the height actually used so the Viewport
        // scrolls when the panel is shorter (JUCE Viewport contract).
        content_.setSize (viewport_.getMaximumVisibleWidth(), r.getY() + 8 - top + 8);
    }

    void paint (juce::Graphics& g) override
    {
        // Brushed in a Metal theme, the grain anchored at the tabs' corner so every tab shows the same sheet.
        dp::theme::paintPanel (g, getLocalBounds().toFloat(), proc_.currentTheme(), 6.0f,
                               juce::Point<float> ((float) -getX(), (float) -getY()));
    }

private:
    /** @return the Power dial, 0..1. */
    float powerDial() const
    {
        const auto* p = proc_.apvts.getRawParameterValue ("power");
        return p != nullptr ? p->load() : 0.0f;
    }

    /** The Power dial moved: the powers the part plays at are written again. */
    void timerCallback() override
    {
        if (! percPowerS_.isMouseButtonDown()) loadPercussion(); // a percussionist chosen or taken out, the link
        if (const int now = juce::roundToInt (powerDial() * 100.0f); now != shownPower_) // as shown: whole percent
        {
            shownPower_ = now;
            powerS_.updateText();
            powerEndS_.updateText();
        }
    }

    int shownPower_ = -1; // the Power dial the boxes show, in percent

    /**
     * The colour picker of one part: it colours the part it was opened on (the dock may show
     * another by then, the song playing on), and nothing once the dock is gone (the call-out
     * lives on the desktop, past the editor).
     */
    class PartColourPicker final : public juce::ColourSelector, private juce::ChangeListener
    {
    public:
        PartColourPicker (PartSetupDock& dock, std::size_t part)
            : juce::ColourSelector (showColourAtTop | showColourspace), dock_ (&dock), part_ (part)
        { addChangeListener (this); }
        ~PartColourPicker() override { removeChangeListener (this); }

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            if (dock_ != nullptr)
                dock_->proc_.setPartColor (part_, getCurrentColour().toDisplayString (false).toLowerCase());
        }
        juce::Component::SafePointer<PartSetupDock> dock_;
        std::size_t part_;
    };

    /**
     * Fill an override box: item 1 = inherit, item i + 2 = ids[i] shown by its label.
     * @param box the combo box.
     * @param none label of the "inherit" item.
     * @param ids asset ids, in display order.
     * @param label id -> displayed label.
     */
    static void buildOverrideBox (juce::ComboBox& box, const juce::String& none, const juce::StringArray& ids,
                                  juce::String (*label) (const juce::String&))
    {
        box.clear (juce::dontSendNotification);
        box.addItem (none, 1);
        for (int i = 0; i < ids.size(); ++i) box.addItem (label (ids[i]), i + 2);
    }

    /**
     * The asset id picked in an override box.
     * @param box the combo box.
     * @param ids the ids it was built from.
     * @return the id, or empty for "inherit".
     */
    static juce::String selectedId (const juce::ComboBox& box, const juce::StringArray& ids)
    {
        const int i = box.getSelectedId() - 2;
        return i >= 0 && i < ids.size() ? ids[i] : juce::String();
    }

    /** (Re)list the part styles: only those on the global style's grid (one grid per song). */
    void rebuildStyleList()
    {
        styleListFor_ = proc_.loadedStyle;
        styleIds_ = proc_.styleIdsOnGrid();
        buildOverrideBox (styleBox_, TRANS ("- inherit -"), styleIds_, &DrumPersonaProcessor::styleLabel);
    }

    void load()
    {
        if (proc_.loadedStyle != styleListFor_) rebuildStyleList(); // the global style changed
        // Linked parts share all settings on the group head -- read it.
        const auto* p = proc_.structure_.at (proc_.structure_.groupHead (part_));
        auto pick = [] (juce::ComboBox& box, const juce::StringArray& ids, const juce::String& cur) {
            const int i = cur.isEmpty() ? -1 : ids.indexOf (cur);
            box.setSelectedId (i >= 0 ? i + 2 : 1, juce::dontSendNotification);
        };
        pick (styleBox_, styleIds_, p ? juce::String (p->styleOverride) : juce::String());
        pick (drummerBox_, drummerIds_, p ? juce::String (p->personaOverride) : juce::String());
        pick (percussionBox_, percussionIds_, p ? juce::String (p->percussionStyleOverride) : juce::String());
        // The drums are this part's own choice, not the link group's.
        const auto* own = proc_.structure_.at (part_);
        secondBtn_.setToggleState (own != nullptr && own->secondKickSnare, juce::dontSendNotification);
        halfTimeBtn_.setToggleState (p != nullptr && p->halfTime, juce::dontSendNotification); // the group's
        {
            int selected = 1;
            for (std::size_t k = 0; p != nullptr && k < std::size (kPhrases); ++k)
                if (p->phrase == kPhrases[k]) selected = (int) k + 2;
            phraseBox_.setSelectedId (selected, juce::dontSendNotification);
            phraseLimbsBox_.setSelectedId (p != nullptr ? (int) p->phraseLimbs + 1 : 1, juce::dontSendNotification);
            refreshPhraseLimbs();
        }
        powerS_.setValue (p != nullptr ? p->powerOffset * 100.0 : 0.0, juce::dontSendNotification);
        loadPowerEnd();
        loadStyleChoices (p);
        loadMoods();
        refreshTrg();
        loadIntro();
        loadPercussion();
    }

    /** The percussion group: shown while there is a percussionist, with the part's (its link group's) settings. */
    void loadPercussion()
    {
        using LayerId = DrumPersonaProcessor::LayerId;
        const bool shown = proc_.hasLayer (LayerId::Percussion), linked = proc_.powerLinked();
        const auto* p = proc_.structure_.at (proc_.structure_.groupHead (part_));
        if (percTitle_.isVisible() != shown)
        {
            for (juce::Component* c : { (juce::Component*) &percTitle_, (juce::Component*) &percPlaysBtn_,
                                        (juce::Component*) &percPlayerL_, (juce::Component*) &percPlayerBox_,
                                        (juce::Component*) &percPowerL_, (juce::Component*) &percPowerS_ })
                c->setVisible (shown);
            resized();
        }
        if (! shown || p == nullptr) return;
        percPlaysBtn_.setToggleState (p->percussion.plays, juce::dontSendNotification);
        const int i = percPlayerIds_.indexOf (juce::String (p->percussion.personaOverride));
        percPlayerBox_.setSelectedId (i >= 0 ? i + 2 : 1, juce::dontSendNotification);
        percPowerS_.setEnabled (! linked); // linked: the drums' part power plays
        percPowerS_.setValue ((linked ? p->powerOffset : p->percussion.powerOffset) * 100.0,
                              juce::dontSendNotification);
        percPowerS_.updateText();
    }

    /** Show the part's Power at the end (its link group's): its Part power when it has no ramp, where a double-click
     * brings it back. */
    void loadPowerEnd()
    {
        const auto* p = proc_.structure_.at (proc_.structure_.groupHead (part_));
        const double start = p != nullptr ? p->powerOffset * 100.0 : 0.0;
        const double end = p != nullptr && p->powerOffsetEnd ? *p->powerOffsetEnd * 100.0 : start;
        powerEndS_.setValue (end, juce::dontSendNotification);
        powerEndS_.setDoubleClickReturnValue (true, start);
    }

    /** List the part's drummer's song moods and show the part's choices (its link group's). */
    void loadMoods()
    {
        const auto* p = proc_.structure_.at (proc_.structure_.groupHead (part_));
        moodIds_.clear();
        moodBox_.clear (juce::dontSendNotification);
        moodBox_.addItem (TRANS ("- as the song -"), 1);
        moodBox_.addItem (TRANS ("Normal"), 2);
        const juce::String chosen = p != nullptr ? juce::String (p->moodOverride) : juce::String();
        int selected = chosen == dp::kNoMood ? 2 : 1;
        for (const auto& m : proc_.partMoodChoices (part_))
        {
            moodIds_.add (m.id);
            moodBox_.addItem (m.label, moodIds_.size() + 2);
            if (m.id == chosen) selected = moodIds_.size() + 2;
        }
        moodBox_.setSelectedId (selected, juce::dontSendNotification);
        sectionMoodBtn_.setToggleState (p == nullptr || p->sectionMood, juce::dontSendNotification);
    }

    /** (Re)set the mood caption, the section toggle and their tips in the current language. */
    void buildMoodText()
    {
        moodL_.setText (TRANS ("Mood"), juce::dontSendNotification);
        moodBox_.setTooltip (TRANS ("This part's mood: as the song, Normal, or one of its drummer's moods"));
        sectionMoodBtn_.setButtonText (TRANS ("Section mood"));
        sectionMoodBtn_.setTooltip (TRANS ("The drummer's own way of playing this kind of part (a chorus, a "
                                           "bridge...), on top of the mood, when it has one"));
    }

    /**
     * List the part's style patterns and options, and show its choices. Rebuilds the option
     * sliders when the part's style changed.
     * @param head the part's link-group head (its choices), or nullptr.
     */
    void loadStyleChoices (const dp::Part* head)
    {
        const auto st = proc_.partStyle (part_);
        juce::StringArray names, opts;
        for (const auto& pt : st.patterns) names.add (juce::String::fromUTF8 (pt.name.c_str()));
        for (const auto& o : st.options) opts.add (juce::String::fromUTF8 (o.name.c_str()));
        if (names != patternNames_)
        {
            patternNames_ = names;
            patternBox_.clear (juce::dontSendNotification);
            patternBox_.addItem (TRANS ("- drawn for this part -"), 1);
            for (int k = 0; k < names.size(); ++k) patternBox_.addItem (names[k], k + 2);
        }
        const auto chosen = head != nullptr ? juce::String::fromUTF8 (head->stylePattern.c_str()) : juce::String();
        const int at = chosen.isEmpty() ? -1 : patternNames_.indexOf (chosen);
        patternBox_.setSelectedId (at >= 0 ? at + 2 : 1, juce::dontSendNotification);
        const bool hasPatterns = ! patternNames_.isEmpty(), wasShown = patternBox_.isVisible();
        patternBox_.setVisible (hasPatterns);
        patternL_.setVisible (hasPatterns);
        if (opts != optionNames_)
        {
            optionNames_ = opts;
            optionLabels_.clear();
            optionSliders_.clear();
            for (const auto& name : optionNames_)
            {
                auto lab = std::make_unique<TipLabel>();
                lab->setText (name, juce::dontSendNotification);
                lab->setFont (dp::theme::font (11.0f));
                auto s = std::make_unique<ValueSlider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
                s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 18);
                s->setRange (0.0, 100.0, 1.0);
                s->setTextValueSuffix (" %");
                s->setDoubleClickReturnValue (true, 0.0);
                s->setTooltip (TRANS ("How much this part uses the style's option (0 = off); double-click for 0"));
                s->onValueChange = [this, name, sl = s.get()] {
                    proc_.setPartStyleOption (part_, name, (float) sl->getValue() / 100.0f);
                };
                lab->tipFrom (*s);
                content_.addAndMakeVisible (*lab);
                content_.addAndMakeVisible (*s);
                optionLabels_.push_back (std::move (lab));
                optionSliders_.push_back (std::move (s));
            }
            optionsTitle_.setVisible (! optionNames_.isEmpty());
            resized();
        }
        for (int k = 0; k < optionNames_.size(); ++k)
        {
            float amount = 0.0f;
            if (head != nullptr)
                for (const auto& [n, a] : head->styleOptions)
                    if (juce::String::fromUTF8 (n.c_str()) == optionNames_[k]) amount = a;
            optionSliders_[(std::size_t) k]->setValue (amount * 100.0, juce::dontSendNotification);
        }
        if (wasShown != hasPatterns) resized();
    }

    /** The limbs box is live only on an unlocked part that phrases over the bar. */
    void refreshPhraseLimbs()
    {
        const auto* own = proc_.structure_.at (part_);
        phraseLimbsBox_.setEnabled (own != nullptr && ! own->locked && phraseBox_.getSelectedId() > 1);
    }

    /** The fields a locked part greys (it ignores them). */
    std::vector<juce::Component*> lockedFields()
    {
        std::vector<juce::Component*> out{ &styleBox_,       &drummerBox_, &percussionBox_, &moodBox_,
                                           &sectionMoodBtn_, &patternBox_, &halfTimeBtn_,   &phraseBox_,
                                           &phraseLimbsBox_, &powerS_,     &powerEndS_,     &countInBox_,
                                           &bodyBox_,        &rollBox_,    &importBtn_ };
        for (auto& s : optionSliders_) out.push_back (s.get());
        return out;
    }

    /** (Re)set the 2nd kick and snare toggle and the lock note in the current language. */
    void buildSecondText()
    {
        secondBtn_.setButtonText (TRANS ("Use the 2nd kick and snare"));
        secondBtn_.setTooltip (TRANS ("This part plays every kick on the 2nd kick and every snare stroke on the 2nd "
                                      "snare, when the kit has them (a lighter kit for a verse)"));
        halfTimeBtn_.setButtonText (TRANS ("Half time"));
        phraseL_.setText (TRANS ("Phrase over the bar"), juce::dontSendNotification);
        {
            const int keep = phraseBox_.getSelectedId();
            phraseBox_.clear (juce::dontSendNotification);
            phraseBox_.addItem (TRANS ("None"), 1);
            for (std::size_t k = 0; k < std::size (kPhrases); ++k)
                phraseBox_.addItem (juce::String (kPhrases[k].first) + "/" + juce::String (kPhrases[k].second),
                                    (int) k + 2);
            phraseBox_.setSelectedId (keep > 0 ? keep : 1, juce::dontSendNotification);
        }
        {
            const int keep = phraseLimbsBox_.getSelectedId();
            phraseLimbsBox_.clear (juce::dontSendNotification);
            phraseLimbsBox_.addItem (TRANS ("All limbs"), 1);
            phraseLimbsBox_.addItem (TRANS ("Feet only"), 2);
            phraseLimbsBox_.addItem (TRANS ("Hands only"), 3);
            phraseLimbsBox_.setSelectedId (keep > 0 ? keep : 1, juce::dontSendNotification);
        }
        phraseLimbsBox_.setTooltip (TRANS ("Which limbs play the phrase: all of them, the feet alone (a 3/4 kick "
                                           "under 4/4 hands) or the hands alone; the others keep the bar"));
        phraseBox_.setTooltip (TRANS ("The groove runs in this meter across the bars, as a 2/4 figure over a 5/4 "
                                      "loop: it comes back on the bar line only now and then. The bar and the fill "
                                      "that ends the part stay where they are"));
        powerL_.setText (TRANS ("Part power"), juce::dontSendNotification);
        powerS_.setTooltip (TRANS ("Added to the Power dial for this part: Power 60 and +20 plays at 80, -30 at 30 "
                                   "(never under 0 or over 100); the arrow shows the power it plays at. The part "
                                   "follows the dial, its automation included. Double-click: 0"));
        powerEndL_.setText (TRANS ("Power at the end"), juce::dontSendNotification);
        powerEndS_.setTooltip (TRANS ("Where this part's power ends, added to the Power dial too: from Part power on "
                                      "its first bar to this on its last, repeats included. The drummer plays more "
                                      "or fewer notes, not only louder or softer. Double-click: no ramp"));
        halfTimeBtn_.setTooltip (TRANS ("The kick and snare of the bar's first half spread over the whole bar: the "
                                        "backbeat lands on 3, the hands keep their pattern (a bridge, a breakdown)"));
        lockedNote_.setText (TRANS ("This part is locked: it keeps its notes. Unlock it on its row to change its "
                                    "style, drummer or tabs."),
                             juce::dontSendNotification);
    }

    /** (Re)set the pattern caption, the options title and the pattern tip in the current language. */
    void buildStyleChoiceText()
    {
        patternL_.setText (TRANS ("Pattern"), juce::dontSendNotification);
        optionsTitle_.setText (TRANS ("Style options"), juce::dontSendNotification);
        patternBox_.setTooltip (TRANS ("The style's pattern this part plays, or one drawn for the part"));
        for (auto& s : optionSliders_)
            s->setTooltip (TRANS ("How much this part uses the style's option (0 = off); double-click for 0"));
    }

    /** (Re)fill the intro combos' texts and tooltips in the current language. */
    void buildIntroText()
    {
        countInL_.setText (TRANS ("Count-in"), juce::dontSendNotification);
        bodyL_.setText (TRANS ("Intro body"), juce::dontSendNotification);
        rollL_.setText (TRANS ("Into the song"), juce::dontSendNotification);
        endingL_.setText (TRANS ("Ending"), juce::dontSendNotification);
        endBarsL_.setText (TRANS ("Ending length"), juce::dontSendNotification);
        const auto fill = [] (juce::ComboBox& b, juce::StringArray items) {
            items.insert (0, TRANS ("drummer's"));
            if (b.getNumItems() == items.size())
                for (int i = 0; i < items.size(); ++i) b.changeItemText (i + 1, items[i]);
            else
            {
                b.clear (juce::dontSendNotification);
                for (int i = 0; i < items.size(); ++i) b.addItem (items[i], i + 1);
            }
        };
        fill (countInBox_, { TRANS ("none"), TRANS ("Sticks"), TRANS ("Hi-hat") });
        fill (bodyBox_, { "Groove", "Ride" });
        fill (rollBox_,
              { TRANS ("none"), TRANS ("Roll"), TRANS ("Snare hit"), TRANS ("Flam"), TRANS ("Down the toms"),
                TRANS ("Open hi-hat") });
        fill (
            endingBox_,
            { TRANS ("Kick"), TRANS ("Kick and crash"), TRANS ("Dry stop"), TRANS ("Big ending"), TRANS ("Fade out") });
        endingBox_.setTooltip (TRANS ("The song's last part only: how the drummer ends the song, on the downbeat "
                                      "after its last bar. A big ending rolls the toms into a last crash; a fade "
                                      "plays the last bars softer and simpler, without a final hit. A simpler song "
                                      "ends more simply"));
        fill (endBarsBox_, { TRANS ("1 bar"), TRANS ("2 bars"), TRANS ("3 bars"), TRANS ("4 bars") });
        endBarsBox_.setTooltip (TRANS ("The song's last bars the ending plays in: a big ending's tom roll grows over "
                                       "them, a fade fades over them. The other endings play the groove, then a "
                                       "one-beat fill"));
        countInBox_.setTooltip (TRANS ("Intro parts only: how the first bar counts the band in"));
        bodyBox_.setTooltip (TRANS ("Intro parts only: what the other intro bars play"));
        rollBox_.setTooltip (TRANS ("Intro parts only: how the last beat leads into the song (a roll, one snare "
                                    "hit, a flam, the toms, an opening hi-hat), then a crash on the next part. A "
                                    "simpler song plays a simpler one"));
    }

    /** Show this part's intro override (item 1 everywhere when it follows the drummer). */
    void loadIntro()
    {
        // Only an Intro part plays an intro: elsewhere its settings would do nothing, so they go
        // (their captions follow them: Label::componentVisibilityChanged).
        const auto* own = proc_.structure_.at (part_);
        const bool intro = own != nullptr && own->kind == dp::SectionKind::Intro;
        if (countInBox_.isVisible() != intro)
        {
            for (auto* b : { &countInBox_, &bodyBox_, &rollBox_ }) b->setVisible (intro);
            resized();
        }
        const bool last = proc_.structure_.size() > 0 && part_ + 1 == proc_.structure_.size();
        if (endingBox_.isVisible() != last)
        {
            endingBox_.setVisible (last);
            endBarsBox_.setVisible (last);
            resized();
        }
        {
            const auto* h = proc_.structure_.at (proc_.structure_.groupHead (part_));
            const bool pinned = h != nullptr && h->outroOverride.has_value();
            endingBox_.setSelectedId (pinned ? 2 + (int) h->outroOverride->ending : 1, juce::dontSendNotification);
            endBarsBox_.setSelectedId (pinned ? 1 + (int) h->outroOverride->bars : 1, juce::dontSendNotification);
        }
        const auto* p = proc_.structure_.at (proc_.structure_.groupHead (part_));
        if (p == nullptr || ! p->introOverride)
        {
            for (auto* b : { &countInBox_, &bodyBox_, &rollBox_ }) b->setSelectedId (1, juce::dontSendNotification);
            return;
        }
        const auto& d = *p->introOverride;
        countInBox_.setSelectedId (2 + (int) d.countIn, juce::dontSendNotification); // None, Sticks, Hihat
        bodyBox_.setSelectedId (2 + (int) d.body, juce::dontSendNotification);       // Groove, Ride
        rollBox_.setSelectedId (2 + (int) d.pickup, juce::dontSendNotification);
    }

    /**
     * A combo changed. "drummer's" clears the whole override (it is all-or-nothing);
     * any other choice pins what the part plays now plus the picked values.
     * @param changed the combo the user just set.
     */
    void applyIntroChoice (const juce::ComboBox& changed)
    {
        if (changed.getSelectedId() == 1)
        {
            proc_.setPartIntroOverride (part_, std::nullopt);
            loadIntro();
            return;
        }
        dp::IntroDials d = proc_.resolvedIntroDials (part_);
        if (const int id = countInBox_.getSelectedId(); id > 1) d.countIn = (dp::CountIn) (id - 2);
        if (const int id = bodyBox_.getSelectedId(); id > 1) d.body = (dp::IntroBody) (id - 2);
        if (const int id = rollBox_.getSelectedId(); id > 1) d.pickup = (dp::IntroPickup) (id - 2);
        proc_.setPartIntroOverride (part_, d);
        loadIntro();
    }
    /**
     * The ending or its length changed. "drummer's" clears the whole override; any other
     * choice pins what the song ends with now plus the picked value.
     * @param changed the combo the user just set.
     */
    void applyEndingChoice (const juce::ComboBox& changed)
    {
        if (changed.getSelectedId() == 1)
        {
            proc_.setPartOutroOverride (part_, std::nullopt);
            loadIntro();
            return;
        }
        dp::OutroDials d = proc_.resolvedOutroDials (part_);
        if (const int id = endingBox_.getSelectedId(); id > 1) d.ending = (dp::Ending) (id - 2);
        if (const int id = endBarsBox_.getSelectedId(); id > 1) d.bars = (std::uint8_t) (id - 1);
        proc_.setPartOutroOverride (part_, d);
        loadIntro();
    }
    void refreshTrg()
    {
        const auto* p = proc_.structure_.at (proc_.structure_.groupHead (part_));
        trgBtn_.setButtonText (p && p->triggerNote >= 0 ? TRANS ("Note") + " " + juce::String (p->triggerNote)
                                                        : TRANS ("off"));
    }
    juce::String headColorHex() const
    {
        const dp::Part* head = proc_.structure_.at (proc_.structure_.groupHead (part_));
        return head ? juce::String (head->colorOverride) : juce::String();
    }

    DrumPersonaProcessor& proc_;
    std::size_t part_{ 0 };
    juce::Viewport viewport_;
    juce::Component content_;
    juce::Label identityTitle_, midiTitle_, introTitle_;
    TipLabel countInL_, bodyL_, rollL_, endingL_, endBarsL_;
    juce::ComboBox countInBox_, bodyBox_, rollBox_, endingBox_, endBarsBox_;
    TipLabel styleL_, drummerL_, trgL_, colourL_, percussionL_;
    juce::ComboBox styleBox_, drummerBox_, percussionBox_;
    juce::StringArray percussionIds_; // the percussion styles, in the picker's order
    TipLabel moodL_;                  // "Mood"
    juce::ComboBox moodBox_;          // 1 = as the song, 2 = Normal, k + 3 = moodIds_[k]
    juce::StringArray moodIds_;       // the part's drummer's song moods, as listed
    juce::ToggleButton sectionMoodBtn_; // its section's mood on top
    juce::StringArray styleIds_, drummerIds_; // item i + 2 <-> ids[i]
    juce::String styleListFor_;               // the global style styleIds_ was listed for
    juce::TextButton trgBtn_, colourBtn_;
    juce::TextButton exportBtn_, importBtn_;
    juce::ToggleButton secondBtn_, halfTimeBtn_;
    // The meters a part may phrase over the bar in (item k + 2; item 1 = none).
    static constexpr std::pair<std::uint8_t, std::uint8_t> kPhrases[] = {
        { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 3, 8 }, { 5, 8 }, { 7, 8 }, { 9, 8 }, { 3, 16 }, { 5, 16 }, { 7, 16 },
    };
    TipLabel phraseL_; // "Phrase over the bar"
    juce::ComboBox phraseBox_;
    juce::ComboBox phraseLimbsBox_; // item k + 1 = dp::PhraseLimbs k
    TipLabel patternL_;                            // "Pattern"
    juce::ComboBox patternBox_;                    // item 1 = each bar draws, item k + 2 = patternNames_[k]
    juce::StringArray patternNames_, optionNames_; // the part's style's, as listed
    juce::Label optionsTitle_;                     // "Style options"
    std::vector<std::unique_ptr<TipLabel>> optionLabels_;
    std::vector<std::unique_ptr<ValueSlider>> optionSliders_; // 0..100 %, one per option
    TipLabel powerL_;       // "Part power"
    ValueSlider powerS_;    // -50..+50 %, the link group's
    TipLabel powerEndL_;    // "Power at the end"
    ValueSlider powerEndS_; // -50..+50 %: where the part's ramp ends (= Part power: no ramp)
    juce::Label percTitle_;
    juce::ToggleButton percPlaysBtn_;
    TipLabel percPlayerL_, percPowerL_;
    juce::ComboBox percPlayerBox_; // 1 = inherit, k + 2 = percPlayerIds_[k]
    juce::StringArray percPlayerIds_;
    ValueSlider percPowerS_;
    juce::Label lockedNote_;
    std::unique_ptr<juce::FileChooser> chooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartSetupDock)
};
