// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "PluginProcessor.h"
#include "Readout.h"
#include "Theme.h"
#include "dp_model/drummer_edit.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include "ValueSlider.h"
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

// DrummerEditorPanel: create or edit a user ("Custom") drummer.
//
// Create mode: clone any drummer, rename, borrow persona elements, save as a NEW
// user asset (fresh short-uuid id). Edit mode: pick one of your Custom drummers,
// change its name/description, re-borrow elements over its current state, Save
// changes (keeps the id, overwrites the file) or Delete it (to the trash).
//
// The borrow section (one row per element type: keep / replace-with / add-from)
// is always visible -- borrowing elements from other drummers.
class DrummerEditorPanel : public juce::Component
{
public:
    enum class Mode
    {
        Create,
        Edit,
        FromMidi
    };

    // FromMidi mode: `measured` carries the Feel/GhostLayer measured from MIDI,
    // `midiMsg` is the help/limitations text shown at the top. Ignored otherwise.
    DrummerEditorPanel (DrumPersonaProcessor& proc, Mode mode, std::function<void (juce::String)> onSaved,
                        dp::PersonaDef measured = {}, juce::String midiMsg = {})
        : proc_ (proc), mode_ (mode), onSaved_ (std::move (onSaved)), measured_ (std::move (measured)),
          midiMsg_ (std::move (midiMsg))
    {
        txt_ = dp::theme::toColour (proc_.currentTheme().textRgba());
        const bool edit = mode_ == Mode::Edit;
        const bool fromMidi = mode_ == Mode::FromMidi;

        title_.setText (edit           ? "Edit custom drummer"
                            : fromMidi ? "New drummer from MIDI"
                                       : "New custom drummer",
                        juce::dontSendNotification);
        title_.setFont (dp::theme::font (18.0f, juce::Font::bold));
        title_.setColour (juce::Label::textColourId, txt_);
        addAndMakeVisible (title_);

        // Help / limitations banner (FromMidi only).
        if (fromMidi)
        {
            midiInfo_.setText (midiMsg_, juce::dontSendNotification);
            midiInfo_.setFont (dp::theme::font (11.0f));
            midiInfo_.setColour (juce::Label::textColourId, txt_.withAlpha (0.85f));
            midiInfo_.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (midiInfo_);

            // Extrapolated controls: density + shuffle, pre-filled from the
            // measurement, editable (they are estimates, not hard measurements).
            auto setupX = [this] (juce::Label& l, juce::Slider& s, const char* name, double v) {
                l.setText (juce::String (name) + "  (extrapolated)", juce::dontSendNotification);
                l.setFont (dp::theme::font (11.0f));
                l.setColour (juce::Label::textColourId, txt_.withAlpha (0.85f));
                addAndMakeVisible (l);
                s.setSliderStyle (juce::Slider::LinearHorizontal);
                s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
                s.setValue (v, juce::dontSendNotification);
                addAndMakeVisible (s);
            };
            densSlider_.setRange (0.5, 2.0, 0.01);
            shufSlider_.setRange (0.0, 1.0, 0.01);
            dp::ui::hundredsReadout (densSlider_, "%"); // 100% = the measured density
            dp::ui::hundredsReadout (shufSlider_);
            setupX (densLabel_, densSlider_, "Density", measured_.fillDefaults.densityScale);
            setupX (shufLabel_, shufSlider_, "Shuffle", measured_.fillDefaults.shuffle);
        }

        baseLabel_.setText (edit           ? "Drummer to edit"
                                : fromMidi ? "Base for fills/sections"
                                           : "Clone from",
                            juce::dontSendNotification);
        baseLabel_.setColour (juce::Label::textColourId, txt_);
        addAndMakeVisible (baseLabel_);
        // Create/FromMidi: clone from any drummer. Edit: only your Custom drummers.
        baseIds_ = edit ? DrumPersonaProcessor::customPersonaIds() : DrumPersonaProcessor::personaIds();
        for (int i = 0; i < baseIds_.size(); ++i)
            baseBox_.addItem (DrumPersonaProcessor::personaLabel (baseIds_[i]), i + 1);
        baseBox_.setSelectedId (1, juce::dontSendNotification);
        baseBox_.onChange = [this] {
            if (mode_ == Mode::Edit) loadTargetFields();
            rebuildBorrowRows();
            resizeToContent();
        };
        addAndMakeVisible (baseBox_);

        nameLabel_.setText ("Name", juce::dontSendNotification);
        nameLabel_.setColour (juce::Label::textColourId, txt_);
        addAndMakeVisible (nameLabel_);
        nameEd_.setTextToShowWhenEmpty ("My drummer", txt_.withAlpha (0.5f));
        if (fromMidi && ! measured_.displayName.empty())
            nameEd_.setText (juce::String (measured_.displayName), juce::dontSendNotification);
        addAndMakeVisible (nameEd_);

        descLabel_.setText ("Short description", juce::dontSendNotification);
        descLabel_.setColour (juce::Label::textColourId, txt_);
        addAndMakeVisible (descLabel_);
        descEd_.setTextToShowWhenEmpty ("shown after the name in the menu", txt_.withAlpha (0.5f));
        addAndMakeVisible (descEd_);

        borrowTitle_.setText ("Borrow habits from other drummers", juce::dontSendNotification);
        borrowTitle_.setFont (dp::theme::font (12.0f, juce::Font::bold));
        borrowTitle_.setColour (juce::Label::textColourId, txt_);
        addAndMakeVisible (borrowTitle_);

        status_.setColour (juce::Label::textColourId, txt_.withAlpha (0.8f));
        status_.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (status_);

        saveBtn_.setButtonText (edit ? "Save changes" : "Create drummer");
        saveBtn_.onClick = [this] {
            doSave();
        };
        addAndMakeVisible (saveBtn_);
        if (edit)
        {
            deleteBtn_.setButtonText ("Delete");
            deleteBtn_.onClick = [this] {
                doDelete();
            };
            addAndMakeVisible (deleteBtn_);
        }
        cancelBtn_.setButtonText ("Cancel");
        cancelBtn_.onClick = [this] {
            if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (0);
        };
        addAndMakeVisible (cancelBtn_);

        if (baseIds_.isEmpty())
            status_.setText ("No custom drummers yet.", juce::dontSendNotification);
        else if (edit)
            loadTargetFields();
        rebuildBorrowRows();
        resizeToContent();
    }

