// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "HoverTip.h"
#include "PluginProcessor.h"
#include "Readout.h"
#include "Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "ValueSlider.h"

// The Habits dock: per-part overrides of a drummer's playing habits (persona
// elements), edited PER PART like Pocket/Fill -- a local "just this song" tweak
// that does NOT make a new drummer. A part inherits the drummer's habit until a
// dial is moved, then this part owns the override; linked parts inherit the
// head's. The habits are grouped in a ConcertinaPanel (like the Fill tab) so the
// list stays readable as more are added: collapse a group you are not using.
class HabitsDock : public juce::Component
{
public:
    explicit HabitsDock (DrumPersonaProcessor& proc) : proc_ (proc)
    {
        scopeLabel_.setFont (dp::theme::font (11.0f));
        scopeLabel_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (scopeLabel_);

        resetBtn_.setButtonText (TRANS ("Reset to drummer"));
        resetBtn_.setTooltip (TRANS ("Drop this part's habit overrides and inherit the drummer"));
        resetBtn_.onClick = [this] {
            proc_.clearPartGhostLayerOverride (part_);
            proc_.clearPartTomPatternOverride (part_);
            proc_.clearPartZoneHat (part_);
            proc_.setPartFlamAmount (part_, 0.0f);
            proc_.setPartCrossStickThr (part_, 0.0f);
            proc_.setPartRimshotThr (part_, 0.0f);
            proc_.clearPartAccents (part_);
            proc_.clearPartSimplify (part_);
            load();
        };
        addAndMakeVisible (resetBtn_);

        auto prep = [] (juce::Slider& s, TipLabel& lab, juce::Component& parent, const juce::String& name, double lo,
                        double hi, const juce::String& tip) {
            lab.setText (name, juce::dontSendNotification);
            lab.setFont (dp::theme::font (11.0f));
            lab.tipFrom (s); // hovering the caption explains the field
            parent.addAndMakeVisible (lab);
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
            s.setRange (lo, hi, 0.01);
            dp::ui::hundredsReadout (s); // 0..100, not 0.00..1.00
            s.setTooltip (tip);
            parent.addAndMakeVisible (s);
        };

        // --- Snare ghost notes group ---
        prep (densityS_, densityL_, ghosts_, TRANS ("Density"), 0.0, 1.0,
              TRANS ("How many soft ghost snare notes this part plays (0 = none)"));
        prep (syncS_, syncL_, ghosts_, TRANS ("Syncopation"), 0.0, 1.0, TRANS ("How off-beat the ghosts sit"));
        densityS_.onValueChange = [this] {
            commitGhosts();
        };
        syncS_.onValueChange = [this] {
            commitGhosts();
        };
        ghosts_.rows = { { &densityL_, &densityS_ }, { &syncL_, &syncS_ } };

        // --- Tom pattern group ---
        prep (rollS_, rollL_, tom_, TRANS ("Roll"), 0.0, 1.0,
              TRANS ("How much a rolling tom undercurrent is woven into this part's groove (0 = none)"));
        prep (amountS_, amountL_, tom_, TRANS ("Amount"), 0.0, 1.0,
              TRANS ("How loud the rolling toms are relative to the groove"));
        rollS_.onValueChange = [this] {
            commitTom();
        };
        amountS_.onValueChange = [this] {
            commitTom();
        };
        tom_.rows = { { &rollL_, &rollS_ }, { &amountL_, &amountS_ } };

        // --- Zone group ---
        prep (zoneS_, zoneL_, zone_, TRANS ("Hi-hat"), -1.0, 1.0,
              TRANS ("Which part of the bar the hi-hat plays: centre = whole bar, "
                     "left = front only, right = back only"));
        zoneS_.onValueChange = [this] {
            commitZone();
        };
        zone_.rows = { { &zoneL_, &zoneS_ } };

        // --- More habits group ---
        prep (flamS_, flamL_, more_, TRANS ("Flam"), 0.0, 1.0,
              TRANS ("How often strong snare/tom hits get a flam (grace note just before)"));
        prep (xstickS_, xstickL_, more_, TRANS ("Cross-stick"), 0.0, 1.0,
              TRANS ("Power above which the snare plays cross-stick for this part (0 = off)"));
        prep (rimS_, rimL_, more_, TRANS ("Rimshot"), 0.0, 1.0,
              TRANS ("Power above which the snare plays a rimshot for this part (0 = off)"));
        flamS_.onValueChange = [this] {
            proc_.setPartFlamAmount (part_, (float) flamS_.getValue());
            refreshScope();
        };
        xstickS_.onValueChange = [this] {
            proc_.setPartCrossStickThr (part_, (float) xstickS_.getValue());
            refreshScope();
        };
        rimS_.onValueChange = [this] {
            proc_.setPartRimshotThr (part_, (float) rimS_.getValue());
            refreshScope();
        };
        more_.rows = { { &flamL_, &flamS_ }, { &xstickL_, &xstickS_ }, { &rimL_, &rimS_ } };

        // --- Accents group: this part's complexity (0..200%, inherit = global) ---
        prep (accentS_, accentL_, accents_, TRANS ("Accents"), 0.0, 2.0,
              TRANS ("How busy and ornamented this part plays (crashes, open hats, kick pushes, tom runs). "
                     "Follows the global Accents dial until you move it; Reset to drummer goes back."));
        dp::ui::hundredsReadout (accentS_, "%");
        accentS_.onValueChange = [this] {
            proc_.setPartAccents (part_, (float) accentS_.getValue());
            refreshScope();
        };
        prep (simplifyS_, simplifyL_, accents_, TRANS ("Simplify"), 0.0, 1.0,
              TRANS ("Simplify for this part: the higher, the simpler it plays, down to the essentials. Follows "
                     "the global Simplify dial (and its automation) until you move it; Reset to drummer goes back."));
        simplifyS_.setComponentID ("habits.simplify");
        dp::ui::hundredsReadout (simplifyS_, "%");
        simplifyS_.onValueChange = [this] {
            proc_.setPartSimplify (part_, (float) simplifyS_.getValue());
            refreshScope();
        };
        accents_.rows = { { &accentL_, &accentS_ }, { &simplifyL_, &simplifyS_ } };

        addAndMakeVisible (concertina_);
        addGroup (ghosts_, TRANS ("Snare ghost notes"));
        addGroup (tom_, TRANS ("Tom pattern"));
        addGroup (zone_, TRANS ("Zone"));
        addGroup (accents_, TRANS ("Accents"));
        addGroup (more_, TRANS ("More habits"));
        // Our groups are short -- their heights sum to LESS than the tab area.
        // A ConcertinaPanel stretches panels to fill leftover space, which would
        // pop every group open. Add a header-less spacer panel with NO max size
        // so IT soaks up the slack, leaving the real groups at the size we set.
        // (The Fill tab avoids this only because its content is already tall.)
        concertina_.addPanel (-1, &spacer_, false);
        concertina_.setPanelHeaderSize (&spacer_, 0);
        // Open the first group; the rest stay collapsed, the spacer eats the rest.
        if (! groups_.empty()) concertina_.expandPanelFully (groups_.front(), false);
        refreshTheme();
    }

