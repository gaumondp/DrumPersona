// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "PluginProcessor.h"
#include "Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "ValueSlider.h"
#include <functional>

// One row of the song structure, kept STRUCTURAL only: kind, bars, repeats,
// link, lock, move, delete. All per-part settings (style/drummer override,
// trigger, colour, fill flags, pocket/shuffle/timing) live in the right-panel
// tabs (Part setup / Pocket / Habits / Fill), reached by clicking the row.
// Highlighted when it is the part currently playing. The editor paints the
// column headers above the rows from the same `columns` layout.
class PartRow : public juce::Component
{
public:
    /** Where each column of a row sits (shared with the editor's header). */
    struct Columns
    { juce::Rectangle<int> menu, number, kind, bars, reps, link, lock, order, perc; };

    /**
     * Lay a row's columns out. Steppers and buttons keep their size; the link
     * box takes what is left (up to a comfortable width), the spare room goes
     * before the lock so the right-hand buttons stay aligned.
     * @param row the row's bounds (or a header band of the same width).
     * @return the columns.
     */
    static Columns columns (juce::Rectangle<int> row)
    {
        constexpr int gap = 12, kindW = 104, stepW = 92, lockW = 26, orderW = 2 * 24 + 2, linkMax = 160;
        Columns c;
        auto r = row.reduced (2, 3);
        c.menu = r.removeFromLeft (22);
        c.number = r.removeFromLeft (20);
        c.kind = r.removeFromLeft (kindW);
        r.removeFromLeft (gap);
        c.bars = r.removeFromLeft (stepW);
        r.removeFromLeft (gap);
        c.reps = r.removeFromLeft (stepW);
        r.removeFromLeft (gap);
        c.order = r.removeFromRight (orderW);
        r.removeFromRight (gap);
        c.lock = r.removeFromRight (lockW);
        r.removeFromRight (gap);
        c.perc = r.removeFromRight (30); // whether the percussion plays (with two layers)
        r.removeFromRight (gap / 2);
        c.link = r.removeFromLeft (juce::jlimit (60, linkMax, r.getWidth()));
        return c;
    }

    /** The narrowest row that shows every column at its size. */
    static constexpr int kMinWidth = 2 * 2 + 22 + 20 + 104 + 12 + 92 + 12 + 92 + 12 + 120 + 6 + 30 + 12 + 26 + 12 + 50;

    /**
     * A section kind as the user reads it, in the UI language.
     * @param k the kind.
     * @return its translated name.
     */
    static juce::String kindLabel (dp::SectionKind k)
    {
        switch (k)
        {
            case dp::SectionKind::Intro:      return TRANS ("Intro");
            case dp::SectionKind::Verse:      return TRANS ("Verse");
            case dp::SectionKind::PreChorus:  return TRANS ("Pre-Chorus");
            case dp::SectionKind::Chorus:     return TRANS ("Chorus");
            case dp::SectionKind::Bridge:     return TRANS ("Bridge");
            case dp::SectionKind::Outro:      return TRANS ("Outro");
            case dp::SectionKind::DrumSolo:   return TRANS ("Drum Solo");
            case dp::SectionKind::Breakdown:  return TRANS ("Breakdown");
            case dp::SectionKind::Interlude:  return TRANS ("Interlude");
            case dp::SectionKind::Transition: return TRANS ("Transition");
            case dp::SectionKind::StopTime:   return TRANS ("Stop-time");
            case dp::SectionKind::Generic:    return TRANS ("Other"); // "Generic" is a drummer category word
        }
        return {};
    }