    void paint (juce::Graphics& g) override { g.fillAll (dp::theme::toColour (proc_.currentTheme().panelBgRgba())); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        title_.setBounds (r.removeFromTop (28));
        r.removeFromTop (8);
        if (mode_ == Mode::FromMidi)
        {
            midiInfo_.setBounds (r.removeFromTop (120));
            r.removeFromTop (6);
            auto d = r.removeFromTop (22);
            densLabel_.setBounds (d.removeFromLeft (150));
            densSlider_.setBounds (d);
            r.removeFromTop (4);
            auto s = r.removeFromTop (22);
            shufLabel_.setBounds (s.removeFromLeft (150));
            shufSlider_.setBounds (s);
            r.removeFromTop (8);
        }
        auto row = [&] (juce::Label& l, juce::Component& c) {
            auto line = r.removeFromTop (26);
            l.setBounds (line.removeFromLeft (120));
            c.setBounds (line);
            r.removeFromTop (8);
        };
        row (baseLabel_, baseBox_);
        row (nameLabel_, nameEd_);
        row (descLabel_, descEd_);
        borrowTitle_.setBounds (r.removeFromTop (22));
        r.removeFromTop (4);
        for (auto& br : borrowRows_)
        {
            auto line = r.removeFromTop (24);
            br->label.setBounds (line.removeFromLeft (120));
            br->box.setBounds (line);
            r.removeFromTop (4);
        }
        status_.setBounds (r.removeFromTop (22));
        auto btns = r.removeFromBottom (30);
        saveBtn_.setBounds (btns.removeFromRight (140));
        btns.removeFromRight (8);
        cancelBtn_.setBounds (btns.removeFromRight (90));
        if (mode_ == Mode::Edit)
        {
            btns.removeFromRight (8);
            deleteBtn_.setBounds (btns.removeFromRight (80));
        }
    }

private:
    struct BorrowRow
    {
        dp::ElementKind kind;
        juce::Label label;
        juce::ComboBox box;        // item 1 = keep; 2.. = donor index + 2
    };