    void setPart (std::size_t i)
    {
        part_ = i;
        load();
    }

    void rebuildUiText()
    {
        resetBtn_.setButtonText (TRANS ("Reset to drummer"));
        resetBtn_.setTooltip (TRANS ("Drop this part's habit overrides and inherit the drummer"));
        densityL_.setText (TRANS ("Density"), juce::dontSendNotification);
        syncL_.setText (TRANS ("Syncopation"), juce::dontSendNotification);
        rollL_.setText (TRANS ("Roll"), juce::dontSendNotification);
        amountL_.setText (TRANS ("Amount"), juce::dontSendNotification);
        zoneL_.setText (TRANS ("Hi-hat"), juce::dontSendNotification);
        flamL_.setText (TRANS ("Flam"), juce::dontSendNotification);
        xstickL_.setText (TRANS ("Cross-stick"), juce::dontSendNotification);
        rimL_.setText (TRANS ("Rimshot"), juce::dontSendNotification);
        densityS_.setTooltip (TRANS ("How many soft ghost snare notes this part plays (0 = none)"));
        syncS_.setTooltip (TRANS ("How off-beat the ghosts sit"));
        rollS_.setTooltip (TRANS ("How much a rolling tom undercurrent is woven into this part's groove (0 = none)"));
        amountS_.setTooltip (TRANS ("How loud the rolling toms are relative to the groove"));
        zoneS_.setTooltip (TRANS ("Which part of the bar the hi-hat plays: centre = whole bar, "
                                  "left = front only, right = back only"));
        flamS_.setTooltip (TRANS ("How often strong snare/tom hits get a flam (grace note just before)"));
        xstickS_.setTooltip (TRANS ("Power above which the snare plays cross-stick for this part (0 = off)"));
        rimS_.setTooltip (TRANS ("Power above which the snare plays a rimshot for this part (0 = off)"));
        accentL_.setText (TRANS ("Accents"), juce::dontSendNotification);
        simplifyL_.setText (TRANS ("Simplify"), juce::dontSendNotification);
        simplifyS_.setTooltip (
            TRANS ("Simplify for this part: the higher, the simpler it plays, down to the essentials. Follows "
                   "the global Simplify dial (and its automation) until you move it; Reset to drummer goes back."));
        accentS_.setTooltip (
            TRANS ("How busy and ornamented this part plays (crashes, open hats, kick pushes, tom runs). "
                   "Follows the global Accents dial until you move it; Reset to drummer goes back."));
        // Same order as the addGroup calls in the constructor.
        const char* titles[] = { "Snare ghost notes", "Tom pattern", "Zone", "Accents", "More habits" };
        for (std::size_t i = 0; i < headers_.size() && i < std::size (titles); ++i)
            headers_[i]->setHeading (TRANS (titles[i]));
        refreshScope();
    }

