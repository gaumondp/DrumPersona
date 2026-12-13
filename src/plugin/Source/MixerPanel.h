// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "HoverTip.h"
#include "Localisation.h"
#include "PluginProcessor.h"
#include "Readout.h"
#include "Theme.h"
#include "dp_model/kit_edit.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include "ValueSlider.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <tuple>

// The mixer: the pad grid again, each pad a card with where its hits go
// (internal sound "Int", MIDI), its level and its pan. It sits in the place of
// the pads, on the same grid, so nothing moves when you switch between them.
// Every control writes the processor's pad mix at once; the project saves it.

namespace dp::ui
{

class PadCard : public juce::Component
{
public:
    PadCard (DrumPersonaProcessor& proc, dp::Piece piece) : proc_ (proc), piece_ (piece)
    {
        const auto id = "mix." + juce::String ((int) piece);
        intToggle_.setComponentID (id + ".int");
        midiToggle_.setComponentID (id + ".midi");
        level_.setComponentID (id + ".level");
        pan_.setComponentID (id + ".pan");
        for (auto* t : { &intToggle_, &midiToggle_ })
        {
            t->getProperties().set ("dpSwitch", true);
            t->onClick = [this] {
                commit();
            };
            addAndMakeVisible (t);
        }
        level_.setSliderStyle (juce::Slider::LinearHorizontal);
        level_.setTextBoxStyle (juce::Slider::TextBoxRight, false, kValueW, kRowH - 2);
        level_.setRange (dp::synth::kMinPadDb, dp::synth::kMaxPadDb, 0.1);
        level_.textFromValueFunction = [] (double db) {
            return db <= dp::synth::kMinPadDb ? juce::String ("off") : juce::String (juce::roundToInt (db)) + " dB";
        };
        level_.valueFromTextFunction = [] (const juce::String& t) {
            return t.retainCharacters ("-0123456789.").getDoubleValue();
        };
        level_.updateText(); // the box was written by setRange, before the formatter
        level_.setDoubleClickReturnValue (true, dp::synth::defaultPadLevelDb (piece)); // the pad's own default
        pan_.setSliderStyle (juce::Slider::LinearHorizontal);
        pan_.setTextBoxStyle (juce::Slider::TextBoxRight, false, kValueW, kRowH - 2);
        for (auto* word : { &levelWord_, &panWord_ })
        {
            word->setFont (dp::theme::font (11.0f));
            word->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (word);
        }
        pan_.setRange (0.0, 1.0, 0.01);
        pan_.setDoubleClickReturnValue (true, 0.5);
        hundredsReadout (pan_); // 0 left, 50 centre, 100 right, like every other 0..1 control
        send_.setComponentID (id + ".send");
        send_.setSliderStyle (juce::Slider::LinearHorizontal);
        send_.setTextBoxStyle (juce::Slider::TextBoxRight, false, kValueW, kRowH - 2);
        send_.setRange (0.0, 1.0, 0.01);
        send_.setDoubleClickReturnValue (true, 0.0);
        hundredsReadout (send_);
        sendWord_.setFont (dp::theme::font (11.0f));
        sendWord_.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (sendWord_);
        // Where the pad plays (its layer's output layout) and its send into the shared reverb.
        out_.setComponentID (id + ".out");
        out_.onChange = [this] {
            if (loading_ || out_.getSelectedId() <= 0) return;
            const auto layer = proc_.editedLayer();
            const int number = out_.getSelectedId() - proc_.firstOutput (layer) + 1;
            proc_.editLayout (layer, [this, number] (dp::OutputLayoutDef& l) { dp::setPadOutput (l, piece_, number); });
        };
        addAndMakeVisible (out_);
        room_.setComponentID (id + ".room");
        room_.setSliderStyle (juce::Slider::LinearHorizontal);
        room_.setTextBoxStyle (juce::Slider::TextBoxRight, false, kValueW, kRowH - 2);
        room_.setRange (0.0, 1.0, 0.01);
        room_.setDoubleClickReturnValue (true, 0.0);
        hundredsReadout (room_);
        room_.onValueChange = [this] {
            if (loading_) return;
            const float v = (float) room_.getValue();
            proc_.editLayout (proc_.editedLayer(),
                              [this, v] (dp::OutputLayoutDef& l) { dp::setPadShared (l, piece_, v); });
        };
        addAndMakeVisible (room_);
        for (auto* word : { &outWord_, &roomWord_ })
        {
            word->setFont (dp::theme::font (11.0f));
            word->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (word);
        }
        // The pad's sound over its patch: 50 is the patch as it is, double-click goes back there.
        for (auto [s, word, name] :
             { std::tuple{ &tune_, &tuneWord_, ".tune" }, std::tuple{ &decay_, &decayWord_, ".decay" },
               std::tuple{ &tone_, &toneWord_, ".tone" } })
        {
            s->setComponentID (id + name);
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setTextBoxStyle (juce::Slider::TextBoxRight, false, kValueW, kRowH - 2);
            s->setRange (0.0, 1.0, 0.01);
            s->setDoubleClickReturnValue (true, 0.5);
            hundredsReadout (*s);
            word->setFont (dp::theme::font (11.0f));
            word->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (word);
        }
        // Solo and Mute: listening only, the processor keeps them (not the project).
        solo_.setComponentID (id + ".solo");
        mute_.setComponentID (id + ".mute");
        for (auto* b : { &solo_, &mute_ })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        solo_.onClick = [this] {
            proc_.setPadSolo (piece_, solo_.getToggleState());
        };
        mute_.onClick = [this] {
            proc_.setPadMute (piece_, mute_.getToggleState());
        };
        sound_.setComponentID (id + ".sound");
        sound_.onClick = [this] {
            showSoundMenu();
        };
        addAndMakeVisible (sound_);
        for (auto* s : { &level_, &pan_, &send_, &tune_, &decay_, &tone_ })
        {
            s->onValueChange = [this] {
                commit();
            };
            addAndMakeVisible (s);
        }
        applyTexts();
    }

