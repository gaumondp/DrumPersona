// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The "Outputs" window (opened from the Mixer view): each layer's output layout and first output,
// Mix all to output 1, then one row per output in use with the pads it carries as chips, its volume
// and meter, its effects in short, Mute and Solo. A click on a row's number unfolds its effects; a
// chip dragged to another row (or right-clicked) moves its pad there.

#include "Localisation.h"
#include "PluginProcessor.h"
#include "Readout.h"
#include "Theme.h"
#include "ValueSlider.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

namespace dp::ui
{

class OutputsPanel : public juce::Component, public juce::DragAndDropContainer, private juce::Timer
{
public:
    using LayerId = DrumPersonaProcessor::LayerId;
    /** A pad's name as its layer's kit shows it. */
    using LabelOf = std::function<juce::String (LayerId, dp::Piece)>;

    /**
     * @param proc the processor.
     * @param labelOf a pad's name.
     */
    OutputsPanel (DrumPersonaProcessor& proc, LabelOf labelOf) : proc_ (proc), labelOf_ (std::move (labelOf))
    {
        for (std::size_t l = 0; l < boxes_.size(); ++l) setUpBox (boxes_[l], (LayerId) l);
        mixAll_.setComponentID ("outputs.mixAll");
        mixAll_.getProperties().set ("dpSwitch", true);
        mixAll_.setButtonText (TRANS ("Mix all to output 1"));
        mixAll_.setTooltip (TRANS ("Every output summed on output 1, the one every host plays; off: each output on "
                                   "its own plug-in output (turn them on and route them in the host)"));
        mixAll_.onClick = [this] {
            proc_.setMixAllToOne (mixAll_.getToggleState());
        };
        addAndMakeVisible (mixAll_);
        view_.setViewedComponent (&rowsHolder_, false);
        view_.setScrollBarsShown (true, false);
        addAndMakeVisible (view_);
        free_.panel = this;
        rowsHolder_.addAndMakeVisible (free_);
        rebuild();
        startTimerHz (30);
        setSize (980, 600);
    }

    ~OutputsPanel() override { stopTimer(); }

    /** Called after a change the mixer's cards show (a pad's output). */
    std::function<void()> onChanged;

    /** Read every layer's layout again and lay the rows out (a project load, a kit change). */
    void rebuild()
    {
        ++rebuilds_;
        signature_ = signature();
        for (std::size_t l = 0; l < boxes_.size(); ++l) loadBox (boxes_[l], (LayerId) l);
        mixAll_.setToggleState (proc_.mixAllToOne(), juce::dontSendNotification);
        rows_.clear();
        for (int o = 0; o < dp::kNumOutputs; ++o)
            if (used (o))
            {
                rows_.push_back (std::make_unique<OutputRow> (*this, o));
                rowsHolder_.addAndMakeVisible (*rows_.back());
                rowsHolder_.addChildComponent (rows_.back()->detail);
            }
        juce::StringArray freeOnes;
        for (int o = 0; o < dp::kNumOutputs; ++o)
            if (! used (o)) freeOnes.add (juce::String (o + 1));
        free_.setText (freeOnes.isEmpty()
                           ? TRANS ("No free output")
                           : dp::plug::fillIn (TRANS ("+ %1 free outputs (%2): drop a pad here, or click to add one"),
                                               { juce::String (freeOnes.size()), freeOnes.joinIntoString (", ") }),
                       juce::dontSendNotification);
        layoutRows();
        if (onChanged) onChanged();
    }

    /** @return how many times the rows were rebuilt (tests: none while nothing changes). */
    int rebuilds() const noexcept { return rebuilds_; }

    /** @return the row of an output, or nullptr when no pad plays there (tests). */
    juce::Component* rowFor (int output)
    {
        for (auto& r : rows_)
            if (r->output == output) return r.get();
        return nullptr;
    }

    /**
     * Move a pad to an output (what a drop or Move to output does).
     * @param layer its layer.
     * @param piece the pad.
     * @param output 0-based; below the layer's first output it is held there.
     */
    void movePad (LayerId layer, dp::Piece piece, int output)
    {
        const int number = juce::jmax (1, output + 1 - proc_.firstOutput (layer) + 1);
        proc_.editLayout (layer, [piece, number] (dp::OutputLayoutDef& l) { dp::setPadOutput (l, piece, number); });
        rebuild();
    }

    /** A menu of the free outputs; the one picked gets its own settings in a layout (a row). */
    void showAddMenu (juce::Component& target)
    {
        juce::PopupMenu m;
        for (int o = 0; o < dp::kNumOutputs; ++o)
            if (! used (o) && proc_.firstOutput (ownerOf (o)) <= o + 1)
                m.addItem (o + 1, dp::plug::fillIn (TRANS ("Add output %1"), { juce::String (o + 1) }));
        juce::Component::SafePointer<OutputsPanel> self (this);
        dp::theme::showMenu (m, target, juce::PopupMenu::Options().withTargetComponent (&target), [self] (int item) {
            if (self != nullptr && item > 0) self->addOutput (item - 1);
        });
    }

    /** Give an output its own settings in its layer's layout, so it shows as a row (no pad yet). */
    void addOutput (int o)
    {
        editOutput (o, [] (dp::LayoutOutput&) {});
        rebuild();
    }

    /** @return whether the output's line can go: its layout names it and no shared room returns there. */
    bool removable (int o) const
    {
        const auto owner = ownerOf (o);
        const auto& l = proc_.layerLayout (owner);
        const int first = proc_.firstOutput (owner);
        return dp::layoutOutput (l, o + 2 - first) != nullptr
            && ! (l.shared && dp::absoluteOutput (l.shared->output, first) == o);
    }

    /** Drop an output's line from its layout (its row goes when no pad plays there). */
    void removeOutput (int o)
    {
        const auto owner = ownerOf (o);
        const int number = o + 2 - proc_.firstOutput (owner);
        proc_.editLayout (owner, [number] (dp::OutputLayoutDef& l) {
            l.outputs.erase (std::remove_if (l.outputs.begin(), l.outputs.end(),
                                             [number] (const dp::LayoutOutput& x) { return x.number == number; }),
                             l.outputs.end());
        });
        rebuild();
    }

    /** @return the first output no pad plays on from the layer's first, or -1. */
    int firstFree (LayerId layer)
    {
        for (int o = proc_.firstOutput (layer) - 1; o < dp::kNumOutputs; ++o)
            if (! used (o)) return o;
        return -1;
    }

