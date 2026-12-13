// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "Theme.h"
#include "dp_model/kit_edit.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#if DP_HAS_BUILD_STAMP_HEADER
#include "dp_build_stamp.h" // generated every build; defines DP_BUILD_STAMP
#endif
#include <algorithm>
#include <functional>
#include <optional>
#include <set>
#include <vector>

// The dialogs of the kit editor and of the preferences. Each is the content of
// a juce::DialogWindow opened asynchronously (never a blocking modal loop, which
// a plug-in must not run inside a host).

namespace dp::ui
{
/** Close the dialog window that holds `c`.
    @param c a component of the dialog. */
inline void closeDialog (juce::Component& c)
{
    if (auto* w = c.findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (0);
}

// --- Change the note (and the label) of one pad ------------------------------
class NotePickerPanel : public juce::Component, private juce::ListBoxModel
{
public:
    /**
     * @param proc the processor.
     * @param piece the pad.
     * @param onDone called after the change is applied.
     */
    NotePickerPanel (DrumPersonaProcessor& proc, dp::Piece piece, std::function<void()> onDone)
        : proc_ (proc), piece_ (piece), onDone_ (std::move (onDone))
    {
        const auto kit = proc_.effectiveKit();
        const auto* pad = dp::findKitPiece (kit, piece_);
        note_ = pad != nullptr ? (int) pad->gmNote : (int) dp::gmNote (piece_);
        title_.setText (TRANS ("Change the note") + " - " + juce::String (std::string (dp::toString (piece_))),
                        juce::dontSendNotification);
        title_.setFont (dp::theme::font (16.0f, juce::Font::bold));
        addAndMakeVisible (title_);

        list_.setModel (this);
        list_.setRowHeight (20);
        list_.selectRow (note_);
        list_.scrollToEnsureRowIsOnscreen (juce::jmax (0, note_ - 4));
        addAndMakeVisible (list_);

        labelCaption_.setText (TRANS ("Label (optional)"), juce::dontSendNotification);
        addAndMakeVisible (labelCaption_);
        label_.setText (pad != nullptr ? juce::String (pad->label) : juce::String(), false);
        label_.setInputRestrictions ((int) dp::kMaxPadLabel);
        label_.setTooltip (TRANS ("A name for this pad, such as the instrument it sends to. Empty = its own name."));
        addAndMakeVisible (label_);

        ok_.setButtonText (TRANS ("OK"));
        ok_.onClick = [this] {
            apply();
        };
        cancel_.setButtonText (TRANS ("Cancel"));
        cancel_.onClick = [this] {
            closeDialog (*this);
        };
        addAndMakeVisible (ok_);
        addAndMakeVisible (cancel_);
        setSize (480, 440);
    }

    void resized() override
    {
        auto a = getLocalBounds().reduced (12);
        title_.setBounds (a.removeFromTop (26));
        a.removeFromTop (6);
        auto bottom = a.removeFromBottom (28);
        cancel_.setBounds (bottom.removeFromRight (90));
        bottom.removeFromRight (8);
        ok_.setBounds (bottom.removeFromRight (90));
        a.removeFromBottom (8);
        auto lab = a.removeFromBottom (26);
        labelCaption_.setBounds (lab.removeFromLeft (140));
        label_.setBounds (lab);
        a.removeFromBottom (8);
        list_.setBounds (a);
    }

private:
    void apply()
    {
        const int note = juce::jlimit (0, 127, list_.getSelectedRow());
        const std::string label = label_.getText().trim().toStdString();
        const auto piece = piece_;
        proc_.editKit ([=] (dp::KitDef& k) {
            dp::setPadNote (k, piece, note);
            dp::setPadLabel (k, piece, label);
        });
        if (onDone_) onDone_();
        closeDialog (*this);
    }

    // ListBoxModel
    int getNumRows() override { return 128; }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        // The theme's selection and text (JUCE ids the theme sets), readable in Dark and Light.
        const auto& lf = getLookAndFeel();
        if (selected) g.fillAll (lf.findColour (juce::PopupMenu::highlightedBackgroundColourId));
        g.setColour ((selected ? lf.findColour (juce::PopupMenu::highlightedTextColourId)
                               : lf.findColour (juce::ListBox::textColourId)));
        g.setFont (dp::theme::font (13.0f));
        g.drawText (proc_.noteLabel (row), 8, 0, w - 12, h, juce::Justification::centredLeft, true);
    }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { apply(); }
    void returnKeyPressed (int) override { apply(); }

    DrumPersonaProcessor& proc_;
    dp::Piece piece_;
    std::function<void()> onDone_;
    int note_{ 0 };
    juce::Label title_, labelCaption_;
    juce::ListBox list_;
    juce::TextEditor label_;
    juce::TextButton ok_, cancel_;
};

// --- Choke groups: pads that cut each other's sound ----------------------------
class ChokeGroupsPanel : public juce::Component
{
public:
    /**
     * @param proc the processor (its kit in effect is edited).
     * @param padLabel the name a pad shows (its label, else its own name).
     * @param onEdited called after each change that reached the kit.
     */
    ChokeGroupsPanel (DrumPersonaProcessor& proc, std::function<juce::String (dp::Piece)> padLabel,
                      std::function<void()> onEdited)
        : proc_ (proc), padLabel_ (std::move (padLabel)), onEdited_ (std::move (onEdited))
    {
        title_.setText (TRANS ("Choke groups"), juce::dontSendNotification);
        title_.setFont (dp::theme::font (16.0f, juce::Font::bold));
        addAndMakeVisible (title_);
        intro_.setText (TRANS ("A hit of one pad of a group fades out the other pads of the group still ringing, as "
                               "a hand damps a drum. The groups belong to the kit and act on its internal sound."),
                        juce::dontSendNotification);
        intro_.setFont (dp::theme::font (12.0f));
        intro_.setJustificationType (juce::Justification::topLeft);
        intro_.setMinimumHorizontalScale (1.0f); // wrapped on two lines, never squeezed
        addAndMakeVisible (intro_);
        none_.setComponentID ("choke.none");
        none_.setText (TRANS ("This kit has no choke group yet."), juce::dontSendNotification);
        none_.setJustificationType (juce::Justification::centred);
        list_.addChildComponent (none_);
        view_.setViewedComponent (&list_, false);
        view_.setScrollBarsShown (true, false);
        addAndMakeVisible (view_);

        add_.setButtonText (TRANS ("Add a group") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        add_.setComponentID ("choke.add");
        add_.setTooltip (TRANS ("Start a group with one pad of the kit, then add the pads it cuts."));
        add_.onClick = [this] {
            showPadsMenu (std::nullopt, add_);
        };
        close_.setButtonText (TRANS ("Close"));
        close_.setComponentID ("choke.close");
        close_.onClick = [this] {
            closeDialog (*this);
        };
        addAndMakeVisible (add_);
        addAndMakeVisible (close_);
        rebuild();
        setSize (760, 420);
    }

    /**
     * Start a group with one pad (the Add menu, the pad menu and the tests).
     * @param first the group's first pad.
     */
    void addGroupWith (dp::Piece first)
    {
        edit ([first] (dp::KitDef& k) { dp::addChokeGroup (k, first); });
        rebuild();
    }

    /**
     * Put a pad in a group or take it out (the group's pads menu and the tests).
     * @param group the group's index.
     * @param p the pad.
     * @param member true to put it in.
     */
    void setMember (std::size_t group, dp::Piece p, bool member)
    {
        edit ([=] (dp::KitDef& k) { dp::setChokeMember (k, group, p, member); });
        rebuild();
    }

    void resized() override
    {
        auto a = getLocalBounds().reduced (12);
        title_.setBounds (a.removeFromTop (26));
        intro_.setBounds (a.removeFromTop (40));
        a.removeFromTop (6);
        auto bottom = a.removeFromBottom (28);
        close_.setBounds (bottom.removeFromRight (100));
        add_.setBounds (bottom.removeFromLeft (
            juce::GlyphArrangement::getStringWidthInt (dp::theme::font (14.0f), add_.getButtonText()) + 40));
        a.removeFromBottom (8);
        view_.setBounds (a);
        layoutRows();
    }

private:
    static constexpr int kRowH = 64; // two lines

    struct Row
    {
        juce::Label caption, fadeCaption;
        juce::TextButton pads, cutBy, remove;
        juce::ToggleButton self;
        juce::Slider fade{ juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    };

    /**
     * Apply a change to the kit in effect (refused while the host plays).
     * @param change the change.
     * @return whether it reached the kit.
     */
    bool edit (const std::function<void (dp::KitDef&)>& change)
    {
        const bool done = proc_.editKit (change);
        if (done && onEdited_) onEdited_();
        return done;
    }

    /** One row per group of the kit in effect, made again from it. */
    void rebuild()
    {
        const auto groups = proc_.effectiveKit().chokeGroups;
        rows_.clear();
        for (std::size_t i = 0; i < groups.size(); ++i)
        {
            const auto& g = groups[i];
            auto row = std::make_unique<Row>();
            const juce::String id = "choke." + juce::String ((int) i) + ".";
            const auto number = juce::String ((int) i + 1);
            row->caption.setText (dp::plug::fillIn (TRANS ("Group %1"), { number }), juce::dontSendNotification);

            juce::StringArray names;
            for (const auto p : g.pieces) names.add (padLabel_ (p));
            row->pads.setButtonText (names.joinIntoString (", ") + juce::String::fromUTF8 (" \xE2\x96\xBE"));
            row->pads.setComponentID (id + "pads");
            row->pads.setTooltip (TRANS ("The pads of this group: a hit of one fades out the others still ringing. "
                                         "Click to add or take out a pad."));
            auto* padsBtn = &row->pads;
            row->pads.onClick = [this, i, padsBtn] {
                showPadsMenu (i, *padsBtn);
            };

            juce::StringArray cutters;
            for (const auto p : g.cutBy) cutters.add (padLabel_ (p));
            row->cutBy.setButtonText ((g.cutBy.empty()
                                           ? TRANS ("Cut by: any pad of the group")
                                           : dp::plug::fillIn (TRANS ("Cut by: %1"), { cutters.joinIntoString (", ") }))
                                      + juce::String::fromUTF8 (" \xE2\x96\xBE"));
            row->cutBy.setComponentID (id + "cutBy");
            row->cutBy.setTooltip (TRANS ("Which pads stop this group's pads: any pad of the group, or only the "
                                          "pads you pick (a closed hi-hat stops the open one, never the other way)."));
            auto* cutByBtn = &row->cutBy;
            row->cutBy.onClick = [this, i, cutByBtn] {
                showCuttersMenu (i, *cutByBtn);
            };

            row->self.setButtonText (TRANS ("Cuts itself"));
            row->self.setComponentID (id + "self");
            row->self.setToggleState (g.cutsItself, juce::dontSendNotification);
            row->self.setTooltip (TRANS ("A hit also stops the last hit of its own pad, as a hand stops a drum "
                                         "before striking it again."));
            auto* selfBtn = &row->self;
            row->self.onClick = [this, i, selfBtn] {
                const bool on = selfBtn->getToggleState();
                edit ([=] (dp::KitDef& k) { dp::setChokeCutsItself (k, i, on); });
            };

            auto& fade = row->fade;
            row->fadeCaption.setText (TRANS ("Fade"), juce::dontSendNotification);
            row->fadeCaption.setJustificationType (juce::Justification::centredRight);
            fade.setComponentID (id + "fade");
            fade.setTitle (dp::plug::fillIn (TRANS ("Fade of group %1"), { number }));
            fade.setRange (dp::kMinChokeFadeMs, dp::kMaxChokeFadeMs, 1.0);
            fade.setSkewFactorFromMidPoint (40.0);
            fade.setNumDecimalPlacesToDisplay (0);
            fade.setTextValueSuffix (" ms");
            fade.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 18);
            fade.setDoubleClickReturnValue (true, dp::kDefaultChokeFadeMs);
            fade.setValue (g.fadeMs, juce::dontSendNotification);
            fade.setTooltip (TRANS ("How long a cut sound takes to fade out: a few ms for a hi-hat, longer for a "
                                    "palm on a hand drum. Double-click: 5 ms."));
            auto* fadeSl = &fade;
            const auto commit = [this, i, fadeSl] {
                const auto ms = (float) fadeSl->getValue();
                edit ([=] (dp::KitDef& k) { dp::setChokeFade (k, i, ms); });
            };
            fade.onValueChange = [fadeSl, commit] {
                if (! fadeSl->isMouseButtonDown()) commit(); // a drag sends one change, at its end
            };
            fade.onDragEnd = commit;

            row->remove.setButtonText (TRANS ("Delete"));
            row->remove.setComponentID (id + "remove");
            row->remove.setTooltip (TRANS ("Delete this group: its pads no longer cut each other."));
            row->remove.onClick = [this, i] {
                edit ([=] (dp::KitDef& k) { dp::removeChokeGroup (k, i); });
                // Not from inside the button's own click: its row goes away.
                juce::Component::SafePointer<ChokeGroupsPanel> self (this);
                juce::MessageManager::callAsync ([self] {
                    if (self != nullptr) self->rebuild();
                });
            };

            for (juce::Component* c :
                 { (juce::Component*) &row->caption, (juce::Component*) &row->pads, (juce::Component*) &row->cutBy,
                   (juce::Component*) &row->self, (juce::Component*) &row->fadeCaption, (juce::Component*) &row->fade,
                   (juce::Component*) &row->remove })
                list_.addAndMakeVisible (c);
            rows_.push_back (std::move (row));
        }
        none_.setVisible (rows_.empty());
        add_.setEnabled (groups.size() < dp::kMaxKitChokeGroups);
        layoutRows();
    }

    /** The rows, one under the other, in the scrolled list. */
    void layoutRows()
    {
        const int w = juce::jmax (0, view_.getWidth() - view_.getScrollBarThickness());
        list_.setSize (w, juce::jmax (view_.getHeight(), (int) rows_.size() * (kRowH + 6)));
        none_.setBounds (0, 0, w, juce::jmin (60, list_.getHeight()));
        int y = 0;
        for (auto& row : rows_)
        {
            // Two lines: which pads (the group's, and who cuts them), then how (self-cut, fade, delete).
            auto top = juce::Rectangle<int> (0, y, w, kRowH / 2).reduced (0, 3);
            auto bottom = juce::Rectangle<int> (0, y + kRowH / 2, w, kRowH / 2).reduced (0, 3);
            row->caption.setBounds (top.removeFromLeft (72));
            bottom.removeFromLeft (72);
            row->cutBy.setBounds (top.removeFromRight (top.getWidth() / 2));
            top.removeFromRight (8);
            row->pads.setBounds (top);
            row->remove.setBounds (bottom.removeFromRight (80));
            bottom.removeFromRight (8);
            row->self.setBounds (bottom.removeFromLeft (140));
            row->fadeCaption.setBounds (bottom.removeFromLeft (48));
            bottom.removeFromLeft (4);
            row->fade.setBounds (bottom.removeFromLeft (220));
            y += kRowH + 6;
        }
    }

    /**
     * The pads of the kit, ticked when in the group: picking one puts it in or takes it out.
     * With no group, picking one starts a new group with it.
     * @param group the group, or nothing for a new one.
     * @param near the button the menu opens under.
     */
    void showPadsMenu (std::optional<std::size_t> group, juce::Component& near)
    {
        const auto kit = proc_.effectiveKit();
        std::vector<dp::Piece> in;
        if (group && *group < kit.chokeGroups.size()) in = kit.chokeGroups[*group].pieces;
        std::set<dp::Piece> shown = dp::kitActivePieces (kit);
        shown.insert (in.begin(), in.end()); // a pad of the group taken out of the kit stays listed
        juce::PopupMenu menu;
        for (const auto p : shown)
            menu.addItem ((int) p + 1, padLabel_ (p), true, std::find (in.begin(), in.end(), p) != in.end());
        juce::Component::SafePointer<ChokeGroupsPanel> self (this);
        dp::theme::showMenu (menu, *this, juce::PopupMenu::Options().withTargetComponent (&near),
                             [self, group, in] (int r) {
                                 if (self == nullptr || r == 0) return;
                                 const auto p = (dp::Piece) (r - 1);
                                 if (! group)
                                     self->addGroupWith (p);
                                 else
                                     self->setMember (*group, p, std::find (in.begin(), in.end(), p) == in.end());
                             });
    }

    /**
     * Who cuts a group: "any pad of the group", or the pads of the kit ticked as its cutters.
     * @param group the group.
     * @param near the button the menu opens under.
     */
    void showCuttersMenu (std::size_t group, juce::Component& near)
    {
        const auto kit = proc_.effectiveKit();
        if (group >= kit.chokeGroups.size()) return;
        const auto cutters = kit.chokeGroups[group].cutBy;
        std::set<dp::Piece> shown = dp::kitActivePieces (kit);
        shown.insert (cutters.begin(), cutters.end());
        juce::PopupMenu menu;
        menu.addItem (1, TRANS ("Any pad of the group"), true, cutters.empty());
        menu.addSeparator();
        for (const auto p : shown)
            menu.addItem ((int) p + 2, padLabel_ (p), true,
                          std::find (cutters.begin(), cutters.end(), p) != cutters.end());
        juce::Component::SafePointer<ChokeGroupsPanel> self (this);
        dp::theme::showMenu (
            menu, *this, juce::PopupMenu::Options().withTargetComponent (&near), [self, group, cutters] (int r) {
                if (self == nullptr || r == 0) return;
                if (r == 1)
                    self->setCutters (group, {});
                else
                {
                    const auto p = (dp::Piece) (r - 2);
                    self->setCutter (group, p, std::find (cutters.begin(), cutters.end(), p) == cutters.end());
                }
            });
    }

public:
    /**
     * Make a pad one of a group's cutters or not (the cutters menu and the tests).
     * @param group the group's index.
     * @param p the pad.
     * @param cutter true to make it a cutter.
     */
    void setCutter (std::size_t group, dp::Piece p, bool cutter)
    {
        edit ([=] (dp::KitDef& k) { dp::setChokeCutter (k, group, p, cutter); });
        rebuild();
    }

    /**
     * Set a group's cutters at once; none: any pad of the group cuts the others.
     * @param group the group's index.
     * @param cutters the pads.
     */
    void setCutters (std::size_t group, const std::vector<dp::Piece>& cutters)
    {
        edit ([=] (dp::KitDef& k) {
            if (group < k.chokeGroups.size()) k.chokeGroups[group].cutBy = cutters;
        });
        rebuild();
    }

private:
    DrumPersonaProcessor& proc_;
    std::function<juce::String (dp::Piece)> padLabel_;
    std::function<void()> onEdited_;
    juce::Label title_, intro_, none_;
    juce::Viewport view_;
    juce::Component list_;
    std::vector<std::unique_ptr<Row>> rows_;
    juce::TextButton add_, close_;
};

// --- Preferences --------------------------------------------------------------
class PrefsPanel : public juce::Component
{
public:
    /**
     * @param proc the processor.
     * @param onDone called after the preferences are applied.
     */
    PrefsPanel (DrumPersonaProcessor& proc, std::function<void()> onDone) : proc_ (proc), onDone_ (std::move (onDone))
    {
        const auto cur = proc_.prefs();
        title_.setText (TRANS ("Preferences"), juce::dontSendNotification);
        title_.setFont (dp::theme::font (16.0f, juce::Font::bold));
        addAndMakeVisible (title_);

        middleCCaption_.setText (TRANS ("Middle C (note 60)"), juce::dontSendNotification);
        middleC_.addItem (TRANS ("C3 (note 60 is C3)"), 1);
        middleC_.addItem (TRANS ("C4 (note 60 is C4)"), 2);
        middleC_.setSelectedId (cur.middleC == dp::MiddleC::C3 ? 1 : 2, juce::dontSendNotification);
        middleC_.setTooltip (
            TRANS ("Which octave number the note 60 gets. Reaper and Ableton call it C4; Logic and Yamaha C3."));

        // The interface's language and colours.
        languageCaption_.setText (TRANS ("Language"), juce::dontSendNotification);
        language_.addItem ("English", 1); // each language in its own words
        language_.addItem (juce::String::fromUTF8 ("Fran\xC3\xA7"
                                                   "ais"),
                           2);
        language_.addItem (juce::String::fromUTF8 ("Espa\xC3\xB1ol"), 3);
        language_.setSelectedId (cur.language == "fr" ? 2 : cur.language == "es" ? 3 : 1, juce::dontSendNotification);
        language_.setTooltip (TRANS ("The language of the plug-in's words"));
        themeCaption_.setText (TRANS ("Theme"), juce::dontSendNotification);
        themeNames_ = proc_.themeNames();
        const auto themeLabels = proc_.themeLabels();
        for (int i = 0; i < themeNames_.size(); ++i) theme_.addItem (themeLabels[i], i + 1);
        theme_.setSelectedId (juce::jmax (1, themeNames_.indexOf (juce::String::fromUTF8 (cur.theme.c_str())) + 1),
                              juce::dontSendNotification);
        theme_.setTooltip (TRANS ("The colour theme of the plug-in"));

        notationCaption_.setText (TRANS ("Note names"), juce::dontSendNotification);
        notation_.addItem (TRANS ("Automatic (follows the language)"), 1);
        notation_.addItem (TRANS ("Letters (C D E)"), 2);
        notation_.addItem (juce::String::fromUTF8 ("Solf\xC3\xA8ge (Do R\xC3\xA9 Mi)"), 3);
        notation_.addItem (TRANS ("Both (C4 and Do4)"), 4);
        notation_.setSelectedId (cur.notation == dp::Notation::Letters       ? 2
                                     : cur.notation == dp::Notation::Solfege ? 3
                                     : cur.notation == dp::Notation::Both    ? 4
                                                                             : 1,
                                 juce::dontSendNotification);

        keepCaption_.setText (TRANS ("Keep these preferences:"), juce::dontSendNotification);
        global_.setButtonText (TRANS ("For all my projects (global)"));
        project_.setButtonText (TRANS ("Only in this project"));
        for (auto* b : { &global_, &project_ })
        {
            b->setRadioGroupId (7);
            b->getProperties().set ("dpRadio", true); // round: one of the two
        }
        const bool inProject = proc_.prefsScope() == DrumPersonaProcessor::PrefsScope::Project;
        global_.setToggleState (! inProject, juce::dontSendNotification);
        project_.setToggleState (inProject, juce::dontSendNotification);
        explain_.setText (TRANS ("Global: saved on this computer and used by every project that has no preferences "
                                 "of its own. This project only: saved inside the project, used only here, and it "
                                 "takes priority over the global ones."),
                          juce::dontSendNotification);
        explain_.setFont (dp::theme::font (11.0f));
        explain_.setJustificationType (juce::Justification::topLeft);
        // (its colour: the theme's text, dimmed -- lookAndFeelChanged)

        for (auto* c : std::initializer_list<juce::Component*>{
                 &languageCaption_, &language_, &themeCaption_, &theme_, &middleCCaption_, &middleC_, &notationCaption_,
                 &notation_, &keepCaption_, &global_, &project_, &explain_ })
            addAndMakeVisible (c);

        ok_.setButtonText (TRANS ("OK"));
        ok_.onClick = [this] {
            apply();
        };
        cancel_.setButtonText (TRANS ("Cancel"));
        cancel_.onClick = [this] {
            closeDialog (*this);
        };
        addAndMakeVisible (ok_);
        addAndMakeVisible (cancel_);

        // Which binary is loaded (click to copy, for a bug report). Regenerated on
        // every build (dp_build_stamp.h, New York time).
#if DP_HAS_BUILD_STAMP_HEADER
        const juce::String stamp{ DP_BUILD_STAMP };
#else
        const juce::String stamp{ "build-unknown" };
#endif
        stamp_.setButtonText (stamp);
        stamp_.setTooltip (TRANS ("Click to copy this build stamp to the clipboard"));
        stamp_.onClick = [this, stamp] {
            juce::SystemClipboard::copyTextToClipboard (stamp);
            stamp_.setButtonText (stamp + "   (copied!)");
            juce::Component::SafePointer<juce::TextButton> b (&stamp_);
            juce::Timer::callAfterDelay (1200, [b, stamp] {
                if (b != nullptr) b->setButtonText (stamp);
            });
        };
        addAndMakeVisible (stamp_);
        setSize (460, 394);
    }

