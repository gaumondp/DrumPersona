// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The Song wizard: pick a song shape (an example or one of yours), add, move or remove parts,
// pick the song's style and drummer, then create the song. Every drag has a keyboard and a
// menu equivalent. Nothing changes in the project before Create the song.

#include "GroupedPicker.h"
#include "Localisation.h"
#include "PartRow.h"
#include "PluginProcessor.h"
#include "Theme.h"
#include "ValueSlider.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <array>
#include <vector>

class SongWizardPanel : public juce::Component, public juce::DragAndDropContainer
{
public:
    static constexpr int kWidth = 820, kHeight = 780; // fits a 13-inch laptop screen
    /** The palette, in its order: the kinds with their keyboard letter (0: none). */
    static constexpr std::pair<dp::SectionKind, char> kPalette[] = {
        { dp::SectionKind::Intro, 'I' },   { dp::SectionKind::Verse, 'V' },    { dp::SectionKind::PreChorus, 'P' },
        { dp::SectionKind::Chorus, 'C' },  { dp::SectionKind::Bridge, 'B' },   { dp::SectionKind::Outro, 'O' },
        { dp::SectionKind::Breakdown, 0 }, { dp::SectionKind::Interlude, 0 },  { dp::SectionKind::Transition, 'T' },
        { dp::SectionKind::StopTime, 0 },  { dp::SectionKind::DrumSolo, 'S' }, { dp::SectionKind::Generic, 0 },
    };
    // The shape menu's own items, past the shapes (item k + 1 = shapeIds_[k]).
    static constexpr int kFromSong = 10000, kClear = 10001, kLastUsedBase = 20000;