    /** Called with the pad when Edit sound... is chosen (the editor opens the sound window). */
    std::function<void (dp::Piece)> onOpenSound;

    /** The Sound menu's items (its sounds are kSoundItem + their index in soundIds_). */
    enum SoundMenuItem
    {
        kEditSound = 1,
        kResetSettings = 2,
        kResetAll = 3,
        kSoundItem = 1000
    };

    /**
     * The Sound menu: edit the sound, play another one, or put the pad back as it starts.
     * The two resets come last, apart, as nothing undoes them.
     * @return the menu (its sound ids are kept for pickSoundMenu).
     */
    juce::PopupMenu soundMenu()
    {
        juce::PopupMenu m;
        m.addItem (kEditSound, TRANS ("Edit sound") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        std::map<juce::String, juce::String> names;
        const auto groups = DrumPersonaProcessor::patchGroups (names);
        const auto current = proc_.padPatch (piece_);
        const juce::String currentId = current ? juce::String (current->id) : juce::String();
        soundIds_.clear();
        juce::PopupMenu sounds;
        for (const auto& [title, ids] : groups)
        {
            juce::PopupMenu sub;
            for (const auto& sid : ids)
            {
                soundIds_.add (sid);
                sub.addItem (kSoundItem + soundIds_.size() - 1, names[sid], true, sid == currentId);
            }
            sounds.addSubMenu (TRANS (title), sub);
        }
        m.addSubMenu (TRANS ("Change sound"), sounds);
        m.addSeparator();
        m.addItem (kResetSettings, TRANS ("Reset pad settings"));
        m.addItem (kResetAll, TRANS ("Reset pad settings and sound"));
        return m;
    }

    /**
     * Do what the Sound menu's item says.
     * @param item a SoundMenuItem, or kSoundItem + a sound's index; 0 (dismissed) does nothing.
     */
    void pickSoundMenu (int item)
    {
        if (item == kEditSound)
        {
            if (onOpenSound) onOpenSound (piece_);
            return;
        }
        if (item == kResetSettings || item == kResetAll) proc_.resetPadSettings (piece_);
        if (item == kResetAll) proc_.resetPadSound (piece_);
        if (item >= kSoundItem && item - kSoundItem < soundIds_.size())
            proc_.setPadPatch (piece_, soundIds_[item - kSoundItem]);
        if (item > 0) load();
    }

    /**
     * Show this pad as the kit has it.
     * @param name the pad's name on the card.
     * @param inKit whether the kit plays this pad.
     * @param hasVoice whether the pad has an internal voice.
     */
    void setPad (const juce::String& name, bool inKit, bool hasVoice)
    {
        name_ = name;
        inKit_ = inKit;
        hasVoice_ = hasVoice;
        load();
    }

    /** Read the pad's mix from the processor into the controls (no change is sent back). */
    void load()
    {
        loading_ = true;
        const auto e = proc_.padMix().pads[(std::size_t) piece_];
        intToggle_.setToggleState (e.internal && hasVoice_, juce::dontSendNotification);
        midiToggle_.setToggleState (e.midi, juce::dontSendNotification);
        level_.setValue (e.levelDb, juce::dontSendNotification);
        pan_.setValue (e.pan, juce::dontSendNotification);
        send_.setValue (e.reverbSend, juce::dontSendNotification);
        tune_.setValue (e.tune, juce::dontSendNotification);
        decay_.setValue (e.decay, juce::dontSendNotification);
        tone_.setValue (e.tone, juce::dontSendNotification);
        solo_.setToggleState (proc_.padSoloed (piece_), juce::dontSendNotification);
        mute_.setToggleState (proc_.padMuted (piece_), juce::dontSendNotification);
        const auto layer = proc_.editedLayer();
        const int first = proc_.firstOutput (layer);
        out_.clear (juce::dontSendNotification);
        for (int o = first; o <= dp::kNumOutputs; ++o) out_.addItem (TRANS ("Out") + " " + juce::String (o), o);
        out_.setSelectedId (proc_.padRoute (layer, piece_).output + 1, juce::dontSendNotification);
        room_.setValue (dp::padShared (proc_.layerLayout (layer), piece_), juce::dontSendNotification);
        const bool room = proc_.layerLayout (layer).shared.has_value(); // a layout with no shared reverb
        const bool sounds = inKit_ && hasVoice_;
        const bool effects = ! proc_.master().noEffect; // No effect: the sends are off, in sight
        intToggle_.setEnabled (sounds);
        midiToggle_.setEnabled (inKit_);
        level_.setEnabled (sounds);
        pan_.setEnabled (sounds);
        send_.setEnabled (sounds && effects);
        solo_.setEnabled (sounds);
        mute_.setEnabled (sounds);
        sound_.setEnabled (sounds);
        sound_.setVisible (inKit_);
        for (juce::Component* c :
             std::array<juce::Component*, 6>{ &tune_, &decay_, &tone_, &tuneWord_, &decayWord_, &toneWord_ })
        {
            c->setEnabled (sounds);
            c->setVisible (inKit_);
        }
        for (auto* c : std::array<juce::Component*, 14>{ &intToggle_, &midiToggle_, &level_, &pan_, &send_, &levelWord_,
                                                         &panWord_, &sendWord_, &solo_, &mute_, &out_, &outWord_,
                                                         &room_, &roomWord_ })
            c->setVisible (inKit_);
        out_.setEnabled (sounds);
        outWord_.setEnabled (sounds);
        room_.setEnabled (sounds && effects && room);
        roomWord_.setEnabled (sounds && effects && room);
        levelWord_.setEnabled (sounds);
        panWord_.setEnabled (sounds);
        sendWord_.setEnabled (sounds && effects);
        applyTexts();
        loading_ = false;
        repaint();
    }

    void applyTexts()
    {
        intToggle_.setButtonText (TRANS ("Int"));
        midiToggle_.setButtonText (TRANS ("MIDI"));
        intToggle_.setTooltip (hasVoice_ ? TRANS ("Play this pad with the internal sound")
                                         : TRANS ("This pad has no internal sound in this kit"));
        midiToggle_.setTooltip (TRANS ("Send this pad's notes as MIDI"));
        levelWord_.setText (TRANS ("Level"), juce::dontSendNotification);
        panWord_.setText (TRANS ("Pan"), juce::dontSendNotification);
        level_.setTooltip (TRANS ("Level of this pad in the internal sound; double-click for its default level"));
        pan_.setTooltip (TRANS ("Where this pad sits between the speakers; double-click for the centre"));
        sendWord_.setText (TRANS ("Rev"), juce::dontSendNotification);
        send_.setTooltip (TRANS ("How much of this pad goes to the reverb; double-click for none"));
        outWord_.setText (TRANS ("Out"), juce::dontSendNotification);
        out_.setTooltip (TRANS ("The plug-in output this pad plays on (its layer's output layout)"));
        roomWord_.setText (TRANS ("Room"), juce::dontSendNotification);
        room_.setTooltip (
            TRANS ("How much of this pad goes to the layout's shared room reverb; double-click for none"));
        tuneWord_.setText (TRANS ("Tune"), juce::dontSendNotification);
        decayWord_.setText (TRANS ("Decay"), juce::dontSendNotification);
        toneWord_.setText (TRANS ("Tone"), juce::dontSendNotification);
        tune_.setTooltip (
            TRANS ("Lower or higher than the sound as it comes; 50 is as it comes, double-click to go back"));
        decay_.setTooltip (
            TRANS ("Shorter or longer than the sound as it comes; 50 is as it comes, double-click to go back"));
        tone_.setTooltip (
            TRANS ("Darker or brighter than the sound as it comes; 50 is as it comes, double-click to go back"));
        solo_.setButtonText (TRANS ("Solo"));
        mute_.setButtonText (TRANS ("Mute"));
        solo_.setTooltip (TRANS ("Hear only the soloed pads, to listen to them. The MIDI is not changed."));
        mute_.setTooltip (
            TRANS ("Silence this pad's internal sound, to listen to the others. The MIDI is not changed."));
        sound_.setButtonText (TRANS ("Sound") + juce::String::fromUTF8 (" \xE2\x96\xBE"));
        sound_.setTooltip (hasVoice_ ? TRANS ("The sound of this pad: edit it, change it, or reset the pad")
                                     : TRANS ("This pad has no internal sound in this kit"));
    }

    void paint (juce::Graphics& g) override
    {
        const auto& theme = proc_.currentTheme();
        const auto bounds = getLocalBounds().toFloat();
        if (inKit_)
        {
            if (theme.style == "Metal")
            {
                // Brushed at 45 degrees, a little paler than the pad colour; the grain starts at the
                // panel's corner, so the cards read as cut from one sheet and scroll with it.
                const auto plate = dp::theme::toColour (theme.padColorRgba())
                                       .interpolatedWith (dp::theme::toColour (theme.textRgba()), 0.10f);
                dp::theme::paintBrushed (g, bounds, plate, 4.0f, dp::theme::kBrushAngle,
                                         juce::Point<float> ((float) -getX(), (float) -getY()));
            }
            else
            {
                g.setColour (dp::theme::toColour (theme.padColorRgba()));
                g.fillRoundedRectangle (bounds, 4.0f);
            }
            g.setColour (dp::theme::toColour (theme.textRgba()));
        }
        else // pale, disabled, with a border: a pad this kit does not play
        {
            g.setColour (dp::theme::toColour (theme.panelBgRgba()));
            g.fillRoundedRectangle (bounds, 4.0f);
            g.setColour (dp::theme::toColour (theme.widgetActiveRgba()));
            g.drawRoundedRectangle (bounds.reduced (0.5f), 4.0f, 1.0f);
        }
        // The name in the text colour, or the border colour on a pad this kit does not play (as set above).
        const auto nameColour = dp::theme::toColour (inKit_ ? theme.textRgba() : theme.widgetActiveRgba());
        if (inKit_)
        {
            // The hit light: dim at rest, the theme's hit colour when the pad is struck, fading back.
            const auto lit = dp::theme::toColour (theme.hitLightRgba());
            const auto c = lightCentre().toFloat();
            const float d = (float) lightDiameter();
            g.setColour (lit.withAlpha (0.22f + 0.78f * flash_));
            g.fillEllipse (c.x - d * 0.5f, c.y - d * 0.5f, d, d);
        }
        g.setColour (nameColour);
        g.setFont (dp::theme::font (kNameFont, juce::Font::bold));
        g.drawText (name_,
                    getLocalBounds()
                        .removeFromTop (kNameH)
                        .withTrimmedLeft (kLightX + lightDiameter() + 5)
                        .withTrimmedRight (6 + kSoundW + 4),
                    juce::Justification::centredLeft, true);
    }

    /**
     * How lit the hit light is.
     * @param level 0 at rest .. 1 just struck.
     */
    void setFlash (float level)
    {
        if (std::abs (level - flash_) < 0.01f) return;
        flash_ = level;
        repaint (juce::Rectangle<int> (0, 0, kLightX + lightDiameter() + 2, kNameH));
    }

    /**
     * Whether the song strikes this pad: a pad it never strikes is greyed (drawn faded, its
     * controls still usable), so the eye goes to the pads that play.
     * @param struck true when the song plays the pad.
     */
    void setStruck (bool struck)
    {
        setAlpha (struck ? 1.0f : kUnstruckAlpha);
        setHelpText (struck ? juce::String() : TRANS ("This song does not play this pad"));
    }

    /** How faded a pad the song never strikes is drawn. */
    static constexpr float kUnstruckAlpha = 0.45f;

    /** @return the light's size: 2 px smaller than the pad's name. */
    static constexpr int lightDiameter() { return (int) kNameFont - 2; }

    /** @return where the light's centre is on the card. */
    static juce::Point<int> lightCentre() { return { kLightX + lightDiameter() / 2, kNameH / 2 + 1 }; }

    void resized() override
    {
        // The name, the two switches side by side, then Level, Pan, the reverb send, the output and
        // the shared send, Tune, Decay and Tone, each with its word on the left and its value on the right.
        auto r = getLocalBounds().reduced (6, 2);
        sound_.setBounds (r.getRight() - kSoundW, r.getY() + 1, kSoundW, kNameH - 4);
        r.removeFromTop (kNameH - 2);
        auto switches = r.removeFromTop (kRowH);
        intToggle_.setBounds (switches.removeFromLeft (kSwitchW));
        switches.removeFromLeft (6);
        midiToggle_.setBounds (switches.removeFromLeft (kSwitchW + 8));
        r.removeFromTop (2);
        auto row = [&r] (juce::Label& word, juce::Slider& s) {
            auto line = r.removeFromTop (kRowH);
            word.setBounds (line.removeFromLeft (kWordW));
            s.setBounds (line);
        };
        row (levelWord_, level_);
        row (panWord_, pan_);
        row (sendWord_, send_);
        {
            auto line = r.removeFromTop (kRowH);
            outWord_.setBounds (line.removeFromLeft (kWordW));
            out_.setBounds (line.removeFromLeft (kOutW).reduced (0, 1));
        }
        row (roomWord_, room_);
        r.removeFromTop (3);
        row (tuneWord_, tune_);
        row (decayWord_, decay_);
        row (toneWord_, tone_);
        r.removeFromTop (3);
        auto buttons = r.removeFromTop (kRowH);
        const int half = (buttons.getWidth() - 6) / 2;
        solo_.setBounds (buttons.removeFromLeft (half));
        mute_.setBounds (buttons.removeFromRight (half));
    }

    /** The height a card needs for its rows. */
    static constexpr int kCardH = 4 + (22 - 2) + 20 + 2 + 20 + 20 + 20 + 20 + 20 + 3 + 20 + 20 + 20 + 3 + 20 + 4;

private:
    static constexpr int kNameH = 22;
    static constexpr float kNameFont = 12.0f;
    static constexpr int kLightX = 8;
    static constexpr int kRowH = 20;
    static constexpr int kSwitchW = 64; // the switch and its word, side by side
    static constexpr int kWordW = 36;   // "Level", "Pan"
    static constexpr int kValueW = 48;  // "-30 dB"
    static constexpr int kSoundW = 56;  // "Sound ▾" in the name row
    static constexpr int kOutW = 92;    // "Sortie 16" and its arrow

    void showSoundMenu()
    {
        juce::Component::SafePointer<PadCard> self (this);
        dp::theme::showMenu (soundMenu(), sound_, juce::PopupMenu::Options().withTargetComponent (&sound_),
                             [self] (int r) {
                                 if (self != nullptr) self->pickSoundMenu (r);
                             });
    }

    void commit()
    {
        if (loading_) return;
        // A pad with no voice shows "Int" off, but the project may want it on for another kit: keep what it said.
        const bool internal =
            hasVoice_ ? intToggle_.getToggleState() : proc_.padMix().pads[(std::size_t) piece_].internal;
        proc_.setPadMix (piece_,
                         { internal, midiToggle_.getToggleState(), (float) level_.getValue(), (float) pan_.getValue(),
                           (float) send_.getValue(), (float) tune_.getValue(), (float) decay_.getValue(),
                           (float) tone_.getValue() });
    }

    DrumPersonaProcessor& proc_;
    dp::Piece piece_;
    juce::String name_;
    bool inKit_{ false }, hasVoice_{ false }, loading_{ false };
    float flash_{ 0.0f };
    juce::ToggleButton intToggle_, midiToggle_;
    ValueSlider level_, pan_, send_, tune_, decay_, tone_, room_;
    juce::Label levelWord_, panWord_, sendWord_, tuneWord_, decayWord_, toneWord_, outWord_, roomWord_;
    juce::ComboBox out_;
    juce::TextButton solo_, mute_, sound_;
    juce::StringArray soundIds_; // the Change sound items, in menu order
};

// The main output, as a strip above the cards: No effect, compressor, reverb type, size and
// level, volume. Each control has its caption above it and writes the processor at once.
class MasterStrip : public juce::Component
{
public:
    explicit MasterStrip (DrumPersonaProcessor& proc) : proc_ (proc)
    {
        noEffect_.getProperties().set ("dpSwitch", true);
        noEffect_.setComponentID ("master.noEffect");
        noEffect_.onClick = [this] {
            commit();
            if (onNoEffectChanged) onNoEffectChanged();
        };
        addAndMakeVisible (noEffect_);

        type_.setComponentID ("master.type");
        type_.onChange = [this] {
            commit();
        };
        addAndMakeVisible (type_);

        setup (compressor_, "master.compressor", 0.0, 1.0, 0.01, 0.0);
        hundredsReadout (compressor_);
        setup (size_, "master.size", 0.0, 1.0, 0.01, 0.4);
        hundredsReadout (size_);
        setup (level_, "master.level", 0.0, 1.0, 0.01, 0.3);
        hundredsReadout (level_);
        setup (volume_, "master.volume", dp::synth::kMinMasterDb, dp::synth::kMaxMasterDb, 0.1, 0.0);
        volume_.textFromValueFunction = [] (double db) {
            return db <= dp::synth::kMinMasterDb ? juce::String ("off") : juce::String (juce::roundToInt (db)) + " dB";
        };
        volume_.valueFromTextFunction = [] (const juce::String& t) {
            return t.retainCharacters ("-0123456789.").getDoubleValue();
        };
        volume_.updateText(); // the box was written by setRange, before the formatter

        // Velocity min / max: the host parameters that bound how hard the kit is played, the MIDI
        // sent included; one value each (a two-value slider gives the keyboard and a screen
        // reader only its max: juce_Slider.cpp ValueInterface). Not effects: No effect leaves them.
        for (auto [s, id] : { std::pair<ValueSlider*, const char*>{ &velocityMin_, "master.velocityMin" },
                              { &velocityMax_, "master.velocityMax" } })
        {
            s->setComponentID (id);
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
            s->setWantsKeyboardFocus (true); // JUCE's Slider takes no focus by default (Slider::init)
            addAndMakeVisible (*s);
        }
        velocityMinAttach_ = std::make_unique<Attachment> (proc_.apvts, "powerMin", velocityMin_);
        velocityMaxAttach_ = std::make_unique<Attachment> (proc_.apvts, "powerMax", velocityMax_);

        for (auto* c : { &compressorWord_, &typeWord_, &sizeWord_, &levelWord_, &volumeWord_, &velocityMinWord_,
                         &velocityMaxWord_ })
        {
            c->setFont (dp::theme::font (11.0f));
            c->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (c);
        }
        applyTexts();
        load();
    }