    /** The explanation in the theme's text, dimmed (found white on Light). */
    void lookAndFeelChanged() override
    {
        explain_.setColour (juce::Label::textColourId,
                            getLookAndFeel().findColour (juce::Label::textColourId).withAlpha (0.75f));
    }

    void resized() override
    {
        auto a = getLocalBounds().reduced (14);
        title_.setBounds (a.removeFromTop (26));
        a.removeFromTop (8);
        auto row = [&] (juce::Label& cap, juce::Component& c) {
            auto r = a.removeFromTop (26);
            cap.setBounds (r.removeFromLeft (150));
            c.setBounds (r);
            a.removeFromTop (6);
        };
        row (languageCaption_, language_);
        row (themeCaption_, theme_);
        row (middleCCaption_, middleC_);
        row (notationCaption_, notation_);
        a.removeFromTop (6);
        keepCaption_.setBounds (a.removeFromTop (22));
        global_.setBounds (a.removeFromTop (24));
        project_.setBounds (a.removeFromTop (24));
        a.removeFromTop (4);
        auto buttons = a.removeFromBottom (28);
        cancel_.setBounds (buttons.removeFromRight (90));
        buttons.removeFromRight (8);
        ok_.setBounds (buttons.removeFromRight (90));
        buttons.removeFromRight (8);
        stamp_.setBounds (buttons.removeFromLeft (juce::jmin (buttons.getWidth(), 240)));
        explain_.setBounds (a.reduced (0, 4));
    }

private:
    void apply()
    {
        dp::Prefs p;
        p.middleC = middleC_.getSelectedId() == 1 ? dp::MiddleC::C3 : dp::MiddleC::C4;
        switch (notation_.getSelectedId())
        {
            case 2:  p.notation = dp::Notation::Letters; break;
            case 3:  p.notation = dp::Notation::Solfege; break;
            case 4:  p.notation = dp::Notation::Both; break;
            default: p.notation = dp::Notation::Auto; break;
        }
        p.language = language_.getSelectedId() == 2 ? "fr" : language_.getSelectedId() == 3 ? "es" : "en";
        if (const int t = theme_.getSelectedId() - 1; t >= 0 && t < themeNames_.size())
            p.theme = themeNames_[t].toStdString();
        proc_.setPrefs (p,
                        project_.getToggleState() ? DrumPersonaProcessor::PrefsScope::Project
                                                  : DrumPersonaProcessor::PrefsScope::Global);
        if (onDone_) onDone_();
        closeDialog (*this);
    }