    /**
     * @param proc the processor (the shapes, the song, the pickers' lists).
     * @param done called when the panel closes: true when the song was created.
     */
    SongWizardPanel (DrumPersonaProcessor& proc, std::function<void (bool)> done)
        : proc_ (proc), done_ (std::move (done))
    {
        setWantsKeyboardFocus (true);
        title_.setText (TRANS ("Song wizard"), juce::dontSendNotification);
        title_.setFont (dp::theme::font (16.0f, juce::Font::bold));
        for (auto* l : { &title_, &startL_, &scaleL_, &styleL_, &drummerL_, &partsL_, &paletteL_, &linksL_, &replaceL_,
                         &hint_, &totals_, &scaleEnd_ })
            addAndMakeVisible (*l);
        startL_.setText (TRANS ("Start from"), juce::dontSendNotification);
        scaleL_.setText (TRANS ("The song, to scale"), juce::dontSendNotification);
        styleL_.setText (TRANS ("Style of the song"), juce::dontSendNotification);
        drummerL_.setText (TRANS ("Drummer of the song"), juce::dontSendNotification);
        partsL_.setText (TRANS ("The parts"), juce::dontSendNotification);
        partsL_.setTooltip (TRANS ("Drag a part to move it, or select it and use the arrow keys"));
        paletteL_.setText (TRANS ("Add a part (click, its letter, or drag it between two parts)"),
                           juce::dontSendNotification);
        linksL_.setText (TRANS ("Parts of the same kind"), juce::dontSendNotification);
        hint_.setText (TRANS ("With the keyboard: the arrows move the selected part, + and - change its bars, Delete "
                              "removes it. Right-click a part to move or remove it. Nothing changes in the song until "
                              "Create the song."),
                       juce::dontSendNotification);
        for (auto* l : { &startL_, &scaleL_, &styleL_, &drummerL_, &partsL_, &paletteL_, &linksL_, &replaceL_, &hint_,
                         &totals_, &scaleEnd_ })
            l->setFont (dp::theme::font (11.0f));
        hint_.setMinimumHorizontalScale (1.0f);
        scaleEnd_.setJustificationType (juce::Justification::centredRight);

        shapeBox_.setComponentID ("wizard.shape");
        shapeBox_.setTooltip (TRANS ("The song shape to start from: the last one you used, yours, the examples"));
        shapeBox_.onChange = [this] {
            pickedShapeItem (shapeBox_.getSelectedId());
        };
        addAndMakeVisible (shapeBox_);
        saveBtn_.setButtonText (TRANS ("Save as a shape") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        saveBtn_.setTooltip (TRANS ("Keep these parts, the style and the drummer as a shape of your own"));
        saveBtn_.onClick = [this] {
            askSaveAs();
        };
        starBtn_.setComponentID ("wizard.star");
        starBtn_.setTooltip (TRANS ("Star this shape: it comes first in its group"));
        starBtn_.onClick = [this] {
            toggleStar();
        };
        moreBtn_.setComponentID ("wizard.more");
        moreBtn_.setButtonText (juce::String::fromUTF8 ("\xE2\x8B\xAF"));
        moreBtn_.setTooltip (TRANS ("Rename or delete this shape of yours"));
        moreBtn_.onClick = [this] {
            showMoreMenu();
        };
        for (auto* b : { &saveBtn_, &starBtn_, &moreBtn_ }) addAndMakeVisible (*b);

        styleBox_.setComponentID ("wizard.style");
        drummerBox_.setComponentID ("wizard.drummer");
        dp::ui::fillGroupedPicker (styleBox_, styleIds_, DrumPersonaProcessor::styleGroups(), proc_.loadedStyle,
                                   &DrumPersonaProcessor::styleLabel);
        dp::ui::fillGroupedPicker (drummerBox_, drummerIds_, DrumPersonaProcessor::personaGroups(),
                                   proc_.drums().loadedPersona, &DrumPersonaProcessor::personaLabel);
        styleBox_.setTooltip (TRANS ("Every part plays this style (a part's own is set on the main screen)"));
        drummerBox_.setTooltip (TRANS ("Every part plays this drummer (a part's own is set on the main screen)"));
        styleBox_.onChange = [this] {
            changed();
        }; // its meter gives the duration
        addAndMakeVisible (styleBox_);
        addAndMakeVisible (drummerBox_);

        addAndMakeVisible (song_);

        // The Selected part row: its kind, its bars and its repeats, typed or stepped.
        selBarsL_.setText (TRANS ("Bars"), juce::dontSendNotification);
        selRepsL_.setText (TRANS ("Repeats"), juce::dontSendNotification);
        selL_.setTooltip (TRANS ("Click a part above to set its kind, bars and repeats here"));
        for (auto* l : { &selL_, &selBarsL_, &selRepsL_ })
        {
            l->setFont (dp::theme::font (11.0f));
            addAndMakeVisible (*l);
        }
        selBarsL_.setJustificationType (juce::Justification::centredRight);
        selRepsL_.setJustificationType (juce::Justification::centredRight);
        selKind_.setComponentID ("wizard.sel.kind");
        for (int i = 0; i < dp::kNumSectionKinds; ++i)
            selKind_.addItem (PartRow::kindLabel ((dp::SectionKind) i), i + 1);
        selKind_.setTooltip (TRANS ("The selected part's kind: bars you left as the old kind set them take the new "
                                    "kind's"));
        selKind_.onChange = [this] {
            setKind (selected_, (dp::SectionKind) (selKind_.getSelectedId() - 1));
        };
        addAndMakeVisible (selKind_);
        setupStepper (selBars_, selBarsMinus_, selBarsPlus_, "wizard.sel.bars", dp::kShapeMaxBars, TRANS ("bars"));
        setupStepper (selReps_, selRepsMinus_, selRepsPlus_, "wizard.sel.reps", dp::kShapeMaxReps, TRANS ("repeats"));
        selBars_.onValueChange = [this] {
            if (selected_ >= 0) setLength (selected_, (int) selBars_.getValue(), parts_[(std::size_t) selected_].reps);
        };
        selReps_.onValueChange = [this] {
            if (selected_ >= 0) setLength (selected_, parts_[(std::size_t) selected_].bars, (int) selReps_.getValue());
        };

        for (const auto& [kind, letter] : kPalette)
        {
            auto chip = std::make_unique<Chip> (*this, kind, letter);
            addAndMakeVisible (*chip);
            chips_.push_back (std::move (chip));
        }

        // The two choices are round radios (one of each group); what each does is in its tooltip.
        const auto radio = [this] (std::size_t k, const juce::String& text, int group, const juce::String& id,
                                   const juce::String& tip) {
            auto& b = *radios()[k];
            b.setButtonText (text);
            b.setRadioGroupId (group);
            b.setComponentID (id);
            b.getProperties().set ("dpRadio", true);
            b.setTooltip (tip);
            b.onClick = [this] {
                changed();
            };
            addAndMakeVisible (b);
        };
        radio (0, TRANS ("Same settings"), 1, "wizard.links.settings",
               TRANS ("They share every setting; each plays its own notes"));
        radio (1, TRANS ("Same notes"), 1, "wizard.links.notes",
               TRANS ("Same settings, and the first one's notes too"));
        radio (2, TRANS ("Independent"), 1, "wizard.links.none", TRANS ("Each part has its own settings"));
        // Their text, with the count, is set by changed().
        radio (3, {}, 2, "wizard.replace", TRANS ("These parts replace the song's; one Undo brings them back"));
        radio (4, {}, 2, "wizard.append", TRANS ("The song's parts stay; these come after them"));
        replaceL_.setComponentID ("wizard.project");
        using L = DrumPersonaProcessor::NewPartLink;
        const auto link = proc_.newPartLink();
        (link == L::SameNotes         ? sameNotesBtn_
             : link == L::Independent ? independentBtn_
                                      : sameSettingsBtn_)
            .setToggleState (true, juce::dontSendNotification);
        replaceBtn_.setToggleState (true, juce::dontSendNotification);

        cancelBtn_.setButtonText (TRANS ("Cancel"));
        cancelBtn_.onClick = [this] {
            close (false);
        };
        createBtn_.setComponentID ("wizard.create");
        createBtn_.setButtonText (TRANS ("Create the song"));
        createBtn_.onClick = [this] {
            create();
        };
        for (auto* b : { &cancelBtn_, &createBtn_ }) addAndMakeVisible (*b);

        rebuildShapeMenu();
        // The shape used last, else the song as it is.
        const auto last = juce::String (DrumPersonaProcessor::shapePicks().lastUsed);
        if (last.isNotEmpty() && DrumPersonaProcessor::loadShape (last))
            pickShape (last);
        else
            startFromSong();
        setSize (kWidth, kHeight);
    }

    // ---- What the wizard holds (also what the tests read) ----
    /** @return the parts, in order. */
    const std::vector<dp::ShapePart>& parts() const { return parts_; }
    /** @return the shape picked last in the menu (empty: the song, or none). */
    juce::String pickedShape() const { return picked_; }
    /** @return the selected part, or -1. */
    int selected() const { return selected_; }
    /** @return the summary under the parts: their count, bars and duration. */
    juce::String totalsText() const { return totals_.getText(); }

    // ---- Edits (the palette, the keyboard, the drags and the part menu all come here) ----
    /** Start from shape `id`: its parts, and its style and drummer when it names them. */
    void pickShape (const juce::String& id)
    {
        const auto s = DrumPersonaProcessor::loadShape (id);
        if (! s) return;
        picked_ = id;
        parts_ = s->parts;
        if (! s->style.empty()) selectIn (styleBox_, styleIds_, juce::String (s->style));
        if (! s->drummer.empty()) selectIn (drummerBox_, drummerIds_, juce::String (s->drummer));
        selected_ = parts_.empty() ? -1 : (int) parts_.size() - 1;
        showPicked();
        changed();
    }
    /** Start from the song as it is (its parts, its style and drummer). */
    void startFromSong()
    {
        picked_.clear();
        parts_ = dp::shapeOf (proc_.structure_).parts;
        selectIn (styleBox_, styleIds_, proc_.loadedStyle);
        selectIn (drummerBox_, drummerIds_, proc_.drums().loadedPersona);
        selected_ = parts_.empty() ? -1 : (int) parts_.size() - 1;
        showPicked();
        changed();
    }
    /** Remove every part. */
    void clearParts()
    {
        parts_.clear();
        selected_ = -1;
        changed();
    }
    /**
     * Insert a part of `kind` at `index` (the end when out of range), with the kind's length.
     * @param kind the kind.
     * @param index where.
     */
    void insertKind (dp::SectionKind kind, int index)
    {
        if ((int) parts_.size() >= dp::kShapeMaxParts) return;
        index = juce::jlimit (0, (int) parts_.size(), index < 0 ? (int) parts_.size() : index);
        parts_.insert (parts_.begin() + index, { kind, dp::kindDefaults (kind).bars, 1 });
        selected_ = index;
        changed();
    }
    /** Add a part of `kind` at the end. */
    void addKind (dp::SectionKind kind) { insertKind (kind, (int) parts_.size()); }
    /**
     * Move part `from` to place `to` (the place in the list before the move; `size` = the end).
     * @param from the part.
     * @param to its new place.
     */
    void movePart (int from, int to)
    {
        if (from < 0 || from >= (int) parts_.size()) return;
        to = juce::jlimit (0, (int) parts_.size(), to);
        const auto p = parts_[(std::size_t) from];
        parts_.erase (parts_.begin() + from);
        if (to > from) --to;
        parts_.insert (parts_.begin() + to, p);
        selected_ = to;
        changed();
    }
    /** Remove part `i`. */
    void removePart (int i)
    {
        if (i < 0 || i >= (int) parts_.size()) return;
        parts_.erase (parts_.begin() + i);
        selected_ = parts_.empty() ? -1 : juce::jmin (i, (int) parts_.size() - 1);
        changed();
    }
    /** Part `i`'s bars and repeats (each held in range). */
    void setLength (int i, int bars, int reps)
    {
        if (i < 0 || i >= (int) parts_.size()) return;
        parts_[(std::size_t) i].bars = (std::uint16_t) juce::jlimit (1, dp::kShapeMaxBars, bars);
        parts_[(std::size_t) i].reps = (std::uint16_t) juce::jlimit (1, dp::kShapeMaxReps, reps);
        changed();
    }
    /** Select part `i` (-1: none). */
    void select (int i)
    {
        selected_ = juce::jlimit (-1, (int) parts_.size() - 1, i);
        showSelected();
        song_.repaint();
        if (isShowing()) grabKeyboardFocus(); // the arrows then move it
    }
    /** Save the parts, the style and the drummer as a shape of yours named `name`. @return its id. */
    juce::String saveAs (const juce::String& name)
    {
        dp::SongShape s;
        s.name = name.trim().toStdString();
        s.parts = parts_;
        s.style = idIn (styleBox_, styleIds_).toStdString();
        s.drummer = idIn (drummerBox_, drummerIds_).toStdString();
        auto id = DrumPersonaProcessor::saveShape (s); // not const: returned by move
        if (id.isEmpty()) return {};
        rebuildShapeMenu();
        picked_ = id;
        showPicked();
        return id;
    }
    /** Star (or unstar) the picked shape. */
    void toggleStar()
    {
        if (picked_.isEmpty()) return;
        auto picks = DrumPersonaProcessor::shapePicks();
        const auto id = picked_.toStdString();
        const auto it = std::find (picks.starred.begin(), picks.starred.end(), id);
        if (it == picks.starred.end())
            picks.starred.push_back (id);
        else
            picks.starred.erase (it);
        DrumPersonaProcessor::setShapePicks (picks);
        rebuildShapeMenu();
        showPicked();
    }
    /** Create the song: the parts, the style and the drummer, as the choices say. */
    void create()
    {
        DrumPersonaProcessor::WizardChoice c;
        c.shape.parts = parts_;
        c.shape.id = picked_.toStdString();
        c.style = idIn (styleBox_, styleIds_);
        c.drummer = idIn (drummerBox_, drummerIds_);
        c.replace = replaceBtn_.getToggleState();
        c.links = sameNotesBtn_.getToggleState() ? dp::ShapeLinks::SameNotes
            : independentBtn_.getToggleState()   ? dp::ShapeLinks::Independent
                                                 : dp::ShapeLinks::SameSettings;
        proc_.applyWizard (c);
        close (true);
    }
    /** The part menu's items. */
    static constexpr int kMenuEarlier = 1, kMenuLater = 2, kMenuRemove = 3;
    /** The part menu of part `i` (right-click): move, remove. Its kind and length are in the Selected part row. */
    juce::PopupMenu partMenu (int i) const
    {
        juce::PopupMenu m;
        const int n = (int) parts_.size();
        if (i < 0 || i >= n) return m;
        m.addItem (kMenuEarlier, TRANS ("Move earlier"), i > 0);
        m.addItem (kMenuLater, TRANS ("Move later"), i + 1 < n);
        m.addSeparator();
        m.addItem (kMenuRemove, TRANS ("Remove this part"));
        return m;
    }
    /** Do part menu item `item` on part `i`. */
    void choosePartMenuItem (int i, int item)
    {
        if (i < 0 || i >= (int) parts_.size()) return;
        switch (item)
        {
            case kMenuEarlier: movePart (i, i - 1); break;
            case kMenuLater:   movePart (i, i + 2); break;
            case kMenuRemove:  removePart (i); break;
            default:           break;
        }
    }
    /**
     * Part `i` becomes a `kind`. Its bars take the new kind's only when they were the old kind's
     * (the bars you set stay), as on the main screen.
     * @param i the part.
     * @param kind its new kind.
     */
    void setKind (int i, dp::SectionKind kind)
    {
        if (i < 0 || i >= (int) parts_.size()) return;
        auto& p = parts_[(std::size_t) i];
        if (p.kind == kind) return;
        if (p.bars == dp::kindDefaults (p.kind).bars) p.bars = (std::uint16_t) dp::kindDefaults (kind).bars;
        p.kind = kind;
        changed();
    }
    /** The tooltip of part `i`: what it is, where it falls, when. */
    juce::String partTip (int i) const
    {
        if (i < 0 || i >= (int) parts_.size()) return {};
        const auto& p = parts_[(std::size_t) i];
        int start = 0;
        for (int k = 0; k < i; ++k) start += parts_[(std::size_t) k].bars * parts_[(std::size_t) k].reps;
        const int len = p.bars * p.reps;
        auto tip = PartRow::kindLabel (p.kind) + juce::String::fromUTF8 (" \xE2\x80\x94 ")
            + TRANS ("part %1 of %2")
                  .replace ("%1", juce::String (i + 1))
                  .replace ("%2", juce::String ((int) parts_.size()));
        tip << "\n"
            << TRANS ("Bars %1 to %2 (%3 bars), at %4")
                   .replace ("%1", juce::String (start + 1))
                   .replace ("%2", juce::String (start + len))
                   .replace ("%3", juce::String (len))
                   .replace ("%4", clock (secondsFor (start)));
        tip << "\n" << TRANS ("Drag to move; Delete removes; right-click for more");
        return tip;
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const auto c = (char) juce::CharacterFunctions::toUpperCase (key.getTextCharacter());
        for (const auto& [kind, letter] : kPalette)
            if (letter != 0 && c == letter)
            {
                addKind (kind);
                return true;
            }
        const int s = selected_;
        if (key == juce::KeyPress::leftKey && s > 0)
            movePart (s, s - 1);
        else if (key == juce::KeyPress::rightKey && s >= 0 && s + 1 < (int) parts_.size())
            movePart (s, s + 2);
        else if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
            removePart (s >= 0 ? s : (int) parts_.size() - 1);
        else if ((c == '+' || c == '=') && s >= 0)
            setLength (s, parts_[(std::size_t) s].bars + 1, parts_[(std::size_t) s].reps);
        else if (c == '-' && s >= 0)
            setLength (s, parts_[(std::size_t) s].bars - 1, parts_[(std::size_t) s].reps);
        else
            return false;
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        const auto theme = proc_.currentTheme();
        g.fillAll (dp::theme::toColour (theme.panelBgRgba()));
        // The song to scale: each part as wide as its bars.
        const int total = juce::jmax (1, totalBars());
        auto bar = stripArea_.toFloat();
        g.setColour (dp::theme::toColour (theme.windowBgRgba()));
        g.fillRoundedRectangle (bar, 3.0f);
        float x = bar.getX();
        for (const auto& p : parts_)
        {
            const float w = bar.getWidth() * (float) (p.bars * p.reps) / (float) total;
            g.setColour (dp::theme::toColour (theme.sectionRgba (p.kind)));
            g.fillRoundedRectangle (
                juce::Rectangle<float> (x, bar.getY(), juce::jmax (1.0f, w - 2.0f), bar.getHeight()), 2.0f);
            x += w;
        }
    }

    void resized() override
    {
        // Room between the sections (kGap), a little between a heading and its control (kHead).
        constexpr int kGap = 20, kHead = 4;
        auto r = getLocalBounds().reduced (24, 20);
        title_.setBounds (r.removeFromTop (22));
        r.removeFromTop (kGap - 2);
        startL_.setBounds (r.removeFromTop (16));
        r.removeFromTop (kHead);
        {
            auto row = r.removeFromTop (30);
            moreBtn_.setBounds (row.removeFromRight (40));
            row.removeFromRight (6);
            starBtn_.setBounds (row.removeFromRight (40));
            row.removeFromRight (6);
            // As wide as its words in this language (and the margins drawButtonText leaves), at least 140.
            const auto font = getLookAndFeel().getTextButtonFont (saveBtn_, row.getHeight());
            const int words = (int) std::ceil (juce::GlyphArrangement::getStringWidth (font, saveBtn_.getButtonText()));
            saveBtn_.setBounds (
                row.removeFromRight (juce::jmax (140, words + 2 * juce::roundToInt (font.getHeight()) + 8)));
            row.removeFromRight (8);
            shapeBox_.setBounds (row);
        }
        r.removeFromTop (kGap);
        scaleL_.setBounds (r.removeFromTop (16));
        r.removeFromTop (kHead);
        stripArea_ = r.removeFromTop (12);
        scaleEnd_.setBounds (r.removeFromTop (16));
        r.removeFromTop (kGap);
        {
            auto labels = r.removeFromTop (16);
            r.removeFromTop (kHead);
            auto row = r.removeFromTop (30);
            const int half = (row.getWidth() - 16) / 2;
            styleL_.setBounds (labels.removeFromLeft (half));
            labels.removeFromLeft (16);
            drummerL_.setBounds (labels);
            styleBox_.setBounds (row.removeFromLeft (half));
            row.removeFromLeft (16);
            drummerBox_.setBounds (row);
        }
        r.removeFromTop (kGap);
        partsL_.setBounds (r.removeFromTop (16));
        r.removeFromTop (kHead);
        song_.setBounds (r.removeFromTop (song_.heightFor (r.getWidth())));
        r.removeFromTop (16);
        {
            auto row = r.removeFromTop (28);
            selL_.setBounds (row.removeFromLeft (170));
            selKind_.setBounds (row.removeFromLeft (190));
            const auto stepper = [&row] (juce::Label& l, juce::Button& minus, juce::Slider& v, juce::Button& plus) {
                l.setBounds (row.removeFromLeft (80));
                row.removeFromLeft (6);
                minus.setBounds (row.removeFromLeft (28));
                v.setBounds (row.removeFromLeft (48));
                plus.setBounds (row.removeFromLeft (28));
            };
            stepper (selBarsL_, selBarsMinus_, selBars_, selBarsPlus_);
            stepper (selRepsL_, selRepsMinus_, selReps_, selRepsPlus_);
        }
        r.removeFromTop (kGap);
        paletteL_.setBounds (r.removeFromTop (16));
        r.removeFromTop (kHead);
        {
            auto grid = r.removeFromTop (2 * 34 + 4);
            const int cols = 6, w = (grid.getWidth() - (cols - 1) * 4) / cols;
            for (std::size_t k = 0; k < chips_.size(); ++k)
                chips_[k]->setBounds (grid.getX() + (int) (k % cols) * (w + 4), grid.getY() + (int) (k / cols) * 38, w,
                                      34);
        }
        r.removeFromTop (12);
        hint_.setBounds (r.removeFromTop (30));
        r.removeFromTop (kGap);
        {
            auto labels = r.removeFromTop (16);
            r.removeFromTop (kHead);
            auto area = r.removeFromTop (3 * kRadioH);
            const int half = (area.getWidth() - 16) / 2;
            linksL_.setBounds (labels.removeFromLeft (half));
            labels.removeFromLeft (16);
            replaceL_.setBounds (labels);
            auto left = area.removeFromLeft (half);
            area.removeFromLeft (16);
            const auto place = [this] (std::size_t k, juce::Rectangle<int>& col) {
                radios()[k]->setBounds (col.removeFromTop (kRadioH));
            };
            for (std::size_t k : { 0u, 1u, 2u }) place (k, left);
            for (std::size_t k : { 3u, 4u }) place (k, area);
        }
        r.removeFromTop (kGap);
        auto bottom = r.removeFromTop (32);
        createBtn_.setBounds (bottom.removeFromRight (150));
        bottom.removeFromRight (8);
        cancelBtn_.setBounds (bottom.removeFromRight (90));
        totals_.setBounds (bottom);
    }

private:
    /** A part of the song: a block, selected by a click, dragged to move, right-click for its menu. */
    struct Block : juce::Component, juce::SettableTooltipClient
    {
        Block (SongWizardPanel& w, int i) : wiz (w), index (i) {}
        SongWizardPanel& wiz;
        int index;
        void paint (juce::Graphics& g) override
        {
            const auto theme = wiz.proc_.currentTheme();
            const auto& p = wiz.parts_[(std::size_t) index];
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            const auto tint = dp::theme::toColour (theme.sectionRgba (p.kind));
            g.setColour (tint);
            g.fillRoundedRectangle (r, 4.0f);
            if (wiz.selected_ == index)
            {
                g.setColour (dp::theme::toColour (theme.accentRgba()));
                g.drawRoundedRectangle (r, 4.0f, 2.0f);
            }
            g.setColour (dp::theme::readableOn (tint));
            const auto inner = getLocalBounds().reduced (6, 3);
            g.setFont (dp::theme::font (9.0f));
            g.drawText (juce::String (index + 1), inner.withHeight (12), juce::Justification::topRight);
            // The kind and the bars: two lines (16 + 14 px) in the block's middle.
            auto t = inner.withSizeKeepingCentre (inner.getWidth(), 30);
            g.setFont (dp::theme::font (12.0f, juce::Font::bold));
            g.drawText (PartRow::kindLabel (p.kind), t.removeFromTop (16), juce::Justification::centredLeft, true);
            g.setFont (dp::theme::font (11.0f));
            g.drawText (p.reps > 1
                            ? juce::String (p.bars) + juce::String::fromUTF8 (" \xC3\x97 ") + juce::String (p.reps)
                            : juce::String (p.bars),
                        t, juce::Justification::centredLeft);
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            wiz.select (index);
            if (e.mods.isPopupMenu())
            {
                juce::Component::SafePointer<SongWizardPanel> self (&wiz);
                const int i = index;
                dp::theme::showMenu (wiz.partMenu (i), wiz, juce::PopupMenu::Options().withTargetComponent (this),
                                     [self, i] (int r) {
                                         if (self != nullptr) self->choosePartMenuItem (i, r);
                                     });
            }
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 6) return;
            wiz.startDragging ("part:" + juce::String (index), this);
        }
    };