    void resizeToContent()
    {
        const int base = 240;
        const int extra = (int) borrowRows_.size() * 28 + 8 + (mode_ == Mode::FromMidi ? 188 : 0);
        setSize (460, base + extra);
    }

    // Prefill name/desc from the Custom drummer currently chosen (Edit mode).
    void loadTargetFields()
    {
        const int bi = baseBox_.getSelectedId() - 1;
        if (bi < 0 || bi >= baseIds_.size()) return;
        if (auto p = DrumPersonaProcessor::loadPersonaDef (baseIds_[bi]))
        {
            nameEd_.setText (juce::String (p->displayName), juce::dontSendNotification);
            descEd_.setText (juce::String (p->menuDesc), juce::dontSendNotification);
        }
    }

    void rebuildBorrowRows()
    {
        for (auto& br : borrowRows_)
        {
            removeChildComponent (&br->label);
            removeChildComponent (&br->box);
        }
        borrowRows_.clear();

        const int bi = baseBox_.getSelectedId() - 1;
        if (bi < 0 || bi >= baseIds_.size()) return;
        auto base = DrumPersonaProcessor::loadPersonaDef (baseIds_[bi]);
        if (! base) return;

        // One row per element type: present types can be kept or replaced,
        // absent ones can be ADDED from a donor (reference persona-element borrow).
        // Donor list = all drummers except the base/target itself.
        donorIds_ = DrumPersonaProcessor::personaIds();
        std::set<dp::ElementKind> present;
        for (const auto& el : base->personality) present.insert (dp::elementKind (el.element));

        for (const auto& [kind, name] : dp::elementKindsInOrder())
        {
            const bool has = present.count (kind) > 0;
            auto br = std::make_unique<BorrowRow>();
            br->kind = kind;
            br->label.setText (juce::String (name) + (has ? "" : "  (none)"), juce::dontSendNotification);
            br->label.setColour (juce::Label::textColourId, has ? txt_ : txt_.withAlpha (0.6f));
            addAndMakeVisible (br->label);
            // In FromMidi mode, Feel and GhostLayer come from the MIDI analysis
            // (they overwrite the base at save), so "keep" means the measured
            // value, not the base's. Label it honestly for those two rows only.
            const bool midiDriven =
                mode_ == Mode::FromMidi && (kind == dp::ElementKind::Feel || kind == dp::ElementKind::GhostLayer);
            const juce::String keepLabel = midiDriven ? "keep (measured from MIDI)"
                : has                                 ? "keep current"
                                                      : "leave absent";
            br->box.addItem (keepLabel, 1);
            for (int i = 0; i < donorIds_.size(); ++i)
                if (donorIds_[i] != baseIds_[bi])
                    br->box.addItem ((has ? "replace with " : "add from ")
                                         + DrumPersonaProcessor::personaLabel (donorIds_[i]),
                                     i + 2);
            br->box.setSelectedId (1, juce::dontSendNotification);
            addAndMakeVisible (br->box);
            borrowRows_.push_back (std::move (br));
        }
    }