    DrumPersonaProcessor& proc_;
    std::function<void()> onDone_;
    juce::Label title_, middleCCaption_, notationCaption_, keepCaption_, explain_;
    juce::Label languageCaption_, themeCaption_;
    juce::ComboBox middleC_, notation_, language_, theme_;
    juce::StringArray themeNames_; // theme_ item i + 1 <-> themeNames_[i]
    juce::ToggleButton global_, project_;
    juce::TextButton ok_, cancel_, stamp_;
};

// --- The kit as a keyboard-friendly list ---------------------------------------
class KitListPanel : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    /**
     * @param proc the processor.
     * @param onPick called with a pad and its screen area when the user opens its menu
     *               (Return, double-click).
     */
    KitListPanel (DrumPersonaProcessor& proc, std::function<void (dp::Piece, juce::Rectangle<int>)> onPick)
        : proc_ (proc), onPick_ (std::move (onPick))
    {
        title_.setText (TRANS ("Kit pads"), juce::dontSendNotification);
        title_.setFont (dp::theme::font (16.0f, juce::Font::bold));
        addAndMakeVisible (title_);
        hint_.setText (TRANS ("Up and Down choose a pad, Return opens its menu."), juce::dontSendNotification);
        hint_.setFont (dp::theme::font (11.0f));
        // (its colour: the theme's text, dimmed -- lookAndFeelChanged)
        addAndMakeVisible (hint_);
        list_.setModel (this);
        list_.setRowHeight (22);
        addAndMakeVisible (list_);
        close_.setButtonText (TRANS ("Close"));
        close_.onClick = [this] {
            closeDialog (*this);
        };
        addAndMakeVisible (close_);
        refresh();
        startTimerHz (4); // follows the kit when a menu changes it
        setSize (560, 520);
    }