    /** Called after No effect changes (the cards' sends follow it). */
    std::function<void()> onNoEffectChanged;

    /** Read the main output from the processor into the controls (no change is sent back). */
    void load()
    {
        loading_ = true;
        const auto m = proc_.master();
        noEffect_.setToggleState (m.noEffect, juce::dontSendNotification);
        type_.setSelectedId ((int) m.reverbType + 1, juce::dontSendNotification);
        compressor_.setValue (m.compressor, juce::dontSendNotification);
        size_.setValue (m.reverbSize, juce::dontSendNotification);
        level_.setValue (m.reverbLevel, juce::dontSendNotification);
        volume_.setValue (m.volumeDb, juce::dontSendNotification);
        const bool effects = ! m.noEffect; // off but in sight (SE-8.5)
        for (juce::Component* c : std::array<juce::Component*, 8>{
                 &compressor_, &type_, &size_, &level_, &compressorWord_, &typeWord_, &sizeWord_, &levelWord_ })
            c->setEnabled (effects);
        loading_ = false;
    }

    void applyTexts()
    {
        noEffect_.setButtonText (TRANS ("No effect"));
        noEffect_.setTooltip (
            TRANS ("No compressor and no reverb on the internal sound: leave the effects to your host. "
                   "The volume stays."));
        const int selected = type_.getSelectedId();
        type_.clear (juce::dontSendNotification);
        type_.addItem (TRANS ("Plate"), 1);
        type_.addItem (TRANS ("Room"), 2);
        type_.addItem (TRANS ("Hall"), 3);
        type_.setSelectedId (selected > 0 ? selected : 2, juce::dontSendNotification);
        type_.setTooltip (TRANS ("The kind of reverb"));
        compressorWord_.setText (TRANS ("Compressor"), juce::dontSendNotification);
        typeWord_.setText (TRANS ("Reverb"), juce::dontSendNotification);
        sizeWord_.setText (TRANS ("Size"), juce::dontSendNotification);
        levelWord_.setText (TRANS ("Reverb level"), juce::dontSendNotification);
        volumeWord_.setText (TRANS ("Volume"), juce::dontSendNotification);
        compressor_.setTooltip (TRANS ("Evens out the loud hits of the internal sound; 0 for none"));
        size_.setTooltip (TRANS ("How long the reverb rings"));
        level_.setTooltip (TRANS ("How much reverb joins the dry sound; each pad's Rev says how much of it is sent"));
        volume_.setTooltip (TRANS ("The volume of the internal sound; double-click for 0 dB"));
        velocityMinWord_.setText (TRANS ("Velocity min"), juce::dontSendNotification);
        velocityMaxWord_.setText (TRANS ("Velocity max"), juce::dontSendNotification);
        velocityMin_.setTitle (TRANS ("Velocity min"));
        velocityMax_.setTitle (TRANS ("Velocity max"));
        velocityMin_.setTooltip (TRANS ("The kit is never played softer than at this Power, the MIDI sent included; "
                                        "the drummer still chooses its notes with the real Power. Host-automatable."));
        velocityMax_.setTooltip (TRANS ("The kit is never played harder than at this Power, the MIDI sent included; "
                                        "the drummer still chooses its notes with the real Power. Host-automatable."));
    }