    void refreshTheme()
    {
        repaint();
        for (auto& h : headers_) h->repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        resetBtn_.setBounds (r.removeFromTop (22));
        r.removeFromTop (2);
        scopeLabel_.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        concertina_.setBounds (r);
    }

    void paint (juce::Graphics& g) override
    {
        // Brushed in a Metal theme, the grain anchored at the tabs' corner so every tab shows the same sheet.
        dp::theme::paintPanel (g, getLocalBounds().toFloat(), proc_.currentTheme(), 6.0f,
                               juce::Point<float> ((float) -getX(), (float) -getY()));
    }

private:
    // A group = a titled component holding (label, slider) rows, laid out
    // vertically. Knows its preferred height for the ConcertinaPanel.
    struct Grp : juce::Component
    {
        std::vector<std::pair<juce::Label*, juce::Slider*>> rows;
        int preferredHeight() const { return (int) rows.size() * (rowH + gap) + pad * 2; }
        static constexpr int rowH = 24, gap = 4, pad = 4;
        void resized() override
        {
            int y = pad;
            for (auto& [lab, s] : rows)
            {
                auto area = juce::Rectangle<int> (pad, y, getWidth() - 2 * pad, rowH);
                lab->setBounds (area.removeFromLeft (92));
                s->setBounds (area);
                y += rowH + gap;
            }
        }
    };

    void addGroup (Grp& grp, const juce::String& title)
    {
        concertina_.addPanel (-1, &grp, false);
        concertina_.setPanelHeaderSize (&grp, 22);
        concertina_.setMaximumPanelSize (&grp, grp.preferredHeight());
        auto hdr = std::make_unique<dp::theme::AccordionHeader> (concertina_, grp, title,
                                                                 [this] { return proc_.currentTheme(); });
        concertina_.setCustomPanelHeader (&grp, hdr.get(), false);
        headers_.push_back (std::move (hdr));
        groups_.push_back (&grp);
    }