    /** The hint in the theme's text, dimmed. */
    void lookAndFeelChanged() override
    {
        hint_.setColour (juce::Label::textColourId,
                         getLookAndFeel().findColour (juce::Label::textColourId).withAlpha (0.75f));
    }

    void resized() override
    {
        auto a = getLocalBounds().reduced (12);
        title_.setBounds (a.removeFromTop (26));
        hint_.setBounds (a.removeFromTop (18));
        a.removeFromTop (4);
        close_.setBounds (a.removeFromBottom (28).removeFromRight (90));
        a.removeFromBottom (8);
        list_.setBounds (a);
    }

private:
    void timerCallback() override
    {
        if (proc_.kitRevision() != revision_ || proc_.showPercussion_ != showingSlots_) refresh();
    }
    void refresh()
    {
        revision_ = proc_.kitRevision();
        showingSlots_ = proc_.showPercussion_;
        kit_ = proc_.effectiveKit();
        list_.updateContent();
        list_.repaint();
    }

    juce::String padText (dp::Piece p) const
    {
        const juce::String name (std::string (dp::toString (p)));
        if (const auto* pad = dp::findKitPiece (kit_, p))
        {
            const auto label = pad->label.empty() ? name : juce::String (pad->label) + " (" + name + ")";
            return label + "   -   " + proc_.noteLabel (pad->gmNote);
        }
        const auto state = dp::padState (kit_, p);
        if (state == dp::PadState::Muted) return name + "   -   " + TRANS ("muted");
        if (state == dp::PadState::Redirect)
            return name + "   -   " + juce::String::fromUTF8 ("\xE2\x86\x92 ")
                + juce::String (std::string (dp::toString (*dp::padRedirectTarget (kit_, p))));
        return name + "   -   " + TRANS ("not in the kit");
    }