    void resized() override
    {
        // Eight equal columns, a caption above each control; No effect sits on the control line.
        auto r = getLocalBounds().reduced (0, 2);
        const int w = r.getWidth() / 8;
        auto column = [&r, w]() {
            return r.removeFromLeft (w).reduced (6, 0);
        };
        auto captioned = [] (juce::Rectangle<int> col, juce::Label& word, juce::Component& control) {
            word.setBounds (col.removeFromTop (16));
            control.setBounds (col.removeFromTop (22));
        };
        auto first = column();
        first.removeFromTop (16);
        noEffect_.setBounds (first.removeFromTop (22));
        captioned (column(), compressorWord_, compressor_);
        captioned (column(), typeWord_, type_);
        captioned (column(), sizeWord_, size_);
        captioned (column(), levelWord_, level_);
        captioned (column(), volumeWord_, volume_);
        captioned (column(), velocityMinWord_, velocityMin_);
        captioned (column(), velocityMaxWord_, velocityMax_);
    }

    /** The height the strip needs. */
    static constexpr int kStripH = 2 + 16 + 22 + 2;

private:
    void setup (juce::Slider& s, const char* id, double lo, double hi, double step, double reset)
    {
        s.setComponentID (id);
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
        s.setRange (lo, hi, step);
        s.setDoubleClickReturnValue (true, reset);
        s.onValueChange = [this] {
            commit();
        };
        addAndMakeVisible (s);
    }