    PartRow (DrumPersonaProcessor& proc, std::size_t index) : proc_ (proc), index_ (index)
    {
        for (int i = 0; i < dp::kNumSectionKinds; ++i) kindBox_.addItem (kindLabel ((dp::SectionKind) i), i + 1);
        kindBox_.setTooltip (TRANS ("The part's kind. Choosing one sets its starting values: an Interlude plays "
                                    "in half time and a little softer, a Breakdown softer, a Transition is two bars, "
                                    "a Stop-time one bar of hits on the downbeat"));
        const auto* p = proc_.structure_.at (index_);
        if (p != nullptr) kindBox_.setSelectedId ((int) p->kind + 1, juce::dontSendNotification);
        kindBox_.onChange = [this] {
            proc_.setPartKind (index_, (dp::SectionKind) (kindBox_.getSelectedId() - 1));
            refreshValues(); // a kind may bring its own length
            repaint();
            if (onKindChanged) onKindChanged (index_); // and its half time or part power
        };
        addAndMakeVisible (kindBox_);

        // A stepper is one block: [-| value |+], the buttons joined to the value.
        // The value is a juce::Slider showing only its text box: JUCE holds it
        // to 1..64, lets the user type a number (and the arrow keys step it);
        // our two buttons step it too, so the look stays the framed block.
        auto setupStepper = [this] (juce::Slider& v, juce::TextButton& minus, juce::TextButton& plus,
                                    const juce::String& what, const std::function<void (int)>& commit) {
            // A bar slider's text box fills the whole slider (LookAndFeel_V2::getSliderLayout):
            // a number box. Its bar is drawn transparent, and a drag never jumps to the mouse.
            v.setSliderStyle (juce::Slider::LinearBar);
            v.setRange (1.0, 64.0, 1.0);
            v.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0); // editable text
            v.setSliderSnapsToMousePosition (false);
            v.setNumDecimalPlacesToDisplay (0);
            const auto ink = dp::theme::toColour (proc_.currentTheme().textRgba());
            v.setColour (juce::Slider::textBoxTextColourId, ink);
            v.setColour (juce::Slider::trackColourId, juce::Colours::transparentBlack);
            v.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack); // paint() draws it
            v.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            v.setTooltip (TRANS ("Type a number, or use - and +") + " (" + what + ")");
            v.onValueChange = [&v, commit] {
                commit ((int) v.getValue());
            };
            addAndMakeVisible (v);
            minus.setButtonText (juce::String::fromUTF8 ("\xE2\x88\x92")); // a real minus sign
            plus.setButtonText ("+");
            minus.setConnectedEdges (juce::Button::ConnectedOnRight);
            plus.setConnectedEdges (juce::Button::ConnectedOnLeft);
            minus.setTooltip (TRANS ("Fewer") + " " + what);
            plus.setTooltip (TRANS ("More") + " " + what);
            minus.onClick = [&v] {
                v.setValue (v.getValue() - v.getInterval());
            }; // JUCE clamps to the range
            plus.onClick = [&v] {
                v.setValue (v.getValue() + v.getInterval());
            };
            addAndMakeVisible (minus);
            addAndMakeVisible (plus);
        };
        setupStepper (barsVal_, barsMinus_, barsPlus_, TRANS ("bars"), [this] (int n) {
            proc_.setPartBars (index_, n);
            refreshValues(); // a locked part refuses: show what it kept
        });
        setupStepper (repsVal_, repsMinus_, repsPlus_, TRANS ("repeats"), [this] (int n) {
            proc_.setPartReps (index_, n);
            refreshValues();
        });
        refreshValues();

        // The part's menu (⋮): its takes, its link to its lead, removing it.
        setComponentID ("part.row." + juce::String ((int) index_));
        menuBtn_.setComponentID ("part.menu." + juce::String ((int) index_));
        menuBtn_.setButtonText (juce::String::fromUTF8 ("\xE2\x8B\xAE"));
        menuBtn_.setTooltip (TRANS ("This part: a new take, its link, removing it"));
        menuBtn_.onClick = [this] {
            juce::Component::SafePointer<PartRow> self (this);
            dp::theme::showMenu (partMenu(), *this, juce::PopupMenu::Options().withTargetComponent (&menuBtn_),
                                 [self] (int r) {
                                     if (self != nullptr) self->choosePartMenuItem (r);
                                 });
        };
        addAndMakeVisible (menuBtn_);

        upBtn_.setButtonText ("^");
        downBtn_.setButtonText ("v");
        upBtn_.setTooltip (TRANS ("Move this part up"));
        downBtn_.setTooltip (TRANS ("Move this part down"));
        upBtn_.onClick = [this] {
            if (onMove) onMove (index_, -1);
        };
        downBtn_.onClick = [this] {
            if (onMove) onMove (index_, +1);
        };
        addAndMakeVisible (upBtn_);
        addAndMakeVisible (downBtn_);

        // Link selector: a structural relation between parts (kept on the row). Each link group
        // has a letter every member shows, the first one "(lead)"; the list offers only the
        // earlier parts of this part's kind.
        linkBox_.setComponentID ("part.link." + juce::String ((int) index_));
        buildLinkBox();
        linkBox_.onChange = [this] {
            const int sel = linkBox_.getSelectedId() - 1;
            proc_.setPartLink (index_, sel == (int) index_ ? -1 : sel);
            if (onLinkChanged) onLinkChanged (index_); // every row of the group shows it
        };
        addAndMakeVisible (linkBox_);

        // Lock: an open / a closed padlock, the closed one on the accent colour.
        lockBtn_.setImages (padlock (false).get(), nullptr, nullptr, nullptr, padlock (true).get());
        lockBtn_.setClickingTogglesState (false); // the processor decides (it may refuse)
        lockBtn_.setColour (juce::TextButton::buttonOnColourId,
                            dp::theme::toColour (proc_.currentTheme().accentRgba()));
        lockBtn_.onClick = [this] {
            const auto* part = proc_.structure_.at (index_);
            if (part != nullptr && proc_.setPartLocked (index_, ! part->locked)) refreshLock();
            if (onLockChanged) onLockChanged (index_);
        };
        addAndMakeVisible (lockBtn_);
        percDot_.setComponentID ("part.perc." + juce::String (index_));
        percDot_.setTooltip (TRANS ("The percussion in this part (full: it plays). Click: its settings in the tabs"));
        percDot_.onClick = [this] {
            if (onSelectPart) onSelectPart (index_);
            if (onPercussion) onPercussion (index_);
        };
        addChildComponent (percDot_);
        percDot_.setVisible (proc_.hasLayer (DrumPersonaProcessor::LayerId::Percussion));
        refreshLock();
    }

    // Clicking the row (not a child control) selects this part so the right
    // panel (Part setup / Pocket / Habits / Fill) follows it.
    void mouseDown (const juce::MouseEvent&) override
    {
        if (onSelectPart) onSelectPart (index_);
    }

    void setPlaying (bool p)
    {
        if (p != playing_)
        {
            playing_ = p;
            repaint();
        }
    }
    // The part the right-panel tabs act on. Drawn as an inset border so it never
    // changes the row's height (no vertical shift of other parts).
    void setSelected (bool s)
    {
        if (s != selected_)
        {
            selected_ = s;
            repaint();
        }
    }

    /** Re-read the lock: the button state, and what a locked part greys. */
    void refreshLock()
    {
        const auto* p = proc_.structure_.at (index_);
        const bool locked = p != nullptr && p->locked;
        lockBtn_.setToggleState (locked, juce::dontSendNotification);
        lockBtn_.setTooltip (locked ? TRANS ("Locked: this part keeps its notes. Click to unlock")
                                    : TRANS ("Lock this part: it keeps the notes it plays now"));
        for (juce::Component* c :
             { (juce::Component*) &barsMinus_, (juce::Component*) &barsPlus_, (juce::Component*) &repsMinus_,
               (juce::Component*) &repsPlus_, (juce::Component*) &barsVal_, (juce::Component*) &repsVal_,
               (juce::Component*) &linkBox_ })
            c->setEnabled (! locked);
        repaint();
    }

    // The part menu's items.
    static constexpr int kMenuNewTake = 1, kMenuGroupTake = 2, kMenuSameNotes = 4, kMenuUnlink = 5, kMenuRemove = 6,
                         kMenuTakeBase = 100; // + the take's place in the list

    /**
     * The part's menu: a new take (for it, or its whole link group), the previous take, the same
     * notes as its lead, unlink, remove. What does not apply is greyed: a locked part takes no
     * take, a copy follows its lead's takes, an unlinked part has no lead.
     * @return the menu.
     */
    juce::PopupMenu partMenu() const
    {
        juce::PopupMenu m;
        const auto& s = proc_.structure_;
        const auto* p = s.at (index_);
        if (p == nullptr) return m;
        const bool locked = p->locked, linked = p->linkedTo >= 0, copy = linked && p->sameNotes;
        const auto groups = s.linkGroups();
        const auto head = s.groupHead (index_);
        m.addItem (kMenuNewTake, TRANS ("New take"), ! locked && ! copy);
        if (groups[index_] >= 0) m.addItem (kMenuGroupTake, TRANS ("New take for all linked parts"), true);
        // Its takes, oldest first, the one playing ticked: any of them plays again.
        juce::PopupMenu takes;
        const auto list = dp::takesOf (*p);
        for (std::size_t k = 0; k < list.size(); ++k)
        {
            auto text = TRANS ("Take %1").replace ("%1", juce::String ((int) k + 1));
            if (list[k].made > 0)
                text << juce::String::fromUTF8 (" \xE2\x80\x94 ") << DrumPersonaProcessor::timeLabel (list[k].made);
            takes.addItem (kMenuTakeBase + (int) k, text, ! locked && ! copy, list[k].take == p->take);
        }
        m.addSubMenu (TRANS ("Takes"), takes, list.size() > 1);
        if (linked)
        {
            m.addSeparator();
            const auto lead = juce::String ((int) head + 1);
            m.addItem (kMenuSameNotes, TRANS ("Same notes as part %1").replace ("%1", lead), ! locked, p->sameNotes);
            m.addItem (kMenuUnlink, TRANS ("Unlink from part %1").replace ("%1", juce::String (p->linkedTo + 1)),
                       ! locked);
        }
        m.addSeparator();
        m.addItem (kMenuRemove, TRANS ("Remove this part"));
        return m;
    }

    /**
     * Do what the part menu's item `id` says (0, a dismissed menu, does nothing).
     * @param id the item.
     */
    void choosePartMenuItem (int id)
    {
        const auto i = index_;
        const auto* p = proc_.structure_.at (i);
        if (p == nullptr || id == 0) return;
        switch (id)
        {
            case kMenuNewTake:   proc_.newPartTake (i, false); break;
            case kMenuGroupTake: proc_.newPartTake (i, true); break;

            case kMenuSameNotes: proc_.setPartSameNotes (i, ! p->sameNotes); break;
            case kMenuUnlink:    proc_.setPartLink (i, -1); break;
            case kMenuRemove:
                if (onDelete) onDelete (i); // the editor rebuilds the rows: nothing of this row after
                return;
            default: {
                const auto list = dp::takesOf (*p);
                const int k = id - kMenuTakeBase;
                if (k < 0 || k >= (int) list.size()) return;
                proc_.choosePartTake (i, list[(std::size_t) k].take);
                break;
            }
        }
        if (onLinkChanged) onLinkChanged (i); // the rows show the new state
    }

    std::function<void (std::size_t)> onDelete;
    std::function<void (std::size_t, int)> onMove;
    std::function<void (std::size_t)> onSelectPart;
    std::function<void (std::size_t)> onPercussion; // its PERC dot clicked: the tabs edit its percussion
    std::function<void (std::size_t)> onLockChanged;
    std::function<void (std::size_t)> onKindChanged;
    std::function<void (std::size_t)> onLinkChanged;

    /**
     * A link group's letter: A for the first group, B for the next...
     * @param group the group number (SongStructure::linkGroups).
     * @return its letter.
     */
    static juce::String groupLetter (int group)
    { return juce::String::charToString ((juce::juce_wchar) ('A' + group % 26)); }

    /**
     * A part's colour: its link group's own colour when the user picked one, else its kind's tint.
     * @param proc the processor.
     * @param theme the theme in effect.
     * @param index the part.
     * @return the colour, and whether the user picked it.
     */
    static std::pair<juce::Colour, bool> tintOf (const DrumPersonaProcessor& proc, const dp::ThemeDef& theme,
                                                 std::size_t index)
    {
        const auto* p = proc.structure_.at (index);
        if (p == nullptr) return { dp::theme::toColour (theme.sectionRgba (dp::SectionKind::Generic)), false };
        const dp::Part* head = p;
        for (int hops = 0; hops < 64 && head->linkedTo >= 0; ++hops)
        {
            const auto* up = proc.structure_.at ((std::size_t) head->linkedTo);
            if (! up) break;
            head = up;
        }
        if (! head->colorOverride.empty())
            if (auto c = dp::parseHexRgba (head->colorOverride))
                return { juce::Colour ((*c)[0], (*c)[1], (*c)[2], (*c)[3]), true };
        return { dp::theme::toColour (theme.sectionRgba (p->kind)), false };
    }

    void paint (juce::Graphics& g) override
    {
        const auto theme = proc_.currentTheme();
        if (proc_.structure_.at (index_) != nullptr)
        {
            const auto [tint, explicitColour] = tintOf (proc_, theme, index_);
            // A user-chosen group colour shows at (near) full strength -- it was
            // picked deliberately. The automatic per-section tint stays subtle so
            // it never fights the controls.
            g.setColour (tint.withAlpha (explicitColour ? 0.85f : 0.22f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }
        if (playing_)
        {
            g.setColour (dp::theme::toColour (theme.accentRgba()).withAlpha (0.30f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }
        if (selected_)
        {
            // Stroke INSIDE the bounds (inset by half the line width) so the
            // 2px border adds no height and never shifts the other rows.
            auto b = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (dp::theme::toColour (theme.accentRgba()));
            g.drawRoundedRectangle (b, 4.0f, 2.0f);
        }
        // Each stepper's value sits in the block between its two buttons.
        const bool locked = ! barsVal_.isEnabled();
        for (const auto* v : { &barsVal_, &repsVal_ })
        {
            const auto box = v->getBounds().toFloat();
            g.setColour (dp::theme::toColour (theme.panelBgRgba()).withMultipliedAlpha (locked ? 0.5f : 1.0f));
            g.fillRect (box);
            g.setColour (findColour (juce::ComboBox::outlineColourId).withMultipliedAlpha (locked ? 0.5f : 1.0f));
            g.drawLine (box.getX(), box.getY() + 0.5f, box.getRight(), box.getY() + 0.5f);
            g.drawLine (box.getX(), box.getBottom() - 0.5f, box.getRight(), box.getBottom() - 0.5f);
        }
        g.setColour (dp::theme::toColour (theme.widgetHoveredRgba()));
        g.setFont (12.0f);
        g.drawText (juce::String ((int) index_ + 1) + ".", columns (getLocalBounds()).number,
                    juce::Justification::centred);
    }

    void resized() override
    {
        const auto c = columns (getLocalBounds());
        kindBox_.setBounds (c.kind);
        const auto stepper = [] (juce::Rectangle<int> r, juce::Button& minus, juce::Slider& val, juce::Button& plus) {
            minus.setBounds (r.removeFromLeft (26));
            plus.setBounds (r.removeFromRight (26));
            val.setBounds (r);
        };
        stepper (c.bars, barsMinus_, barsVal_, barsPlus_);
        stepper (c.reps, repsMinus_, repsVal_, repsPlus_);
        linkBox_.setBounds (c.link);
        percDot_.setBounds (c.perc.withSizeKeepingCentre (22, 22));
        lockBtn_.setBounds (c.lock);
        menuBtn_.setBounds (c.menu);
        auto order = c.order;
        downBtn_.setBounds (order.removeFromRight (24));
        order.removeFromRight (2);
        upBtn_.setBounds (order.removeFromRight (24));
    }

private:
    /**
     * A padlock drawn in the theme's text colour (closed = locked).
     * @param closed whether the shackle is shut.
     * @return the drawable.
     */
    std::unique_ptr<juce::Drawable> padlock (bool closed) const
    {
        juce::Path body;
        body.addRoundedRectangle (2.0f, 5.5f, 8.0f, 5.5f, 1.0f);
        juce::Path shackle;
        shackle.startNewSubPath (3.8f, 5.5f);
        shackle.lineTo (3.8f, 4.0f);
        shackle.addCentredArc (6.0f, 4.0f, 2.2f, 2.2f, 0.0f, -juce::MathConstants<float>::halfPi,
                               closed ? juce::MathConstants<float>::halfPi : 0.6f);
        if (closed) shackle.lineTo (8.2f, 5.5f);
        auto group = std::make_unique<juce::DrawableComposite>();
        const auto ink = dp::theme::toColour (proc_.currentTheme().textRgba());
        auto b = std::make_unique<juce::DrawablePath>();
        b->setPath (body);
        if (closed)
            b->setFill (ink);
        else
        {
            b->setFill (juce::Colours::transparentBlack);
            b->setStrokeFill (ink);
            b->setStrokeType (juce::PathStrokeType (1.2f));
        }
        auto s = std::make_unique<juce::DrawablePath>();
        s->setPath (shackle);
        s->setFill (juce::Colours::transparentBlack);
        s->setStrokeFill (ink);
        s->setStrokeType (juce::PathStrokeType (1.3f));
        group->addAndMakeVisible (b.release());
        group->addAndMakeVisible (s.release());
        group->setBoundingBox (juce::Rectangle<float> (0.0f, 0.0f, 12.0f, 12.0f));
        return group;
    }

    /** Fill the link box: "none" (or "A (lead)" for a group's first part), then the parts it may follow. */
    void buildLinkBox()
    {
        linkBox_.clear (juce::dontSendNotification);
        const auto& s = proc_.structure_;
        const auto* p = s.at (index_);
        if (p == nullptr) return;
        const auto groups = s.linkGroups();
        const int own = groups[index_];
        const bool lead = own >= 0 && s.groupHead (index_) == index_;
        linkBox_.addItem (lead ? TRANS ("%1 (lead)").replace ("%1", groupLetter (own)) : TRANS ("none"),
                          (int) index_ + 1);
        for (const auto j : s.linkTargets (index_))
        {
            juce::String text = TRANS ("with") + " " + juce::String ((int) j + 1);
            if (groups[j] >= 0) text = groupLetter (groups[j]) + juce::String::fromUTF8 (" \xE2\x80\x94 ") + text;
            if (p->sameNotes && p->linkedTo == (int) j) text << ", " << TRANS ("same notes");
            linkBox_.addItem (text, (int) j + 1);
        }
        linkBox_.setSelectedId ((p->linkedTo >= 0 ? p->linkedTo : (int) index_) + 1, juce::dontSendNotification);
        linkBox_.setTooltip (TRANS ("Link this part to an earlier part of the same kind: they share every setting")
                             + (own >= 0 ? "\n"
                                        + TRANS ("Group %1: every part showing %1 plays the same settings")
                                              .replace ("%1", groupLetter (own))
                                         : juce::String()));
    }

    void refreshValues()
    {
        if (const auto* p = proc_.structure_.at (index_))
        {
            // The column header names the unit: the value is the bare number.
            barsVal_.setValue (p->bars, juce::dontSendNotification);
            repsVal_.setValue (p->reps, juce::dontSendNotification);
        }
    }

    DrumPersonaProcessor& proc_;
    std::size_t index_;
    bool playing_{ false };
    bool selected_{ false };
    juce::ComboBox kindBox_;
    juce::ComboBox linkBox_;
    ValueSlider barsVal_, repsVal_; // text box only (see setupStepper)
    juce::TextButton barsMinus_, barsPlus_, repsMinus_, repsPlus_, menuBtn_;
    juce::TextButton upBtn_, downBtn_;
    juce::DrawableButton lockBtn_{ "lock", juce::DrawableButton::ImageOnButtonBackground };

    /** The PERC dot: full while the percussion plays in the part, hollow while it rests; shown with two layers. */
    struct PercDot : juce::Button, private juce::Timer
    {
        PercDot (DrumPersonaProcessor& p, std::size_t i) : juce::Button ("perc"), proc (p), index (i)
        { startTimerHz (4); }
        bool plays() const
        {
            const auto* h = proc.structure_.at (proc.structure_.groupHead (index));
            return h == nullptr || h->percussion.plays;
        }
        void timerCallback() override // the dock changes it: follow
        {
            const bool shown = proc.hasLayer (DrumPersonaProcessor::LayerId::Percussion);
            if (isVisible() != shown) setVisible (shown);
            if (plays() != drawn) repaint();
        }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            drawn = plays();
            const auto c = dp::theme::toColour (proc.currentTheme().percussionAccentRgba());
            const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (11.0f, 11.0f);
            g.setColour (over ? c.brighter (0.3f) : c);
            if (drawn)
                g.fillEllipse (r);
            else
                g.drawEllipse (r.reduced (0.5f), 1.2f);
        }
        DrumPersonaProcessor& proc;
        std::size_t index;
        bool drawn{ true };
    };
    PercDot percDot_{ proc_, index_ };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartRow)
};