    // ListBoxModel
    int getNumRows() override
    { return proc_.showPercussion_ ? dp::kNumPieces : dp::kNumDrumPieces; } // the slots with Show percussion
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        const auto& lf = getLookAndFeel();
        if (selected) g.fillAll (lf.findColour (juce::PopupMenu::highlightedBackgroundColourId));
        const auto p = (dp::Piece) row;
        const bool active = dp::findKitPiece (kit_, p) != nullptr;
        g.setColour ((selected ? lf.findColour (juce::PopupMenu::highlightedTextColourId)
                               : lf.findColour (juce::ListBox::textColourId))
                         .withAlpha (active ? 1.0f : 0.55f));
        g.setFont (dp::theme::font (13.0f));
        g.drawText (padText (p), 8, 0, w - 12, h, juce::Justification::centredLeft, true);
    }
    void open (int row)
    {
        if (row < 0 || row >= getNumRows() || ! onPick_) return;
        const auto rowArea = list_.getRowPosition (row, true); // relative to the list
        onPick_ ((dp::Piece) row, localAreaToGlobal (rowArea + list_.getPosition()));
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { open (row); }
    void returnKeyPressed (int row) override { open (row); }

    DrumPersonaProcessor& proc_;
    std::function<void (dp::Piece, juce::Rectangle<int>)> onPick_;
    unsigned revision_{ ~0u };
    bool showingSlots_{ false }; // the Show percussion the list was built for
    dp::KitDef kit_;
    juce::Label title_, hint_;
    juce::ListBox list_;
    juce::TextButton close_;
};
} // namespace dp::ui