    void commit()
    {
        if (loading_) return;
        dp::synth::MasterSettings m;
        m.noEffect = noEffect_.getToggleState();
        m.compressor = (float) compressor_.getValue();
        m.reverbType = (dp::synth::ReverbType) std::max (0, type_.getSelectedId() - 1);
        m.reverbSize = (float) size_.getValue();
        m.reverbLevel = (float) level_.getValue();
        m.volumeDb = (float) volume_.getValue();
        proc_.setMaster (m);
        load(); // the enabled states follow No effect
    }

    DrumPersonaProcessor& proc_;
    bool loading_{ false };
    juce::ToggleButton noEffect_;
    juce::ComboBox type_;
    ValueSlider compressor_, size_, level_, volume_;
    juce::Label compressorWord_, typeWord_, sizeWord_, levelWord_, volumeWord_;
    ValueSlider velocityMin_, velocityMax_;
    juce::Label velocityMinWord_, velocityMaxWord_;
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<Attachment> velocityMinAttach_, velocityMaxAttach_; // after their sliders: they go first
};

class MixerPanel : public juce::Component
{
public:
    explicit MixerPanel (DrumPersonaProcessor& proc) : strip_ (proc)
    {
        addAndMakeVisible (strip_);
        strip_.onNoEffectChanged = [this] {
            load();
        }; // the sends follow No effect
        for (int i = 0; i < dp::kNumPieces; ++i)
        {
            cards_[(std::size_t) i] = std::make_unique<PadCard> (proc, (dp::Piece) i);
            cards_[(std::size_t) i]->onOpenSound = [this] (dp::Piece p) {
                if (onOpenSound) onOpenSound (p);
            };
            addAndMakeVisible (*cards_[(std::size_t) i]);
            cards_[(std::size_t) i]->setVisible (i < shown_);
        }
    }