    /** The song's parts as blocks, in rows; a drop lands between the two blocks nearest it. */
    struct SongArea : juce::Component, juce::DragAndDropTarget
    {
        explicit SongArea (SongWizardPanel& w) : wiz (w) {}
        SongWizardPanel& wiz;
        std::vector<std::unique_ptr<Block>> blocks;
        int dropAt = -1; // where a drag would land, drawn as a line
        // kPad: the same room around the blocks on every side of the area.
        static constexpr int kCols = 8, kRowH = 40, kGap = 4, kPad = 6;

        int heightFor (int) const
        {
            const int rows = juce::jmax (1, ((int) wiz.parts_.size() + kCols - 1) / kCols);
            return rows * kRowH + (rows - 1) * kGap + 2 * kPad;
        }
        juce::Rectangle<int> cell (int i) const
        {
            const int w = (getWidth() - 2 * kPad - (kCols - 1) * kGap) / kCols;
            return { kPad + (i % kCols) * (w + kGap), kPad + (i / kCols) * (kRowH + kGap), w, kRowH };
        }
        /** The place a drop at `pos` lands: before the block it is over (its left half), else after. */
        int placeAt (juce::Point<int> pos) const
        {
            const int n = (int) wiz.parts_.size();
            for (int i = 0; i < n; ++i)
            {
                const auto c = cell (i);
                if (pos.y >= c.getY() && pos.y < c.getBottom() + kGap && pos.x < c.getRight() + kGap)
                    return pos.x < c.getCentreX() ? i : i + 1;
            }
            return n;
        }
        void rebuild()
        {
            blocks.clear();
            for (int i = 0; i < (int) wiz.parts_.size(); ++i)
            {
                auto b = std::make_unique<Block> (wiz, i);
                b->setComponentID ("wizard.part." + juce::String (i));
                b->setTooltip (wiz.partTip (i));
                addAndMakeVisible (*b);
                blocks.push_back (std::move (b));
            }
            resized();
            repaint();
        }
        void resized() override
        {
            for (int i = 0; i < (int) blocks.size(); ++i) blocks[(std::size_t) i]->setBounds (cell (i));
        }
        void paint (juce::Graphics& g) override
        {
            const auto theme = wiz.proc_.currentTheme();
            g.setColour (dp::theme::toColour (theme.windowBgRgba()));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
            if (wiz.parts_.empty())
            {
                g.setColour (dp::theme::toColour (theme.textRgba()).withAlpha (0.6f));
                g.setFont (dp::theme::font (12.0f));
                g.drawText (TRANS ("No part yet: add one from the palette below"), getLocalBounds(),
                            juce::Justification::centred);
            }
        }
        void paintOverChildren (juce::Graphics& g) override
        {
            if (dropAt < 0) return;
            const int n = (int) wiz.parts_.size();
            const auto c = cell (juce::jmin (dropAt, juce::jmax (0, n - 1)));
            const int x = dropAt < n ? c.getX() - kGap / 2 - 1 : c.getRight() + kGap / 2 - 1;
            g.setColour (dp::theme::toColour (wiz.proc_.currentTheme().accentRgba()));
            g.fillRect (x, c.getY(), 3, c.getHeight());
        }
        bool isInterestedInDragSource (const SourceDetails& d) override
        {
            const auto s = d.description.toString();
            return s.startsWith ("part:") || s.startsWith ("kind:");
        }
        void itemDragMove (const SourceDetails& d) override
        {
            dropAt = placeAt (d.localPosition);
            repaint();
        }
        void itemDragExit (const SourceDetails&) override
        {
            dropAt = -1;
            repaint();
        }
        void itemDropped (const SourceDetails& d) override
        {
            const auto s = d.description.toString();
            const int at = placeAt (d.localPosition);
            dropAt = -1;
            if (s.startsWith ("part:"))
                wiz.movePart (s.fromFirstOccurrenceOf (":", false, false).getIntValue(), at);
            else
                wiz.insertKind ((dp::SectionKind) s.fromFirstOccurrenceOf (":", false, false).getIntValue(), at);
        }
    };