    void paint (juce::Graphics& g) override { g.fillAll (dp::theme::toColour (proc_.currentTheme().panelBgRgba())); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        // Mix all to output 1 on its own line, then the two layers side by side, well apart.
        mixAll_.setBounds (r.removeFromTop (24).withWidth (260));
        r.removeFromTop (8);
        auto top = r.removeFromTop (kBoxH);
        const int boxW = (top.getWidth() - kLayersGap) / 2;
        for (auto& b : boxes_)
        {
            auto a = top.removeFromLeft (boxW);
            top.removeFromLeft (kLayersGap);
            b.area = a;
            b.title.setBounds (a.removeFromTop (18));
            auto pick = a.removeFromTop (40);
            auto firstArea = pick.removeFromRight (80);
            b.firstWord.setBounds (firstArea.removeFromTop (16));
            b.first.setBounds (firstArea.reduced (0, 1));
            pick.removeFromRight (6);
            b.layoutWord.setBounds (pick.removeFromTop (16).withTrimmedRight (90));
            b.modified.setBounds (b.layoutWord.getBounds().withX (b.layoutWord.getRight()).withWidth (90));
            b.layout.setBounds (pick.reduced (0, 1));
            a.removeFromTop (4);
            auto btns = a.removeFromTop (24);
            for (auto* btn : { &b.save, &b.saveAs, &b.revert, &b.del })
            {
                btn->setBounds (btns.removeFromLeft (btn->getBestWidthForHeight (24)));
                btns.removeFromLeft (4);
            }
            // The layout's shared room: on, its type and the output it returns on; then its size and level.
            a.removeFromTop (6);
            auto room = a.removeFromTop (24);
            b.sharedOn.setBounds (room.removeFromLeft (
                juce::GlyphArrangement::getStringWidthInt (dp::theme::font (13.0f), b.sharedOn.getButtonText())
                + 44)); // its switch and its words
            room.removeFromLeft (6);
            b.sharedOut.setBounds (room.removeFromRight (90).reduced (0, 1));
            room.removeFromRight (6);
            b.sharedType.setBounds (room.removeFromLeft (juce::jmin (100, room.getWidth())).reduced (0, 1));
            a.removeFromTop (2);
            auto dials = a.removeFromTop (24);
            const int half = (dials.getWidth() - 12) / 2;
            for (auto [word, slider] :
                 { std::pair{ &b.sharedSizeWord, &b.sharedSize }, std::pair{ &b.sharedLevelWord, &b.sharedLevel } })
            {
                auto c = dials.removeFromLeft (half);
                dials.removeFromLeft (12);
                word->setBounds (c.removeFromLeft (44));
                slider->setBounds (c);
            }
        }
        r.removeFromTop (8);
        view_.setBounds (r);
        layoutRows();
    }

private:
    static constexpr int kLayersGap = 100; // between the drums' box and the percussion's
    static constexpr int kBoxH = 156, kGap = 12, kRowH = 30, kDetailH = 54, kChipH = 18;

    struct LayerBox
    {
        juce::Rectangle<int> area;
        juce::Label title, layoutWord, firstWord, modified;
        juce::ComboBox layout, first;
        juce::TextButton save, saveAs, revert, del;
        juce::ToggleButton sharedOn;
        juce::ComboBox sharedType, sharedOut;
        juce::Slider sharedSize, sharedLevel;
        juce::Label sharedSizeWord, sharedLevelWord;
        juce::StringArray ids; // the layout menu's, item id = index + 2 (1: every pad on output 1)
    };

    // --- The pads as chips: dragged to another row, or right-clicked ---------------------------
    class Chip : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Chip (OutputsPanel& panel, LayerId ofLayer, dp::Piece pad)
            : layer (ofLayer), piece (pad), panel_ (panel), text_ (panel.labelOf_ (ofLayer, pad))
        {
            setComponentID ("outputs.chip." + juce::String ((int) layer) + "." + juce::String ((int) piece));
            setTitle (text_);
            setTooltip (TRANS ("Drag it to another output, or right-click it"));
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }

        /** @return its width for its name. */
        int bestWidth() const
        { return juce::GlyphArrangement::getStringWidthInt (dp::theme::font (11.0f), text_) + 12; }