    void load()
    {
        const auto g = proc_.resolvedGhostLayer (part_);
        densityS_.setValue (g ? g->density : 0.0, juce::dontSendNotification);
        syncS_.setValue (g ? g->syncopation : 0.0, juce::dontSendNotification);
        const auto t = proc_.resolvedTomPattern (part_);
        rollS_.setValue (t ? t->roll : 0.0, juce::dontSendNotification);
        amountS_.setValue (t ? t->amount : 0.0, juce::dontSendNotification);
        const auto z = proc_.resolvedZoneHat (part_);
        zoneS_.setValue (z ? *z : 0.0, juce::dontSendNotification);
        const auto fa = proc_.resolvedFlamAmount (part_);
        const auto cs = proc_.resolvedCrossStickThr (part_);
        const auto rs = proc_.resolvedRimshotThr (part_);
        flamS_.setValue (fa ? *fa : 0.0, juce::dontSendNotification);
        xstickS_.setValue (cs ? *cs : 0.0, juce::dontSendNotification);
        rimS_.setValue (rs ? *rs : 0.0, juce::dontSendNotification);
        accentS_.setValue (proc_.resolvedAccents (part_), juce::dontSendNotification);
        accentS_.updateText();
        simplifyS_.setValue (proc_.resolvedSimplify (part_), juce::dontSendNotification);
        simplifyS_.updateText();
        refreshScope();
        // Editing the percussion: only its Accents apply (the rest are the drummer's habits).
        const bool drums = proc_.editedLayer() == DrumPersonaProcessor::LayerId::Drums;
        for (auto* s : { &densityS_, &syncS_, &rollS_, &amountS_, &zoneS_, &flamS_, &xstickS_, &rimS_ })
            s->setEnabled (drums);
    }
    void commitGhosts()
    {
        dp::GhostLayerElement g;
        g.density = (float) densityS_.getValue();
        g.syncopation = (float) syncS_.getValue();
        proc_.setPartGhostLayerOverride (part_, g);
        refreshScope();
    }
    void commitTom()
    {
        dp::TomPatternElement t;
        t.roll = (float) rollS_.getValue();
        t.amount = (float) amountS_.getValue();
        proc_.setPartTomPatternOverride (part_, t);
        refreshScope();
    }
    void commitZone()
    {
        proc_.setPartZoneHat (part_, (float) zoneS_.getValue());
        refreshScope();
    }
    void refreshScope()
    {
        const bool overridden = proc_.partHasGhostLayerOverride (part_) || proc_.partHasTomPatternOverride (part_)
            || proc_.partHasZoneHat (part_) || proc_.partHasHabitExtras (part_);
        scopeLabel_.setText (overridden
                                 ? TRANS ("This part overrides the drummer's habits (just this song).")
                                 : TRANS ("Inheriting the drummer's habits - move a dial to override this part."),
                             juce::dontSendNotification);
    }

    DrumPersonaProcessor& proc_;
    std::size_t part_{ 0 };
    juce::Label scopeLabel_;
    juce::TextButton resetBtn_;

    ValueSlider densityS_, syncS_, rollS_, amountS_, zoneS_, flamS_, xstickS_, rimS_, accentS_, simplifyS_;
    TipLabel densityL_, syncL_, rollL_, amountL_, zoneL_, flamL_, xstickL_, rimL_, accentL_, simplifyL_;

    // Destroy the concertina BEFORE the groups it points at.
    Grp ghosts_, tom_, zone_, accents_, more_;
    juce::Component spacer_;                 // soaks leftover space (no max set)
    std::vector<Grp*> groups_;              // non-owning, first-open at init
    std::vector<std::unique_ptr<dp::theme::AccordionHeader>> headers_;
    juce::ConcertinaPanel concertina_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HabitsDock)
};