    void doSave()
    {
        const auto name = nameEd_.getText().trim();
        if (name.isEmpty())
        {
            status_.setText ("Please enter a name.", juce::dontSendNotification);
            return;
        }
        const int bi = baseBox_.getSelectedId() - 1;
        if (bi < 0 || bi >= baseIds_.size())
        {
            status_.setText ("Pick a drummer.", juce::dontSendNotification);
            return;
        }
        auto base = DrumPersonaProcessor::loadPersonaDef (baseIds_[bi]);
        if (! base)
        {
            status_.setText ("Could not load the drummer.", juce::dontSendNotification);
            return;
        }

        std::map<dp::ElementKind, dp::PersonaDef> borrowElements;
        for (auto& br : borrowRows_)
        {
            const int sel = br->box.getSelectedId() - 2; // 0-based donor index
            if (sel >= 0 && sel < donorIds_.size())
                if (auto donor = DrumPersonaProcessor::loadPersonaDef (donorIds_[sel]))
                    borrowElements[br->kind] = *donor;
        }

        auto made =
            dp::makeDrummer (*base, name.toStdString(), descEd_.getText().trim().toStdString(), {}, borrowElements);
        // Edit keeps the SAME id (overwrite the file); Create keeps the fresh uuid.
        if (mode_ == Mode::Edit) made.id = base->id;
        // FromMidi: replace the base's Feel / GhostLayer with the MEASURED ones
        // (the MIDI drives the feel; the base only supplies fills/sections).
        if (mode_ == Mode::FromMidi)
        {
            auto isMeasuredKind = [] (const dp::PersonaElement& e) {
                return std::holds_alternative<dp::FeelElement> (e) || std::holds_alternative<dp::GhostLayerElement> (e);
            };
            made.personality.erase (
                std::remove_if (made.personality.begin(), made.personality.end(),
                                [&] (const dp::Element& el) { return isMeasuredKind (el.element); }),
                made.personality.end());
            for (const auto& el : measured_.personality)
                if (isMeasuredKind (el.element)) made.personality.push_back (el);
            // Extrapolated controls (user may have tweaked them).
            made.fillDefaults.densityScale = (float) densSlider_.getValue();
            made.fillDefaults.shuffle = (float) shufSlider_.getValue();
        }
        if (! DrumPersonaProcessor::saveUserPersona (made))
        {
            status_.setText ("Save failed (no user folder, or unsafe id).", juce::dontSendNotification);
            return;
        }
        auto newId = juce::String (made.id);
        if (onSaved_) onSaved_ (newId);
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (1);
    }

    void doDelete()
    {
        const int bi = baseBox_.getSelectedId() - 1;
        if (bi < 0 || bi >= baseIds_.size()) return;
        const auto id = baseIds_[bi];
        juce::NativeMessageBox::showYesNoBox (juce::MessageBoxIconType::WarningIcon, "Delete custom drummer",
                                              "Delete \"" + DrumPersonaProcessor::personaLabel (id)
                                                  + "\"? This moves its file to the trash.",
                                              this, juce::ModalCallbackFunction::create ([this, id] (int res) {
                                                  if (res != 1) return;
                                                  if (DrumPersonaProcessor::trashUserPersona (id))
                                                  {
                                                      if (onSaved_)
                                                          onSaved_ ({}); // signal a library change (no selection)
                                                      if (auto* w = findParentComponentOfClass<juce::DialogWindow>())
                                                          w->exitModalState (1);
                                                  }
                                                  else
                                                      status_.setText ("Delete failed.", juce::dontSendNotification);
                                              }));
    }

    DrumPersonaProcessor& proc_;
    Mode mode_;
    std::function<void (juce::String)> onSaved_;
    dp::PersonaDef measured_;      // FromMidi: measured Feel/GhostLayer
    juce::String midiMsg_;         // FromMidi: help/limitations banner text
    juce::Label midiInfo_;
    juce::Label densLabel_, shufLabel_;     // FromMidi: extrapolated controls
    ValueSlider densSlider_, shufSlider_;
    juce::Colour txt_;
    juce::StringArray baseIds_;   // Create: all drummers; Edit: Custom only
    juce::StringArray donorIds_;  // borrow donors = all drummers
    juce::Label title_, baseLabel_, nameLabel_, descLabel_, status_;
    juce::ComboBox baseBox_;
    juce::TextEditor nameEd_, descEd_;
    juce::Label borrowTitle_;
    std::vector<std::unique_ptr<BorrowRow>> borrowRows_;
    juce::TextButton saveBtn_, deleteBtn_, cancelBtn_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrummerEditorPanel)
};