    /**
     * Show the first `count` cards (the drum pads, and the percussion slots after them with
     * Show percussion); the others are hidden and take no place.
     * @param count how many cards, held to 0..dp::kNumPieces.
     */
    void setShownCards (int count)
    {
        shown_ = juce::jlimit (0, dp::kNumPieces, count);
        for (int i = 0; i < dp::kNumPieces; ++i) cards_[(std::size_t) i]->setVisible (i < shown_);
        resized();
    }

    /** The height the strip takes above the cards. */
    static constexpr int kStripH = MasterStrip::kStripH + 6;

    /** Called with the pad whose Sound button was pressed. */
    std::function<void (dp::Piece)> onOpenSound;

    /**
     * Show the kit's pads.
     * @param kit the kit in effect.
     * @param name a pad's name on its card.
     */
    void setKit (const dp::KitDef& kit, const std::function<juce::String (dp::Piece)>& name)
    {
        strip_.load(); // a project load changes the kit and the main output together
        for (int i = 0; i < dp::kNumPieces; ++i)
        {
            const auto* pad = dp::findKitPiece (kit, (dp::Piece) i);
            cards_[(std::size_t) i]->setPad (name ((dp::Piece) i), pad != nullptr,
                                             pad != nullptr && ! pad->voicePatch.empty());
        }
    }