        void paint (juce::Graphics& g) override
        {
            const auto& t = panel_.proc_.currentTheme();
            const auto accent =
                dp::theme::toColour (layer == LayerId::Percussion ? t.percussionAccentRgba() : t.accentRgba());
            g.setColour (accent.withAlpha (0.35f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), (float) getHeight() * 0.5f);
            g.setColour (dp::theme::toColour (t.textRgba()));
            g.setFont (dp::theme::font (11.0f));
            g.drawText (text_, getLocalBounds().reduced (6, 0), juce::Justification::centred, true);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) showMenu();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 4) return;
            panel_.startDragging (
                juce::String ("dp-pad:") + juce::String ((int) layer) + ":" + juce::String ((int) piece), this);
        }

        const LayerId layer;
        const dp::Piece piece;

    private:
        void showMenu()
        {
            juce::PopupMenu to;
            const int current = panel_.proc_.padRoute (layer, piece).output;
            for (int o = panel_.proc_.firstOutput (layer) - 1; o < dp::kNumOutputs; ++o)
                to.addItem (o + 1, TRANS ("Out") + " " + juce::String (o + 1), true, o == current);
            juce::PopupMenu m;
            m.addSectionHeader (text_);
            m.addSubMenu (TRANS ("Move to output"), to);
            juce::Component::SafePointer<OutputsPanel> panel (&panel_);
            const auto l = layer;
            const auto p = piece;
            dp::theme::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this),
                                 [panel, l, p] (int item) {
                                     if (panel != nullptr && item > 0) panel->movePad (l, p, item - 1);
                                 });
        }

        OutputsPanel& panel_;
        juce::String text_;
    };

    /** @return the layer and pad a drag carries, or nullopt when it is not one of our chips. */
    static std::optional<std::pair<LayerId, dp::Piece>> padOf (const juce::var& description)
    {
        const auto s = description.toString();
        if (! s.startsWith ("dp-pad:")) return std::nullopt;
        const auto parts = juce::StringArray::fromTokens (s.fromFirstOccurrenceOf (":", false, false), ":", "");
        if (parts.size() != 2) return std::nullopt;
        const int l = parts[0].getIntValue(), p = parts[1].getIntValue();
        if (l < 0 || l > 1 || p < 0 || p >= dp::kNumPieces) return std::nullopt;
        return std::pair{ (LayerId) l, (dp::Piece) p };
    }

    // --- An output's effects, unfolded under its row ------------------------------------------
    class Detail : public juce::Component
    {
    public:
        explicit Detail (OutputsPanel& panel, int output) : panel_ (panel), output_ (output)
        {
            const auto id = "outputs." + juce::String (output + 1) + ".";
            const std::pair<ValueSlider*, const char*> sliders[] = { { &compressor_, "compressor" },
                                                                     { &size_, "size" },
                                                                     { &level_, "level" },
                                                                     { &send_, "send" },
                                                                     { &room_, "room" } };
            for (auto [s, name] : sliders)
            {
                s->setComponentID (id + name);
                s->setSliderStyle (juce::Slider::LinearHorizontal);
                s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 18);
                s->setRange (0.0, 1.0, 0.01);
                hundredsReadout (*s);
                addAndMakeVisible (s);
            }
            compressor_.onValueChange = [this] {
                edit ([v = (float) compressor_.getValue()] (dp::LayoutOutput& o) { o.compressor = v; });
            };
            size_.onValueChange = [this] {
                edit ([v = (float) size_.getValue()] (dp::LayoutOutput& o) { o.reverbSize = v; });
            };
            level_.onValueChange = [this] {
                edit ([v = (float) level_.getValue()] (dp::LayoutOutput& o) { o.reverbLevel = v; });
            };
            send_.onValueChange = [this] {
                if (! loading_) panel_.setPadsSend (output_, (float) send_.getValue());
            };
            room_.onValueChange = [this] {
                edit ([v = (float) room_.getValue()] (dp::LayoutOutput& o) { o.room = v; });
            };
            type_.setComponentID (id + "type");
            type_.addItem (TRANS ("Plate"), 1);
            type_.addItem (TRANS ("Room"), 2);
            type_.addItem (TRANS ("Hall"), 3);
            type_.addItem (TRANS ("Gated"), 4);
            type_.onChange = [this] {
                edit ([v = type_.getSelectedId() - 1] (dp::LayoutOutput& o) { o.reverbType = (dp::LayoutReverb) v; });
            };
            addAndMakeVisible (type_);
            midi_.setComponentID (id + "midi");
            midi_.addItem (TRANS ("The layer's"), 1);
            for (int c = 1; c <= 16; ++c) midi_.addItem (juce::String (c), c + 1);
            midi_.onChange = [this] {
                edit ([v = midi_.getSelectedId() - 1] (dp::LayoutOutput& o) { o.midiChannel = v; });
            };
            addAndMakeVisible (midi_);
            const std::pair<juce::Label*, juce::String> words[] = {
                { &words_[0], TRANS ("Compressor") },  { &words_[1], TRANS ("Reverb type") },
                { &words_[2], TRANS ("Reverb size") }, { &words_[3], TRANS ("Reverb level") },
                { &words_[4], TRANS ("Pads' send") },  { &words_[5], TRANS ("Shared room") },
                { &words_[6], TRANS ("MIDI channel") }
            };
            for (auto [w, text] : words)
            {
                w->setText (text, juce::dontSendNotification);
                w->setFont (dp::theme::font (11.0f));
                addAndMakeVisible (w);
            }
            room_.setTooltip (TRANS ("How much of each pad's shared send on this output reaches the shared room"));
            send_.setTooltip (TRANS ("How much of each pad on this output goes to its reverb (each card's Rev); "
                                     "at 0 the reverb stays silent"));
            midi_.setTooltip (TRANS ("The MIDI channel of the pads on this output; the layer's: its own channel"));
            load();
        }

        /** Show the output's settings (no change is sent back). */
        void load()
        {
            loading_ = true;
            const auto o = panel_.settingsOf (output_);
            compressor_.setValue (o.compressor, juce::dontSendNotification);
            type_.setSelectedId ((int) o.reverbType + 1, juce::dontSendNotification);
            size_.setValue (o.reverbSize, juce::dontSendNotification);
            level_.setValue (o.reverbLevel, juce::dontSendNotification);
            room_.setValue (o.room, juce::dontSendNotification);
            send_.setValue (panel_.padsSend (output_), juce::dontSendNotification);
            midi_.setSelectedId (o.midiChannel + 1, juce::dontSendNotification);
            loading_ = false;
        }

        void paint (juce::Graphics& g) override
        {
            const auto& t = panel_.proc_.currentTheme();
            const auto b = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (dp::theme::toColour (t.windowBgRgba()));
            g.fillRect (b);
            g.setColour (dp::theme::toColour (panel_.accentOf (output_)));
            juce::Path p; // the border, with no top: the row above draws the seam
            p.startNewSubPath (b.getX(), b.getY());
            p.lineTo (b.getX(), b.getBottom());
            p.lineTo (b.getRight(), b.getBottom());
            p.lineTo (b.getRight(), b.getY());
            g.strokePath (p, juce::PathStrokeType (1.0f));
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (10, 4);
            const int w = (r.getWidth() - 6 * kGap) / 7;
            juce::Component* controls[] = { &compressor_, &type_, &size_, &level_, &send_, &room_, &midi_ };
            for (std::size_t i = 0; i < 7; ++i)
            {
                auto c = r.removeFromLeft (w);
                r.removeFromLeft (kGap);
                words_[i].setBounds (c.removeFromTop (16));
                controls[i]->setBounds (c.removeFromTop (24).reduced (0, 1));
            }
        }

    private:
        void edit (const std::function<void (dp::LayoutOutput&)>& change)
        {
            if (loading_) return;
            panel_.editOutput (output_, change);
        }

        OutputsPanel& panel_;
        const int output_;
        bool loading_{ false };
        ValueSlider compressor_, size_, level_, send_, room_;
        juce::ComboBox type_, midi_;
        std::array<juce::Label, 7> words_;
    };

    // --- One output in use ---------------------------------------------------------------------
    class OutputRow : public juce::Component, public juce::DragAndDropTarget
    {
    public:
        OutputRow (OutputsPanel& panel, int o) : output (o), detail (panel, o), panel_ (panel)
        {
            const auto id = "outputs." + juce::String (o + 1);
            setComponentID (id);
            fold_.setComponentID (id + ".fold");
            fold_.onClick = [this] {
                open_ = ! open_;
                panel_.layoutRows();
            };
            addAndMakeVisible (fold_);
            name_.setComponentID (id + ".name");
            name_.setEditable (false, true, false);
            name_.setTooltip (TRANS ("The output's name; double-click to change it"));
            name_.onTextChange = [this] {
                const auto text = name_.getText().trim().substring (0, 40).toStdString();
                panel_.editOutput (output, [text] (dp::LayoutOutput& out) { out.name = text; });
            };
            addAndMakeVisible (name_);
            volume_.setComponentID (id + ".volume");
            volume_.setSliderStyle (juce::Slider::LinearHorizontal);
            volume_.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            volume_.setRange (dp::synth::kMinMasterDb, dp::synth::kMaxMasterDb, 0.1);
            volume_.setDoubleClickReturnValue (true, 0.0);
            volume_.textFromValueFunction = [] (double db) {
                return juce::String (db, 1) + " dB";
            };
            volume_.setPopupDisplayEnabled (true, true, nullptr);
            volume_.setTooltip (TRANS ("The output's volume; double-click for 0 dB"));
            volume_.onValueChange = [this] {
                panel_.editOutput (output,
                                   [v = (float) volume_.getValue()] (dp::LayoutOutput& out) { out.volumeDb = v; });
            };
            addAndMakeVisible (volume_);
            for (auto* l : { &comp_, &reverb_, &room_, &midi_ })
            {
                l->setFont (dp::theme::font (10.0f));
                l->setJustificationType (juce::Justification::centred);
                l->setInterceptsMouseClicks (false, false);
                addAndMakeVisible (l);
            }
            mute_.setComponentID (id + ".mute");
            solo_.setComponentID (id + ".solo");
            mute_.setButtonText ("M");
            solo_.setButtonText ("S");
            mute_.setTooltip (TRANS ("Silence this output, to listen to the others (not saved)"));
            solo_.setTooltip (TRANS ("Hear only the soloed outputs (not saved)"));
            for (auto* b : { &mute_, &solo_ })
            {
                b->setClickingTogglesState (true);
                addAndMakeVisible (b);
            }
            mute_.setToggleState (panel_.proc_.outputMuted (o), juce::dontSendNotification);
            solo_.setToggleState (panel_.proc_.outputSoloed (o), juce::dontSendNotification);
            mute_.onClick = [this] {
                panel_.proc_.setOutputMuted (output, mute_.getToggleState());
            };
            solo_.onClick = [this] {
                panel_.proc_.setOutputSoloed (output, solo_.getToggleState());
            };
            for (std::size_t l = 0; l < 2; ++l)
            {
                const auto layer = (LayerId) l;
                if (! panel_.proc_.hasLayer (layer) && layer == LayerId::Percussion) continue;
                const auto kit = panel_.proc_.effectiveKit (panel_.proc_.layer (layer));
                for (int p = 0; p < dp::kNumPieces; ++p)
                    if (dp::findKitPiece (kit, (dp::Piece) p) != nullptr
                        && panel_.proc_.padRoute (layer, (dp::Piece) p).output == o)
                    {
                        chips_.push_back (std::make_unique<Chip> (panel_, layer, (dp::Piece) p));
                        addAndMakeVisible (*chips_.back());
                    }
            }
            load();
        }

        /** Show the output's settings and summary (no change is sent back). */
        void load()
        {
            const auto o = panel_.settingsOf (output);
            fold_.setButtonText (juce::String::fromUTF8 (open_ ? "\xE2\x96\xBE " : "\xE2\x96\xB8 ")
                                 + juce::String (output + 1));
            name_.setText (o.name.empty() ? TRANS ("Out") + " " + juce::String (output + 1) : juce::String (o.name),
                           juce::dontSendNotification);
            volume_.setValue (o.volumeDb, juce::dontSendNotification);
            const auto amount = [] (float v) {
                return v <= 0.0f ? juce::String::fromUTF8 ("\xE2\x80\x94")
                                 : juce::String (juce::roundToInt (v * 100.0f));
            };
            const char* types[] = { "Plate", "Room", "Hall", "Gated" };
            comp_.setText (TRANS ("Comp") + "\n" + amount (o.compressor), juce::dontSendNotification);
            reverb_.setText (TRANS ("Reverb") + "\n"
                                 + (o.reverbLevel <= 0.0f ? juce::String::fromUTF8 ("\xE2\x80\x94")
                                                          : TRANS (types[(int) o.reverbType]) + " "
                                            + juce::String (juce::roundToInt (o.reverbLevel * 100.0f))),
                             juce::dontSendNotification);
            room_.setText (TRANS ("Room") + "\n" + amount (o.room), juce::dontSendNotification);
            const auto owner = panel_.ownerOf (output);
            midi_.setText (TRANS ("MIDI") + "\n"
                               + (o.midiChannel > 0
                                      ? juce::String (o.midiChannel)
                                      : juce::String (panel_.proc_.layerChannel (owner)) + " " + TRANS ("(layer)")),
                           juce::dontSendNotification);
            detail.load();
        }

        /** @return its height for a width (its chips may take several lines). */
        int heightFor (int width) const
        {
            const int chipsW = juce::jmax (60, width - kFixedW);
            int x = 0, lines = 1;
            for (auto& c : chips_)
            {
                const int w = c->bestWidth();
                if (x > 0 && x + w > chipsW)
                {
                    ++lines;
                    x = 0;
                }
                x += w + 3;
            }
            return juce::jmax (kRowH, lines * (kChipH + 3) + 9);
        }

        bool isOpen() const noexcept { return open_; }

        /** @param level the meter, 0..1 and over. */
        void setMeter (float level)
        {
            if (std::abs (level - meter_) < 0.005f) return;
            meter_ = level;
            repaint (volume_.getBounds().translated (0, 3).withHeight (volume_.getHeight() + 2));
        }

        void paint (juce::Graphics& g) override
        {
            const auto& t = panel_.proc_.currentTheme();
            const auto b = getLocalBounds().toFloat().reduced (0.5f);
            const auto accent = dp::theme::toColour (panel_.accentOf (output));
            g.setColour (dp::theme::toColour (t.widgetBgRgba()).withAlpha (0.5f));
            g.fillRoundedRectangle (b, open_ ? 0.0f : 5.0f);
            if (open_)
            {
                // Unfolded: the accent around it, and a light dotted seam over its effects below.
                g.setColour (accent);
                juce::Path p;
                p.startNewSubPath (b.getX(), b.getBottom());
                p.lineTo (b.getX(), b.getY());
                p.lineTo (b.getRight(), b.getY());
                p.lineTo (b.getRight(), b.getBottom());
                g.strokePath (p, juce::PathStrokeType (1.0f));
                const float dash[] = { 1.5f, 3.0f };
                g.setColour (dp::theme::toColour (t.widgetActiveRgba()).withAlpha (0.55f));
                g.drawDashedLine (juce::Line<float> (b.getX(), b.getBottom(), b.getRight(), b.getBottom()), dash, 2);
            }
            else
            {
                g.setColour (dp::theme::toColour (t.widgetActiveRgba()).withAlpha (0.6f));
                g.drawRoundedRectangle (b, 5.0f, 1.0f);
            }
            // The meter under the volume fader.
            const auto v = volume_.getBounds().toFloat();
            const auto m = juce::Rectangle<float> (v.getX(), v.getBottom() + 1.0f, v.getWidth(), 3.0f);
            g.setColour (dp::theme::toColour (t.windowBgRgba()));
            g.fillRoundedRectangle (m, 1.5f);
            g.setColour (meter_ > 1.0f ? juce::Colours::red : juce::Colour (0xff22c55e));
            g.fillRoundedRectangle (m.withWidth (m.getWidth() * juce::jlimit (0.0f, 1.0f, meter_)), 1.5f);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (8, 0);
            const auto line = [] (juce::Rectangle<int> a) {
                return a.withSizeKeepingCentre (a.getWidth(), 22);
            };
            auto head = r.removeFromLeft (kNumW + kNameW);
            fold_.setBounds (line (head.removeFromLeft (kNumW)).withTrimmedRight (4));
            name_.setBounds (line (head));
            auto tail = r.removeFromRight (kFixedW - kNumW - kNameW - 16);
            r.removeFromRight (8);
            r.removeFromLeft (8);
            volume_.setBounds (line (tail.removeFromLeft (150)).withSizeKeepingCentre (150, 14).translated (0, -3));
            tail.removeFromLeft (8);
            for (auto [l, w] : { std::pair{ &comp_, 54 }, std::pair{ &reverb_, 64 }, std::pair{ &room_, 50 },
                                 std::pair{ &midi_, 84 } })
                l->setBounds (tail.removeFromLeft (w).withSizeKeepingCentre (w, 26));
            tail.removeFromLeft (4);
            const int half = (tail.getWidth() - 4) / 2;
            mute_.setBounds (line (tail.removeFromLeft (half)).reduced (0, 1));
            tail.removeFromLeft (4);
            solo_.setBounds (line (tail).reduced (0, 1));
            // The chips, wrapped into the space left.
            int x = r.getX(), y = r.getY() + 6;
            for (auto& c : chips_)
            {
                const int w = c->bestWidth();
                if (x > r.getX() && x + w > r.getRight())
                {
                    x = r.getX();
                    y += kChipH + 3;
                }
                c->setBounds (x, y, w, kChipH);
                x += w + 3;
            }
        }

        // A chip of another row dropped here: its pad plays on this output.
        bool isInterestedInDragSource (const SourceDetails& d) override { return padOf (d.description).has_value(); }
        void itemDragEnter (const SourceDetails&) override
        {
            hover_ = true;
            repaint();
        }
        void itemDragExit (const SourceDetails&) override
        {
            hover_ = false;
            repaint();
        }
        void itemDropped (const SourceDetails& d) override
        {
            hover_ = false;
            if (const auto pad = padOf (d.description))
            {
                juce::Component::SafePointer<OutputsPanel> panel (&panel_);
                const auto layer = pad->first;
                const auto piece = pad->second;
                const int o = output;
                // Not from inside the drop: movePad rebuilds the rows, this one with them.
                juce::MessageManager::callAsync ([panel, layer, piece, o] {
                    if (panel != nullptr) panel->movePad (layer, piece, o);
                });
            }
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (! e.mods.isPopupMenu()) return;
            juce::PopupMenu m;
            m.addItem (1, TRANS ("Remove this output"), chips_.empty() && panel_.removable (output));
            juce::Component::SafePointer<OutputsPanel> panel (&panel_);
            const int o = output;
            dp::theme::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this),
                                 [panel, o] (int item) {
                                     if (panel != nullptr && item == 1) panel->removeOutput (o);
                                 });
        }
        void paintOverChildren (juce::Graphics& g) override
        {
            if (! hover_) return;
            g.setColour (dp::theme::toColour (panel_.proc_.currentTheme().hitLightRgba()));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 2.0f);
        }

        const int output;
        Detail detail;

    private:
        static constexpr int kNumW = 44, kNameW = 110;
        static constexpr int kFixedW = kNumW + kNameW + 16 + 150 + 8 + 54 + 64 + 50 + 84 + 4 + 56 + 16;

        OutputsPanel& panel_;
        bool open_{ false }, hover_{ false };
        float meter_{ 0.0f };
        juce::TextButton fold_;
        juce::Label name_;
        ValueSlider volume_;
        juce::Label comp_, reverb_, room_, midi_;
        juce::TextButton mute_, solo_;
        std::vector<std::unique_ptr<Chip>> chips_;
    };

    // --- The free outputs: a pad dropped here gets the first of them ------------------------------
    class FreeLine : public juce::Label, public juce::DragAndDropTarget
    {
    public:
        FreeLine()
        {
            setComponentID ("outputs.free");
            setFont (dp::theme::font (12.0f));
        }
        bool isInterestedInDragSource (const SourceDetails& d) override { return padOf (d.description).has_value(); }
        void mouseUp (const juce::MouseEvent&) override
        {
            if (panel != nullptr) panel->showAddMenu (*this);
        }
        void itemDropped (const SourceDetails& d) override
        {
            const auto pad = padOf (d.description);
            if (! pad || panel == nullptr) return;
            const int o = panel->firstFree (pad->first);
            if (o < 0) return;
            juce::Component::SafePointer<OutputsPanel> p (panel);
            const auto layer = pad->first;
            const auto piece = pad->second;
            juce::MessageManager::callAsync ([p, layer, piece, o] {
                if (p != nullptr) p->movePad (layer, piece, o);
            });
        }
        void paint (juce::Graphics& g) override
        {
            g.setColour (findColour (juce::Label::textColourId).withAlpha (0.5f));
            const float dash[] = { 4.0f, 3.0f };
            const auto b = getLocalBounds().toFloat().reduced (0.5f);
            for (const auto& side : { juce::Line<float> (b.getTopLeft(), b.getTopRight()),
                                      juce::Line<float> (b.getTopRight(), b.getBottomRight()),
                                      juce::Line<float> (b.getBottomRight(), b.getBottomLeft()),
                                      juce::Line<float> (b.getBottomLeft(), b.getTopLeft()) })
                g.drawDashedLine (side, dash, 2);
            juce::Label::paint (g);
        }
        OutputsPanel* panel{ nullptr };
    };

    void setUpBox (LayerBox& b, LayerId layer)
    {
        const auto key = juce::String (layer == LayerId::Drums ? "drums" : "perc");
        b.title.setText (layer == LayerId::Drums ? TRANS ("DRUMS") : TRANS ("PERCUSSION"), juce::dontSendNotification);
        b.title.setFont (dp::theme::font (12.0f, juce::Font::bold));
        if (layer == LayerId::Percussion)
            b.title.setColour (juce::Label::textColourId,
                               dp::theme::toColour (proc_.currentTheme().percussionAccentRgba()));
        b.layoutWord.setText (TRANS ("Layout"), juce::dontSendNotification);
        b.firstWord.setText (TRANS ("First output"), juce::dontSendNotification);
        b.modified.setText (TRANS ("(modified)"), juce::dontSendNotification);
        for (auto* l : { &b.layoutWord, &b.firstWord, &b.modified }) l->setFont (dp::theme::font (11.0f));
        b.layout.setComponentID ("outputs." + key + ".layout");
        b.layout.setTooltip (TRANS ("Where the layer's pads play among the 16 outputs, and each output's effects. "
                                    "A star marks the layouts made for its kit."));
        b.layout.onChange = [this, layer, &b] {
            const int item = b.layout.getSelectedId();
            if (item <= 0) return;
            proc_.setLayerLayout (layer, item == 1 ? juce::String() : b.ids[item - 2]);
            rebuild();
        };
        b.first.setComponentID ("outputs." + key + ".first");
        b.first.setTooltip (TRANS ("Where the layout's output 1 lands among the plug-in's outputs"));
        for (int o = 1; o <= dp::kNumOutputs; ++o) b.first.addItem (juce::String (o), o);
        b.first.onChange = [this, layer, &b] {
            proc_.setFirstOutput (layer, b.first.getSelectedId());
            rebuild();
        };
        b.save.setButtonText (TRANS ("Save layout"));
        b.save.setTooltip (TRANS ("Save the changes over this layout of yours (a shipped one is never overwritten)"));
        b.save.onClick = [this, layer] {
            proc_.saveLayout (layer);
            rebuild();
        };
        b.saveAs.setButtonText (TRANS ("Save layout as") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        b.saveAs.setTooltip (TRANS ("Keep the layout as it is now as a new one of your own"));
        b.saveAs.onClick = [this, layer] {
            askName (layer);
        };
        b.revert.setButtonText (TRANS ("Revert"));
        b.revert.setTooltip (TRANS ("Drop the changes: the layout as it was loaded"));
        b.revert.onClick = [this, layer] {
            proc_.revertLayout (layer);
            rebuild();
        };
        b.del.setButtonText (TRANS ("Delete"));
        b.del.setTooltip (TRANS ("Put this layout of yours in the trash of your user folder"));
        b.del.onClick = [this, layer] {
            juce::Component::SafePointer<OutputsPanel> self (this);
            const auto id = proc_.layer (layer).loadedLayout;
            dp::theme::showAlert (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle (TRANS ("Delete layout"))
                                      .withMessage (TRANS ("Put this layout in the trash of your user folder? A "
                                                           "layer that plays it puts every pad on output 1."))
                                      .withButton (TRANS ("Delete"))
                                      .withButton (TRANS ("Cancel"))
                                      .withAssociatedComponent (this),
                                  [self, id] (int r) {
                                      if (self == nullptr || r != 1) return;
                                      self->proc_.deleteLayout (id);
                                      self->rebuild();
                                  });
        };
        b.sharedOn.setComponentID ("outputs." + key + ".shared");
        b.sharedOn.getProperties().set ("dpSwitch", true);
        b.sharedOn.setButtonText (TRANS ("Shared room"));
        b.sharedOn.setTooltip (TRANS ("A reverb every output of the layer may send to (each pad's Room, each "
                                      "output's Shared room), its sound returning on one output"));
        b.sharedType.setComponentID ("outputs." + key + ".sharedType");
        b.sharedType.addItem (TRANS ("Plate"), 1);
        b.sharedType.addItem (TRANS ("Room"), 2);
        b.sharedType.addItem (TRANS ("Hall"), 3);
        b.sharedType.addItem (TRANS ("Gated"), 4);
        b.sharedType.setTooltip (TRANS ("The kind of reverb"));
        b.sharedOut.setComponentID ("outputs." + key + ".sharedOut");
        b.sharedOut.setTooltip (TRANS ("The output the shared room returns on"));
        const std::tuple<juce::Slider*, const char*, juce::String> sliders[] = {
            { &b.sharedSize, ".sharedSize", TRANS ("How long the reverb rings") },
            { &b.sharedLevel, ".sharedLevel", TRANS ("How loud the shared room returns") }
        };
        for (const auto& [s, id, tip] : sliders)
        {
            s->setComponentID ("outputs." + key + id);
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 18);
            s->setRange (0.0, 1.0, 0.01);
            hundredsReadout (*s);
            s->setTooltip (tip);
        }
        const auto editShared = [this, layer, &b] {
            if (loadingBox_) return;
            const int first = proc_.firstOutput (layer);
            std::optional<dp::SharedReverbDef> shared;
            if (b.sharedOn.getToggleState())
            {
                dp::SharedReverbDef d;
                d.type = (dp::LayoutReverb) juce::jlimit (0, 3, b.sharedType.getSelectedId() - 1);
                d.size = (float) b.sharedSize.getValue();
                d.level = (float) b.sharedLevel.getValue();
                d.output = juce::jmax (1, b.sharedOut.getSelectedId() - first + 1);
                shared = d;
            }
            proc_.editLayout (layer, [&shared] (dp::OutputLayoutDef& l) { l.shared = shared; });
            loadBox (b, layer);
        };
        b.sharedOn.onClick = editShared;
        b.sharedType.onChange = editShared;
        b.sharedOut.onChange = editShared;
        b.sharedSize.onValueChange = editShared;
        b.sharedLevel.onValueChange = editShared;
        for (juce::Component* c : std::initializer_list<juce::Component*>{ &b.sharedOn, &b.sharedType, &b.sharedOut,
                                                                           &b.sharedSize, &b.sharedLevel })
            addAndMakeVisible (c);
        b.sharedSizeWord.setText (TRANS ("Size"), juce::dontSendNotification);
        b.sharedLevelWord.setText (TRANS ("Level"), juce::dontSendNotification);
        for (auto* w : { &b.sharedSizeWord, &b.sharedLevelWord })
        {
            w->setFont (dp::theme::font (11.0f));
            addAndMakeVisible (w);
        }
        for (juce::Component* c :
             std::initializer_list<juce::Component*>{ &b.title, &b.layoutWord, &b.firstWord, &b.modified, &b.layout,
                                                      &b.first, &b.save, &b.saveAs, &b.revert, &b.del })
            addAndMakeVisible (c);
    }

    void loadBox (LayerBox& b, LayerId layer)
    {
        const auto& L = proc_.layer (layer);
        const auto catalogId = proc_.effectiveKit (L).origin.catalogId;
        const juce::String layerName = layer == LayerId::Drums ? "Drums" : "Percussion";
        b.ids.clear();
        b.layout.clear (juce::dontSendNotification);
        b.layout.addItem (TRANS ("All on output 1"), 1);
        int selected = 1;
        for (const auto& id : DrumPersonaProcessor::layoutIds())
        {
            const auto l = DrumPersonaProcessor::loadLayout (id);
            if (! l || (! l->layer.empty() && juce::String (l->layer) != layerName)) continue;
            const bool star =
                ! catalogId.empty() && std::find (l->forKits.begin(), l->forKits.end(), catalogId) != l->forKits.end();
            b.ids.add (id);
            b.layout.addItem ((star ? juce::String::fromUTF8 ("\xE2\x98\x85 ") : juce::String())
                                  + juce::String (l->displayName),
                              b.ids.size() + 1);
            if (id == L.loadedLayout) selected = b.ids.size() + 1;
        }
        b.layout.setSelectedId (selected, juce::dontSendNotification);
        b.first.setSelectedId (proc_.firstOutput (layer), juce::dontSendNotification);
        const bool modified = proc_.layoutModified (layer);
        const bool mine = DrumPersonaProcessor::isUserLayout (L.loadedLayout);
        b.modified.setVisible (modified);
        {
            const juce::ScopedValueSetter<bool> loading (loadingBox_, true);
            const auto& shared = proc_.layerLayout (layer).shared;
            const auto d = shared.value_or (dp::SharedReverbDef{});
            const int first = proc_.firstOutput (layer);
            b.sharedOn.setToggleState (shared.has_value(), juce::dontSendNotification);
            b.sharedType.setSelectedId ((int) d.type + 1, juce::dontSendNotification);
            b.sharedSize.setValue (d.size, juce::dontSendNotification);
            b.sharedLevel.setValue (d.level, juce::dontSendNotification);
            b.sharedOut.clear (juce::dontSendNotification);
            for (int o = first; o <= dp::kNumOutputs; ++o)
                b.sharedOut.addItem (TRANS ("Out") + " " + juce::String (o), o);
            b.sharedOut.setSelectedId (dp::absoluteOutput (d.output, first) + 1, juce::dontSendNotification);
            for (juce::Component* c :
                 std::initializer_list<juce::Component*>{ &b.sharedType, &b.sharedOut, &b.sharedSize, &b.sharedLevel,
                                                          &b.sharedSizeWord, &b.sharedLevelWord })
                c->setEnabled (shared.has_value()); // off: greyed, words included, so it reads as off
        }
        b.save.setEnabled (mine && modified);
        b.revert.setEnabled (modified);
        b.del.setEnabled (mine);
    }

    void askName (LayerId layer)
    {
        auto* w = new dp::theme::ThemedAlertWindow (TRANS ("Save layout as"), TRANS ("Name of the new layout:"),
                                                    juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", juce::String (proc_.layerLayout (layer).displayName) + " " + TRANS ("(edited)"), {});
        w->addButton (TRANS ("Save"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<OutputsPanel> self (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([self, w, layer] (int r) {
                                if (r != 1 || self == nullptr) return;
                                self->proc_.saveLayoutAsNew (layer, w->getTextEditorContents ("name"));
                                self->rebuild();
                            }),
                            true);
    }

    /** @return whether a pad of a layer's kit plays on the output, or a shared reverb returns there. */
    bool used (int o) const { return uses (LayerId::Drums, o) || uses (LayerId::Percussion, o); }

    bool uses (LayerId layer, int o) const
    {
        if (layer == LayerId::Percussion && ! proc_.hasLayer (layer)) return false;
        const auto& l = proc_.layerLayout (layer);
        if (l.shared && dp::absoluteOutput (l.shared->output, proc_.firstOutput (layer)) == o) return true;
        if (proc_.firstOutput (layer) <= o + 1 && dp::layoutOutput (l, o + 2 - proc_.firstOutput (layer)) != nullptr)
            return true; // named by the layout, even with no pad yet
        const auto kit = proc_.effectiveKit (proc_.layer (layer));
        for (const auto& pad : kit.pieces)
            if (proc_.padRoute (layer, pad.piece).output == o) return true;
        return false;
    }

    /**
     * The layer whose layout sets an output's effects, for both layers (as the processor picks them):
     * the one whose layout names it, the drums' first; else the drums' when their pads play there,
     * else the percussion's.
     */
    LayerId ownerOf (int o) const
    {
        const auto reaches = [this, o] (LayerId l) {
            return proc_.firstOutput (l) <= o + 1 && (l == LayerId::Drums || proc_.hasLayer (l));
        };
        const auto names = [this, o, &reaches] (LayerId l) {
            return reaches (l) && dp::layoutOutput (proc_.layerLayout (l), o + 2 - proc_.firstOutput (l)) != nullptr;
        };
        if (names (LayerId::Drums)) return LayerId::Drums;
        if (names (LayerId::Percussion)) return LayerId::Percussion;
        if (reaches (LayerId::Drums) && uses (LayerId::Drums, o)) return LayerId::Drums;
        if (reaches (LayerId::Percussion) && uses (LayerId::Percussion, o)) return LayerId::Percussion;
        return reaches (LayerId::Percussion)
                && proc_.firstOutput (LayerId::Percussion) > proc_.firstOutput (LayerId::Drums)
            ? LayerId::Percussion
            : LayerId::Drums;
    }

    /** @return the output's settings in its owner's layout, else the main output's (what it plays with). */
    dp::LayoutOutput settingsOf (int o) const
    {
        const auto owner = ownerOf (o);
        const auto& l = proc_.layerLayout (owner);
        if (const auto* named = dp::layoutOutput (l, o + 2 - proc_.firstOutput (owner))) return *named;
        const auto m = proc_.master();
        dp::LayoutOutput out;
        out.number = o + 2 - proc_.firstOutput (owner);
        out.volumeDb = m.volumeDb;
        out.compressor = m.compressor;
        out.reverbType = (dp::LayoutReverb) m.reverbType;
        out.reverbSize = m.reverbSize;
        out.reverbLevel = m.reverbLevel;
        return out;
    }

    /** Change an output's settings in its owner's layout (the output gets its own line there). */
    void editOutput (int o, const std::function<void (dp::LayoutOutput&)>& change)
    {
        const auto owner = ownerOf (o);
        auto settings = settingsOf (o);
        change (settings);
        proc_.editLayout (owner, [&settings] (dp::OutputLayoutDef& l) {
            for (auto& out : l.outputs)
                if (out.number == settings.number)
                {
                    out = settings;
                    return;
                }
            l.outputs.push_back (settings);
        });
        signature_ = signature(); // no rebuild: the control being dragged lives on
        loadBox (boxes_[(std::size_t) owner], owner);
        for (auto& r : rows_)
            if (r->output == o) r->load();
    }

    /** @return the most any pad on the output sends to its reverb (the cards' Rev), 0..1. */
    float padsSend (int o) const
    {
        float most = 0.0f;
        forPadsOn (o, [this, &most] (LayerId layer, dp::Piece p) {
            most = std::max (most, proc_.padMix (layer).pads[(std::size_t) p].reverbSend);
        });
        return most;
    }

    /** Every pad on the output sends that much to its reverb (each card's Rev). */
    void setPadsSend (int o, float send)
    {
        forPadsOn (o, [this, send] (LayerId layer, dp::Piece p) {
            auto e = proc_.padMix (layer).pads[(std::size_t) p];
            e.reverbSend = send;
            proc_.setPadMix (layer, p, e);
        });
        if (onChanged) onChanged(); // the cards' Rev
    }

    /** Call `f` with each pad of a layer's kit that plays on the output. */
    template <typename F> void forPadsOn (int o, F&& f) const
    {
        for (const auto layer : { LayerId::Drums, LayerId::Percussion })
        {
            if (layer == LayerId::Percussion && ! proc_.hasLayer (layer)) continue;
            for (const auto& pad : proc_.effectiveKit (proc_.layer (layer)).pieces)
                if (proc_.padRoute (layer, pad.piece).output == o) f (layer, pad.piece);
        }
    }

    dp::Rgba accentOf (int o) const
    {
        const auto& t = proc_.currentTheme();
        return ownerOf (o) == LayerId::Percussion ? t.percussionAccentRgba() : t.accentRgba();
    }

    void layoutRows()
    {
        const int w = view_.getMaximumVisibleWidth();
        int y = 0;
        for (auto& r : rows_)
        {
            const int h = r->heightFor (w);
            r->setBounds (0, y, w, h);
            y += h;
            r->detail.setVisible (r->isOpen());
            if (r->isOpen())
            {
                r->detail.setBounds (0, y, w, kDetailH);
                y += kDetailH;
            }
            y += 4;
            r->load();
        }
        free_.setBounds (0, y, w, 28);
        rowsHolder_.setSize (w, y + 30);
    }

    /** @return what the rows are built from: a change elsewhere (a kit, a project) rebuilds them. */
    juce::String signature() const
    {
        juce::String s;
        for (const auto layer : { LayerId::Drums, LayerId::Percussion })
        {
            s << proc_.layer (layer).loadedLayout << ":" << proc_.firstOutput (layer) << ":"
              << (int) proc_.hasLayer (layer) << ":" << (int) proc_.layoutModified (layer) << ":"
              << proc_.effectiveKit (proc_.layer (layer)).id << ":";
            for (int p = 0; p < dp::kNumPieces; ++p) s << proc_.padRoute (layer, (dp::Piece) p).output << ",";
        }
        return s << (int) proc_.mixAllToOne();
    }

    void timerCallback() override
    {
        for (auto& r : rows_) r->setMeter (proc_.takeOutputPeak (r->output));
        // A few times a second: a change made elsewhere (the mixer's cards, a project) shows here.
        if (++ticks_ % 10 == 0 && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()
            && ! isDragAndDropActive() && signature() != signature_)
            rebuild();
    }

    DrumPersonaProcessor& proc_;
    LabelOf labelOf_;
    std::array<LayerBox, 2> boxes_;
    juce::ToggleButton mixAll_;
    bool loadingBox_{ false }; // a box being loaded: its controls send nothing back
    juce::Viewport view_;
    juce::Component rowsHolder_;
    std::vector<std::unique_ptr<OutputRow>> rows_;
    FreeLine free_;
    juce::String signature_;
    int ticks_{ 0 }, rebuilds_{ 0 };
};

/** The window, over the plug-in's, as the kit library's. */
class OutputsWindow : public juce::DocumentWindow
{
public:
    /**
     * @param proc the processor.
     * @param lookAndFeel the editor's (the theme).
     * @param labelOf a pad's name.
     */
    OutputsWindow (DrumPersonaProcessor& proc, juce::LookAndFeel& lookAndFeel, OutputsPanel::LabelOf labelOf)
        : juce::DocumentWindow (TRANS ("Outputs"), dp::theme::toColour (proc.currentTheme().panelBgRgba()), closeButton,
                                true)
    {
        setLookAndFeel (&lookAndFeel);
        setUsingNativeTitleBar (true);
        setAlwaysOnTop (true);
        panel_ = new OutputsPanel (proc, std::move (labelOf));
        setContentOwned (panel_, true);
        setResizable (true, true);
        setResizeLimits (760, 360, 2400, 2000);
        centreWithSize (getWidth(), getHeight());
    }

    ~OutputsWindow() override { setLookAndFeel (nullptr); }

    void closeButtonPressed() override { setVisible (false); }

    /** @return the panel inside. */
    OutputsPanel& panel() { return *panel_; }

private:
    OutputsPanel* panel_;
};

} // namespace dp::ui