    /** A kind in the palette: a click adds it at the end, a drag drops it where you want. */
    struct Chip : juce::Component, juce::SettableTooltipClient
    {
        Chip (SongWizardPanel& w, dp::SectionKind k, char l) : wiz (w), kind (k), letter (l)
        {
            setComponentID ("wizard.kind." + juce::String ((int) k));
            setTooltip (TRANS ("Add a %1 at the end").replace ("%1", PartRow::kindLabel (k)));
        }
        SongWizardPanel& wiz;
        dp::SectionKind kind;
        char letter;
        bool dragged = false;
        void paint (juce::Graphics& g) override
        {
            const auto theme = wiz.proc_.currentTheme();
            const auto tint = dp::theme::toColour (theme.sectionRgba (kind));
            g.setColour (tint);
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f);
            g.setColour (dp::theme::readableOn (tint));
            auto r = getLocalBounds().reduced (2);
            g.setFont (dp::theme::font (12.0f, juce::Font::bold));
            g.drawText (PartRow::kindLabel (kind), r.removeFromTop (r.getHeight() / 2 + 2),
                        juce::Justification::centredBottom);
            const auto d = dp::kindDefaults (kind);
            juce::String note =
                letter != 0 ? juce::String::charToString (letter) + juce::String::fromUTF8 (" \xC2\xB7 ") : "";
            note << (d.bars == 1 ? TRANS ("1 bar") : TRANS ("%1 bars").replace ("%1", juce::String (d.bars)));
            if (d.halfTime)
                note << ", " << TRANS ("half time");
            else if (d.powerOffset < 0.0f)
                note << ", " << TRANS ("softer");
            g.setFont (dp::theme::font (10.0f));
            g.drawText (note, r, juce::Justification::centredTop);
        }
        void mouseDown (const juce::MouseEvent&) override { dragged = false; }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragged || e.getDistanceFromDragStart() < 6) return;
            dragged = true;
            wiz.startDragging ("kind:" + juce::String ((int) kind), this);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! dragged && ! e.mods.isPopupMenu()) wiz.addKind (kind);
        }
    };

    /** Something changed: the blocks, the strip, the totals, the label over Replace. */
    void changed()
    {
        song_.rebuild();
        const int bars = totalBars();
        scaleEnd_.setText (TRANS ("bar %1, about %2 at %3 BPM")
                               .replace ("%1", juce::String (bars))
                               .replace ("%2", clock (secondsFor (bars)))
                               .replace ("%3", juce::String (juce::roundToInt (proc_.lastTempo()))),
                           juce::dontSendNotification);
        totals_.setText (TRANS ("%1 parts, %2 bars, about %3")
                             .replace ("%1", juce::String ((int) parts_.size()))
                             .replace ("%2", juce::String (bars))
                             .replace ("%3", clock (secondsFor (bars))),
                         juce::dontSendNotification);
        int locked = 0;
        for (const auto& p : proc_.structure_.parts()) locked += p.locked ? 1 : 0;
        // The project's song as it is (the wizard's parts are not in it before Create the song),
        // and how many parts each choice leaves.
        const int inProject = (int) proc_.structure_.size();
        auto now = TRANS ("The song in the project: %1 parts").replace ("%1", juce::String (inProject));
        if (locked > 0)
            now << ", " << TRANS ("%1 of them locked (Undo brings them back)").replace ("%1", juce::String (locked));
        replaceL_.setText (now, juce::dontSendNotification);
        replaceBtn_.setButtonText (TRANS ("Replace them: %1 parts").replace ("%1", juce::String ((int) parts_.size())));
        appendBtn_.setButtonText (
            TRANS ("Add at the end: %1 parts").replace ("%1", juce::String (inProject + (int) parts_.size())));
        createBtn_.setEnabled (! parts_.empty() || replaceBtn_.getToggleState());
        showSelected();
        resized();
        repaint();
    }

    /** The Selected part row shows the selected part, greyed when there is none. */
    void showSelected()
    {
        const bool any = selected_ >= 0 && selected_ < (int) parts_.size();
        for (auto* c : std::initializer_list<juce::Component*>{ &selKind_, &selBars_, &selBarsMinus_, &selBarsPlus_,
                                                                &selReps_, &selRepsMinus_, &selRepsPlus_ })
            c->setEnabled (any);
        if (! any)
        {
            selL_.setText (TRANS ("Selected part: none"), juce::dontSendNotification);
            selKind_.setSelectedId (0, juce::dontSendNotification);
            return;
        }
        const auto& p = parts_[(std::size_t) selected_];
        selL_.setText (TRANS ("Selected part: %1").replace ("%1", juce::String (selected_ + 1)),
                       juce::dontSendNotification);
        selKind_.setSelectedId ((int) p.kind + 1, juce::dontSendNotification);
        selBars_.setValue (p.bars, juce::dontSendNotification);
        selReps_.setValue (p.reps, juce::dontSendNotification);
    }

    /**
     * A number box between - and + (as a part row's on the main screen).
     * @param v the number box.
     * @param minus its - button.
     * @param plus its + button.
     * @param id the box's component id.
     * @param max its largest value.
     * @param what what it counts, for the tooltips.
     */
    void setupStepper (juce::Slider& v, juce::TextButton& minus, juce::TextButton& plus, const juce::String& id,
                       int max, const juce::String& what)
    {
        const auto theme = proc_.currentTheme();
        v.setComponentID (id);
        v.setSliderStyle (juce::Slider::LinearBar); // its text box fills it: a number box
        v.setRange (1.0, max, 1.0);
        v.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
        v.setSliderSnapsToMousePosition (false);
        v.setNumDecimalPlacesToDisplay (0);
        v.setColour (juce::Slider::textBoxTextColourId, dp::theme::toColour (theme.textRgba()));
        v.setColour (juce::Slider::trackColourId, juce::Colours::transparentBlack);
        v.setColour (juce::Slider::textBoxBackgroundColourId, dp::theme::toColour (theme.widgetBgRgba()));
        v.setColour (juce::Slider::textBoxOutlineColourId, dp::theme::toColour (theme.widgetActiveRgba()));
        v.setTooltip (TRANS ("Type a number, or use - and +") + " (" + what + ")");
        minus.setButtonText (juce::String::fromUTF8 ("\xE2\x88\x92")); // a real minus sign
        plus.setButtonText ("+");
        minus.setConnectedEdges (juce::Button::ConnectedOnRight);
        plus.setConnectedEdges (juce::Button::ConnectedOnLeft);
        minus.setTooltip (TRANS ("Fewer") + " " + what);
        plus.setTooltip (TRANS ("More") + " " + what);
        minus.onClick = [&v] {
            v.setValue (v.getValue() - v.getInterval());
        }; // JUCE holds it in range
        plus.onClick = [&v] {
            v.setValue (v.getValue() + v.getInterval());
        };
        for (auto* c : std::initializer_list<juce::Component*>{ &v, &minus, &plus }) addAndMakeVisible (*c);
    }

    /** @return the parts' bars, repeats included. */
    int totalBars() const
    {
        int n = 0;
        for (const auto& p : parts_) n += p.bars * p.reps;
        return n;
    }
    /** Seconds from the song's start to bar `bars`, at the tempo and meter the host played last. */
    double secondsFor (int bars) const
    { return bars * proc_.lastQuartersPerBar (idIn (styleBox_, styleIds_)) * 60.0 / proc_.lastTempo(); }
    /** @return mm:ss. */
    static juce::String clock (double seconds)
    {
        const int s = juce::roundToInt (seconds);
        return juce::String (s / 60).paddedLeft ('0', 2) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    }

    /** The shape menu: Last used, yours, the examples (starred first in each), then the song itself and Clear. */
    void rebuildShapeMenu()
    {
        shapeBox_.clear (juce::dontSendNotification);
        shapeIds_ = DrumPersonaProcessor::shapeIds();
        const auto picks = DrumPersonaProcessor::shapePicks();
        const auto starred = [&picks] (const juce::String& id) {
            return std::find (picks.starred.begin(), picks.starred.end(), id.toStdString()) != picks.starred.end();
        };
        const auto label = [&] (const juce::String& id) {
            const auto s = DrumPersonaProcessor::loadShape (id);
            const auto name = s ? juce::String::fromUTF8 (s->name.c_str()) : id;
            return (starred (id) ? juce::String::fromUTF8 ("\xE2\x98\x85 ") : juce::String()) + name;
        };
        if (const auto last = juce::String (picks.lastUsed); last.isNotEmpty() && shapeIds_.contains (last))
        {
            shapeBox_.addSectionHeading (TRANS ("Last used"));
            shapeBox_.addItem (label (last), kLastUsedBase + shapeIds_.indexOf (last));
        }
        for (const bool examples : { false, true })
        {
            juce::StringArray group;
            for (const auto& id : shapeIds_)
                if (DrumPersonaProcessor::isShippedShape (id) == examples) group.add (id);
            if (group.isEmpty()) continue;
            shapeBox_.addSectionHeading (examples ? TRANS ("Examples") : TRANS ("Yours"));
            for (const bool star : { true, false })
                for (const auto& id : group)
                    if (starred (id) == star) shapeBox_.addItem (label (id), shapeIds_.indexOf (id) + 1);
        }
        shapeBox_.addSeparator();
        shapeBox_.addItem (TRANS ("Start from the current song"), kFromSong);
        shapeBox_.addItem (TRANS ("Clear the parts below"), kClear);
    }

    /** The shape menu's selection follows what the parts came from. */
    void showPicked()
    {
        const int k = shapeIds_.indexOf (picked_);
        if (k >= 0)
            shapeBox_.setSelectedId (k + 1, juce::dontSendNotification);
        else
            shapeBox_.setText (TRANS ("The current song"), juce::dontSendNotification);
        const bool mine = k >= 0 && ! DrumPersonaProcessor::isShippedShape (picked_);
        const auto picks = DrumPersonaProcessor::shapePicks();
        const bool star = k >= 0
            && std::find (picks.starred.begin(), picks.starred.end(), picked_.toStdString()) != picks.starred.end();
        starBtn_.setButtonText (juce::String::fromUTF8 (star ? "\xE2\x98\x85" : "\xE2\x98\x86"));
        starBtn_.setEnabled (k >= 0);
        moreBtn_.setEnabled (mine);
    }

    void pickedShapeItem (int id)
    {
        if (id == kFromSong)
            startFromSong();
        else if (id == kClear)
            clearParts();
        else if (id >= kLastUsedBase && id - kLastUsedBase < shapeIds_.size())
            pickShape (shapeIds_[id - kLastUsedBase]);
        else if (id > 0 && id <= shapeIds_.size())
            pickShape (shapeIds_[id - 1]);
        showPicked();
    }

    void askSaveAs()
    {
        auto* w = new juce::AlertWindow (TRANS ("Save as a shape"), TRANS ("A name for this shape:"),
                                         juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", "", TRANS ("Name"));
        w->addButton (TRANS ("Save"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->setLookAndFeel (&getLookAndFeel());
        juce::Component::SafePointer<SongWizardPanel> self (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([self, w] (int r) {
                                if (self != nullptr && r == 1) self->saveAs (w->getTextEditorContents ("name"));
                            }),
                            true);
    }

    void showMoreMenu()
    {
        if (picked_.isEmpty() || DrumPersonaProcessor::isShippedShape (picked_)) return;
        juce::PopupMenu m;
        m.addItem (1, TRANS ("Rename") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        m.addItem (2, TRANS ("Delete this shape"));
        juce::Component::SafePointer<SongWizardPanel> self (this);
        dp::theme::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (&moreBtn_), [self] (int r) {
            if (self == nullptr) return;
            if (r == 2 && DrumPersonaProcessor::deleteShape (self->picked_))
            {
                self->picked_.clear();
                self->rebuildShapeMenu();
                self->showPicked();
            }
            if (r == 1) self->askRename();
        });
    }

    void askRename()
    {
        const auto s = DrumPersonaProcessor::loadShape (picked_);
        if (! s) return;
        auto* w = new juce::AlertWindow (TRANS ("Rename the shape"), TRANS ("A new name:"),
                                         juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", juce::String::fromUTF8 (s->name.c_str()), TRANS ("Name"));
        w->addButton (TRANS ("Rename"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->setLookAndFeel (&getLookAndFeel());
        juce::Component::SafePointer<SongWizardPanel> self (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([self, w] (int r) {
                                if (self == nullptr || r != 1) return;
                                DrumPersonaProcessor::renameShape (self->picked_, w->getTextEditorContents ("name"));
                                self->rebuildShapeMenu();
                                self->showPicked();
                            }),
                            true);
    }

    /** Select asset `id` in a grouped picker (item k + 1 = ids[k]). */
    static void selectIn (juce::ComboBox& box, const juce::StringArray& ids, const juce::String& id)
    {
        if (const int k = ids.indexOf (id); k >= 0) box.setSelectedId (k + 1, juce::dontSendNotification);
    }
    /** @return the asset id a grouped picker shows. */
    static juce::String idIn (const juce::ComboBox& box, const juce::StringArray& ids)
    {
        const int k = box.getSelectedId() - 1;
        return k >= 0 && k < ids.size() ? ids[k] : juce::String();
    }

    void close (bool created)
    {
        if (done_) done_ (created);
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (created ? 1 : 0);
    }

    DrumPersonaProcessor& proc_;
    std::function<void (bool)> done_;
    std::vector<dp::ShapePart> parts_;
    juce::String picked_;
    int selected_ = -1;
    juce::StringArray shapeIds_, styleIds_, drummerIds_;
    juce::Label title_, startL_, scaleL_, scaleEnd_, styleL_, drummerL_, partsL_, paletteL_, linksL_, replaceL_, hint_,
        totals_;
    juce::ComboBox shapeBox_, styleBox_, drummerBox_;
    juce::TextButton saveBtn_, starBtn_, moreBtn_;
    juce::ToggleButton sameSettingsBtn_, sameNotesBtn_, independentBtn_, replaceBtn_, appendBtn_;
    /** @return the five radios: the three links, then Replace and Add at the end. */
    std::array<juce::ToggleButton*, 5> radios()
    { return { &sameSettingsBtn_, &sameNotesBtn_, &independentBtn_, &replaceBtn_, &appendBtn_ }; }
    static constexpr int kRadioH = 26; // a radio's line
    juce::TextButton cancelBtn_, createBtn_;
    juce::Rectangle<int> stripArea_;
    SongArea song_{ *this };
    juce::Label selL_, selBarsL_, selRepsL_;
    juce::ComboBox selKind_;
    ValueSlider selBars_, selReps_;
    juce::TextButton selBarsMinus_, selBarsPlus_, selRepsMinus_, selRepsPlus_;
    std::vector<std::unique_ptr<Chip>> chips_;
};