    /**
     * Light the cards whose pads were struck.
     * @param levels one level per piece, 0..1 (the editor's pad flash).
     */
    void setFlash (const std::array<float, (std::size_t) dp::kNumPieces>& levels)
    {
        for (std::size_t i = 0; i < cards_.size(); ++i) cards_[i]->setFlash (levels[i]);
    }

    /**
     * Grey the cards of the pads the song never strikes.
     * @param pads one bit per piece: the pads the song strikes (DrumPersonaProcessor::songPads).
     */
    void setSongPads (const std::bitset<dp::kNumPieces>& pads)
    {
        for (std::size_t i = 0; i < cards_.size(); ++i) cards_[i]->setStruck (pads.test (i));
    }

    /** Read the main output and every card's mix again (a project was loaded, No effect changed). */
    void load()
    {
        strip_.load();
        for (auto& c : cards_) c->load();
    }

    /** Re-translate the words (the language changed). */
    void applyTexts()
    {
        strip_.applyTexts();
        for (auto& c : cards_) c->applyTexts();
    }

    /** @return the cards, in piece order. */
    int numCards() const { return (int) cards_.size(); }

    void resized() override
    {
        // The pad grid's columns (PluginEditor paintPads / padClicked): 6 columns, 4 px gaps, so a card is
        // where its pad is; a card is taller than a pad, so the band grows in mixer mode.
        auto grid = getLocalBounds();
        strip_.setBounds (grid.removeFromTop (kStripH).withTrimmedBottom (6));
        constexpr int cols = 6, gap = 4;
        const int rows = (shown_ + cols - 1) / cols;
        const int cw = (grid.getWidth() - gap * (cols - 1)) / cols;
        const int ch = std::min (PadCard::kCardH, (grid.getHeight() - gap * (rows - 1)) / rows);
        if (cw <= 0 || ch <= 0) return;
        for (int i = 0; i < shown_; ++i)
            cards_[(std::size_t) i]->setBounds (grid.getX() + (i % cols) * (cw + gap),
                                                grid.getY() + (i / cols) * (ch + gap), cw, ch);
    }

private:
    MasterStrip strip_;
    std::array<std::unique_ptr<PadCard>, (std::size_t) dp::kNumPieces> cards_;
    int shown_{ dp::kNumDrumPieces }; // the cards shown: the drum pads, the slots with Show percussion
};

} // namespace dp::ui
