// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "GroupedPicker.h"
#include "HoverTip.h"
#include "Localisation.h"
#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "Readout.h"
#include "Theme.h"
#include "dp_synth/fm_engine.hpp"
#include "dp_synth/patch_edit.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include "ValueSlider.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <vector>

// The sound editor (SE-17): a window of its own for the sound of one pad. Every
// parameter of the patch's engine is a slider, generated from the engine's table
// (dp::synth::paramsOf), never written by hand here; this file only says where a
// parameter sits and what it is called. A shipped sound becomes the pad's own copy
// at the first change (decision 3b), and every change is written at once.

namespace dp::ui
{

/** What a parameter is called on screen, and what its tooltip says. */
struct ParamText
{ juce::String word, tip; };

/**
 * The word and tooltip of a parameter of any engine.
 * @param name the parameter's name in its patch ("op3_eg_r2", "macro_tune").
 * @return its texts, translated.
 */
inline ParamText paramText (const std::string& full)
{
    using dp::plug::fillIn;
    std::string name = full;
    if (name.size() > 4 && name[0] == 'o' && name[1] == 'p' && name[3] == '_') name = name.substr (4); // opN_ ...
    const auto rateOrLevel = [] (const std::string& n, const char* prefix) -> int {
        const auto p = std::string (prefix);
        return n.rfind (p, 0) == 0 && n.size() == p.size() + 1 ? n.back() - '0' : 0;
    };
    if (const int k = rateOrLevel (name, "pitch_eg_r"))
        return { "R" + juce::String (k),
                 fillIn (TRANS ("Pitch envelope rate %1: how fast the pitch moves to level %1"),
                         { juce::String (k) }) };
    if (const int k = rateOrLevel (name, "pitch_eg_l"))
        return { "L" + juce::String (k),
                 fillIn (TRANS ("Pitch envelope level %1: 50 is the note itself"), { juce::String (k) }) };
    if (const int k = rateOrLevel (name, "eg_r"))
        return { "R" + juce::String (k),
                 fillIn (TRANS ("Envelope rate %1: how fast it moves to level %1 (99 is at once)"),
                         { juce::String (k) }) };
    if (const int k = rateOrLevel (name, "eg_l"))
        return { "L" + juce::String (k),
                 fillIn (TRANS ("Envelope level %1: 0 is silent, 99 is full"), { juce::String (k) }) };

    struct Entry
    {
        const char* name;
        const char* word;
        const char* tip;
    };
    static const Entry entries[] = {
        { "macro_level", NEEDS_TRANS ("Level"), NEEDS_TRANS ("How loud the sound is; 50 is as it is made") },
        { "macro_tune", NEEDS_TRANS ("Tune"), NEEDS_TRANS ("The pitch of the sound") },
        { "macro_decay", NEEDS_TRANS ("Decay"), NEEDS_TRANS ("How long the sound rings") },
        { "macro_tone", NEEDS_TRANS ("Tone"), NEEDS_TRANS ("Darker or brighter") },
        { "output_level", NEEDS_TRANS ("Level"),
          NEEDS_TRANS ("The operator's level: how loud for a carrier, how bright for a modulator") },
        { "velocity_sens", NEEDS_TRANS ("Velocity"),
          NEEDS_TRANS ("How much a harder hit raises this operator (0 to 7)") },
        { "osc_mode", NEEDS_TRANS ("Fixed"), NEEDS_TRANS ("0: the frequency follows the note; 1: a fixed frequency") },
        { "freq_coarse", NEEDS_TRANS ("Coarse"),
          NEEDS_TRANS ("The frequency ratio, or the range of a fixed frequency") },
        { "freq_fine", NEEDS_TRANS ("Fine"), NEEDS_TRANS ("A finer step of the frequency") },
        { "detune", NEEDS_TRANS ("Detune"), NEEDS_TRANS ("A slight detune; 7 is none") },
        { "kbd_break_point", NEEDS_TRANS ("Break point"),
          NEEDS_TRANS ("The key where the keyboard level scaling starts") },
        { "kbd_left_depth", NEEDS_TRANS ("Left depth"),
          NEEDS_TRANS ("How much the level changes below the break point") },
        { "kbd_right_depth", NEEDS_TRANS ("Right depth"),
          NEEDS_TRANS ("How much the level changes above the break point") },
        { "kbd_left_curve", NEEDS_TRANS ("Left curve"), NEEDS_TRANS ("The shape of the level change (0 to 3)") },
        { "kbd_right_curve", NEEDS_TRANS ("Right curve"), NEEDS_TRANS ("The shape of the level change (0 to 3)") },
        { "kbd_rate_scaling", NEEDS_TRANS ("Rate scaling"),
          NEEDS_TRANS ("Higher notes make the envelope faster (0 to 7)") },
        { "amp_mod_sens", NEEDS_TRANS ("Amp mod"),
          NEEDS_TRANS ("How much the LFO moves this operator's level (0 to 3)") },
        { "algorithm", NEEDS_TRANS ("Algorithm"), NEEDS_TRANS ("How the six operators are wired (1 to 32)") },
        { "feedback", NEEDS_TRANS ("Feedback"), NEEDS_TRANS ("Operator 6 fed back into itself: 7 is close to noise") },
        { "osc_key_sync", NEEDS_TRANS ("Key sync"),
          NEEDS_TRANS ("1: every hit starts the operators at the same point") },
        { "transpose", NEEDS_TRANS ("Transpose"), NEEDS_TRANS ("Moves the note, in semitones; 24 is none") },
        { "note", NEEDS_TRANS ("Note"), NEEDS_TRANS ("The note a hit plays; 60 is middle C") },
        { "lfo_speed", NEEDS_TRANS ("Speed"), NEEDS_TRANS ("Kept for DX7 banks: a drum hit does not play the LFO") },
        { "lfo_delay", NEEDS_TRANS ("Delay"), NEEDS_TRANS ("Kept for DX7 banks: a drum hit does not play the LFO") },
        { "lfo_pitch_mod_depth", NEEDS_TRANS ("Pitch depth"),
          NEEDS_TRANS ("Kept for DX7 banks: a drum hit does not play the LFO") },
        { "lfo_amp_mod_depth", NEEDS_TRANS ("Amp depth"),
          NEEDS_TRANS ("Kept for DX7 banks: a drum hit does not play the LFO") },
        { "lfo_key_sync", NEEDS_TRANS ("LFO sync"),
          NEEDS_TRANS ("Kept for DX7 banks: a drum hit does not play the LFO") },
        { "lfo_wave", NEEDS_TRANS ("Wave"), NEEDS_TRANS ("Kept for DX7 banks: a drum hit does not play the LFO") },
        { "pitch_mod_sens", NEEDS_TRANS ("Pitch mod"),
          NEEDS_TRANS ("Kept for DX7 banks: a drum hit does not play the LFO") },
    };
    for (const auto& e : entries)
        if (name == e.name) return { TRANS (e.word), TRANS (e.tip) };
    return { juce::String (full), {} };
}

/** A DX7-style envelope drawn from its four rates and four levels (0..99). */
class EnvelopeView : public juce::Component
{
public:
    /**
     * @param rates the four rates, 99 = at once.
     * @param levels the four levels, 99 = full.
     * @param colour the line.
     */
    void set (const std::array<float, 4>& rates, const std::array<float, 4>& levels, juce::Colour colour)
    {
        rates_ = rates;
        levels_ = levels;
        colour_ = colour;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        // Each segment is longer for a slower rate; the line ends at the release level.
        const auto b = getLocalBounds().toFloat().reduced (1.0f);
        juce::Path p;
        float x = 0.0f;
        p.startNewSubPath (b.getX(), b.getBottom() - b.getHeight() * levels_[3] / 99.0f);
        for (int i = 0; i < 4; ++i)
        {
            x += 2.0f + (99.0f - rates_[(std::size_t) i]) * 0.6f;
            p.lineTo (b.getX() + std::min (100.0f, x) * b.getWidth() / 100.0f,
                      b.getBottom() - b.getHeight() * levels_[(std::size_t) i] / 99.0f);
        }
        g.setColour (colour_);
        g.strokePath (p, juce::PathStrokeType (1.5f));
    }

private:
    std::array<float, 4> rates_{ 99, 99, 99, 99 }, levels_{ 99, 99, 99, 0 };
    juce::Colour colour_{ juce::Colours::white };
};

/** One parameter: its word on the left, a slider, its value on the right. */
class ParamSlider : public juce::Component
{
public:
    /**
     * @param spec the parameter.
     * @param wordWidth the room for its word.
     * @param valueWidth the room for its value.
     */
    ParamSlider (const dp::synth::ParamSpec& spec, int wordWidth, int valueWidth = 30)
        : spec_ (spec), wordWidth_ (wordWidth)
    {
        const auto text = paramText (spec.name);
        word_.setText (text.word, juce::dontSendNotification);
        word_.setFont (dp::theme::font (10.5f));
        word_.setBorderSize ({ 0, 1, 0, 1 }); // a short word ("R1") keeps its letters
        word_.setMinimumHorizontalScale (0.8f);
        word_.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (word_);
        slider_.setComponentID ("param." + juce::String (spec.name));
        slider_.setSliderStyle (juce::Slider::LinearHorizontal);
        slider_.setTextBoxStyle (juce::Slider::TextBoxRight, false, valueWidth, 16);
        slider_.setRange (spec.min, spec.max, spec.whole ? 1.0 : 0.01);
        slider_.setDoubleClickReturnValue (true, spec.def);
        if (! spec.whole) hundredsReadout (slider_); // 0..100 like every other 0..1 control
        slider_.setTooltip (text.tip.isEmpty() ? text.word
                                               : text.tip + "\n" + TRANS ("Double-click for the default value."));
        slider_.onValueChange = [this] {
            if (onChange) onChange (spec_, (float) slider_.getValue());
        };
        addAndMakeVisible (slider_);
    }

    /** Called with the parameter and its new value when the user moves it. */
    std::function<void (const dp::synth::ParamSpec&, float)> onChange;

    /** @return the parameter. */
    const dp::synth::ParamSpec& spec() const { return spec_; }

    /**
     * Show a value without sending it back.
     * @param v the value.
     */
    void show (float v) { slider_.setValue (v, juce::dontSendNotification); }

    /**
     * Mark the parameter as changed since the window opened: its word turns bold in the accent colour.
     * @param changed whether it differs.
     * @param accent the theme's accent.
     * @param text the theme's text colour.
     */
    void setChanged (bool changed, juce::Colour accent, juce::Colour text)
    {
        word_.setFont (dp::theme::font (10.5f, changed ? juce::Font::bold : juce::Font::plain));
        word_.setColour (juce::Label::textColourId, changed ? accent : text.withAlpha (0.75f));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        word_.setBounds (r.removeFromLeft (wordWidth_));
        slider_.setBounds (r);
    }

private:
    dp::synth::ParamSpec spec_;
    int wordWidth_;
    juce::Label word_;
    ValueSlider slider_;
};

/**
 * The parameters of one FM patch: the voice, its pitch envelope, the sound macros and the LFO
 * on top, then the six operators side by side. Its height follows from its rows (heightFor).
 */
class SoundBody : public juce::Component
{
public:
    static constexpr int kRowH = 18;

    /** Called when the user moves a parameter. */
    std::function<void (const dp::synth::ParamSpec&, float)> onChange;

    /**
     * Build the controls for a patch.
     * @param patch the patch shown.
     * @param theme the colours.
     */
    void build (const dp::PatchDef& patch, const dp::ThemeDef& theme)
    {
        boxes_.clear();
        params_.clear();
        envelopes_.clear();
        envViews_.clear();
        labels_.clear();
        removeAllChildren();
        accent_ = dp::theme::toColour (theme.accentRgba());
        text_ = dp::theme::toColour (theme.textRgba());
        carrier_ = dp::theme::toColour (theme.hitLightRgba());
        fm_ = patch.engine == dp::EngineKind::Fm;
        const auto specs = dp::synth::paramsOf (patch);
        if (specs.empty()) return; // no sound, or an engine not built: nothing to edit
        auto param = [&] (const std::string& name, int wordWidth) -> ParamSlider* {
            for (const auto& s : specs)
                if (s.name == name)
                {
                    // A half-width parameter (R1, L2) has a short word: a narrower value box too.
                    params_.push_back (std::make_unique<ParamSlider> (s, wordWidth, wordWidth < 30 ? 22 : 30));
                    auto* p = params_.back().get();
                    p->onChange = [this] (const dp::synth::ParamSpec& sp, float v) {
                        if (onChange) onChange (sp, v);
                    };
                    addAndMakeVisible (*p);
                    return p;
                }
            return nullptr;
        };
        auto title = [&] (const juce::String& t, bool bold) -> juce::Label* {
            labels_.push_back (std::make_unique<juce::Label> (juce::String(), t));
            auto* l = labels_.back().get();
            l->setFont (dp::theme::font (bold ? 11.5f : 9.5f, bold ? juce::Font::bold : juce::Font::plain));
            l->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (*l);
            return l;
        };
        // FM: the voice, its pitch envelope, the macros, the LFO.
        {
            Box& b = newBox (title (TRANS ("Voice"), true));
            for (const char* n : { "algorithm", "feedback", "note", "transpose", "osc_key_sync" })
                b.items.push_back ({ param (n, 62), true, false });
        }
        {
            Box& b = newBox (title (TRANS ("Pitch envelope"), true));
            b.items.push_back ({ newEnvelope ("pitch_eg_"), true, false, 2 });
            for (const char* n : { "pitch_eg_r1", "pitch_eg_r2", "pitch_eg_r3", "pitch_eg_r4", "pitch_eg_l1",
                                   "pitch_eg_l2", "pitch_eg_l3", "pitch_eg_l4" })
                b.items.push_back ({ param (n, 16), false, false });
        }
        {
            Box& b = newBox (title (TRANS ("Quick settings"), true));
            for (const char* n : { "macro_level", "macro_tune", "macro_decay", "macro_tone" })
                b.items.push_back ({ param (n, 52), true, false });
        }
        {
            Box& b = newBox (title (TRANS ("LFO (not heard on a hit)"), true));
            for (const char* n : { "lfo_speed", "lfo_delay", "lfo_pitch_mod_depth", "lfo_amp_mod_depth", "lfo_key_sync",
                                   "lfo_wave", "pitch_mod_sens" })
                b.items.push_back ({ param (n, 62), true, false });
        }
        // The six operators, side by side (decision 2a).
        const int algorithm = (int) dp::synth::paramValue (patch, { "algorithm", 1, 32, 1, true });
        for (int op = 1; op <= 6; ++op)
        {
            const auto o = "op" + std::to_string (op) + "_";
            const bool carries = dp::synth::fmIsCarrier (algorithm, op);
            auto* head =
                title (dp::plug::fillIn (TRANS ("Op %1"), { juce::String (op) }) + juce::String::fromUTF8 (" \xC2\xB7 ")
                           + (carries ? TRANS ("carrier") : TRANS ("modulator")),
                       true);
            Box& b = newBox (head);
            b.row = 1;
            b.edge = carries ? carrier_ : accent_; // the words say it too: not the colour alone
            for (const char* n : { "output_level", "velocity_sens" })
                b.items.push_back ({ param (o + n, 52), true, false });
            b.items.push_back ({ title (TRANS ("Frequency"), false), true, false });
            for (const char* n : { "osc_mode", "freq_coarse", "freq_fine", "detune" })
                b.items.push_back ({ param (o + n, 52), true, false });
            b.items.push_back ({ title (TRANS ("Envelope"), false), true, false });
            b.items.push_back ({ newEnvelope (o + "eg_"), true, false, 2 });
            for (const char* n : { "eg_r1", "eg_r2", "eg_r3", "eg_r4", "eg_l1", "eg_l2", "eg_l3", "eg_l4" })
                b.items.push_back ({ param (o + n, 16), false, false });
            b.items.push_back ({ title (TRANS ("Keyboard and modulation"), false), true, true });
            for (const char* n : { "kbd_break_point", "kbd_left_depth", "kbd_right_depth", "kbd_left_curve",
                                   "kbd_right_curve", "kbd_rate_scaling", "amp_mod_sens" })
                b.items.push_back ({ param (o + n, 62), true, true });
        }
        refresh (patch);
    }

    /**
     * Show the rare parameters (keyboard and modulation) or fold them away.
     * @param shown whether to show them.
     */
    void setRareShown (bool shown)
    {
        rareShown_ = shown;
        resized();
    }

    /**
     * Show a patch's values (the controls stay), and mark what differs from `original`.
     * @param patch the values.
     * @param original the patch as the window first showed it.
     */
    void refresh (const dp::PatchDef& patch, const dp::PatchDef* original = nullptr)
    {
        for (auto& p : params_)
        {
            const float v = dp::synth::paramValue (patch, p->spec());
            p->show (v);
            p->setChanged (original != nullptr && std::abs (v - dp::synth::paramValue (*original, p->spec())) > 1e-4f,
                           accent_, text_);
        }
        for (auto& e : envelopes_)
        {
            std::array<float, 4> rates{}, levels{};
            for (int i = 0; i < 4; ++i)
            {
                rates[(std::size_t) i] =
                    dp::synth::paramValue (patch, { e.prefix + "r" + std::to_string (i + 1), 0, 99, 99, true });
                levels[(std::size_t) i] =
                    dp::synth::paramValue (patch,
                                           { e.prefix + "l" + std::to_string (i + 1), 0, 99,
                                             e.prefix == "pitch_eg_" ? 50.0f : (i == 3 ? 0.0f : 99.0f), true });
            }
            e.view->set (rates, levels, accent_);
        }
    }

    /** @return the least width the controls stay readable at: six operator columns for FM. */
    int minimumWidth() const { return fm_ ? 900 : 360; }

    /**
     * The height the body needs at a width.
     * @param width the width.
     * @return the height.
     */
    int heightFor (int width) const
    {
        juce::ignoreUnused (width);
        int total = 0;
        for (int row = 0; row <= 1; ++row)
        {
            int h = 0;
            for (const auto& b : boxes_)
                if (b.row == row) h = std::max (h, boxHeight (b));
            if (h > 0) total += h + kGap;
        }
        return total;
    }

    void resized() override
    {
        // Row 0: the voice boxes, side by side; row 1: the six operators.
        int y = 0;
        for (int row = 0; row <= 1; ++row)
        {
            std::vector<Box*> inRow;
            for (auto& b : boxes_)
                if (b.row == row) inRow.push_back (&b);
            if (inRow.empty()) continue;
            const int n = (int) inRow.size();
            const int w = (getWidth() - kGap * (n - 1)) / n;
            int h = 0;
            for (auto* b : inRow) h = std::max (h, boxHeight (*b));
            for (int i = 0; i < n; ++i)
            {
                inRow[(std::size_t) i]->area = { i * (w + kGap), y, w, h };
                layoutBox (*inRow[(std::size_t) i]);
            }
            y += h + kGap;
        }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        for (const auto& b : boxes_)
        {
            auto r = b.area.toFloat().reduced (0.5f);
            g.setColour (text_.withAlpha (0.06f));
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (text_.withAlpha (0.25f));
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
            if (! b.edge.isTransparent())
            {
                g.setColour (b.edge);
                g.fillRect (r.removeFromTop (3.0f).reduced (3.0f, 0.0f));
            }
        }
    }

private:
    static constexpr int kGap = 6;
    struct Item
    {
        juce::Component* c;
        bool full; // the whole width of the box, or half (two per row)
        bool rare; // folded away unless the rare parameters are shown
        int rows{ 1 }; // how many rows high (an envelope drawing takes two)
    };
    struct Box
    {
        juce::Label* title;
        std::vector<Item> items;
        int row{ 0 };
        juce::Colour edge{ juce::Colours::transparentBlack };
        juce::Rectangle<int> area;
    };
    struct Envelope
    {
        std::string prefix;
        EnvelopeView* view;
    };

    Box& newBox (juce::Label* title)
    {
        boxes_.push_back ({ title, {}, 0, juce::Colours::transparentBlack, {} });
        return boxes_.back();
    }

    juce::Component* newEnvelope (const std::string& prefix)
    {
        envViews_.push_back (std::make_unique<EnvelopeView>());
        auto* v = envViews_.back().get();
        addAndMakeVisible (*v);
        envelopes_.push_back ({ prefix, v });
        return v;
    }

    /** @return how many rows a box's shown items take. */
    int rowsOf (const Box& b) const
    {
        int rows = 0, half = 0;
        for (const auto& it : b.items)
        {
            if (it.c == nullptr || (it.rare && ! rareShown_)) continue;
            if (it.full)
            {
                rows += (half + 1) / 2 + it.rows; // a half row left open, then this one
                half = 0;
            }
            else
                ++half;
        }
        return rows + (half + 1) / 2;
    }

    int boxHeight (const Box& b) const { return 22 + rowsOf (b) * kRowH + 6; }

    void layoutBox (Box& b)
    {
        auto r = b.area.reduced (6, 4);
        b.title->setBounds (r.removeFromTop (18));
        const int halfW = (r.getWidth() - 6) / 2;
        int col = 0;
        juce::Rectangle<int> line;
        for (const auto& it : b.items)
        {
            if (it.c == nullptr) continue;
            const bool hidden = it.rare && ! rareShown_;
            it.c->setVisible (! hidden);
            if (hidden) continue;
            if (it.full)
            {
                if (col == 1) col = 0; // a half row left open
                it.c->setBounds (r.removeFromTop (kRowH * it.rows));
                continue;
            }
            if (col == 0) line = r.removeFromTop (kRowH);
            it.c->setBounds (col == 0 ? line.withWidth (halfW) : line.withTrimmedLeft (halfW + 6));
            col = 1 - col;
        }
    }

    std::vector<Box> boxes_;
    std::vector<std::unique_ptr<ParamSlider>> params_;
    std::vector<std::unique_ptr<EnvelopeView>> envViews_;
    std::vector<Envelope> envelopes_;
    std::vector<std::unique_ptr<juce::Label>> labels_;
    juce::Colour accent_, text_, carrier_;
    bool fm_{ false }, rareShown_{ false };
};

/** The sound of one pad: which patch it plays, what to do with it, and all its parameters. */
class SoundEditorPanel : public juce::Component, private juce::Timer
{
public:
    /**
     * @param proc the processor.
     * @param labelOf a pad's name on screen.
     */
    SoundEditorPanel (DrumPersonaProcessor& proc, std::function<juce::String (dp::Piece)> labelOf)
        : proc_ (proc), labelOf_ (std::move (labelOf))
    {
        patchBox_.setComponentID ("sound.patch");
        patchBox_.onChange = [this] {
            pickPatch();
        };
        addAndMakeVisible (patchBox_);
        const std::pair<juce::TextButton*, const char*> buttons[] = {
            { &listen_, "sound.listen" }, { &new_, "sound.new" },
            { &import_, "sound.import" }, { &duplicate_, "sound.duplicate" },
            { &rename_, "sound.rename" }, { &delete_, "sound.delete" },
            { &rare_, "sound.rare" }
        };
        for (auto [b, id] : buttons)
        {
            b->setComponentID (id);
            addAndMakeVisible (b);
        }
        rare_.setClickingTogglesState (true);
        // Solo and Mute, as on the pad's card: listening only, the MIDI is not changed.
        for (auto [b, id] : { std::pair{ &solo_, "sound.solo" }, std::pair{ &mute_, "sound.mute" } })
        {
            b->setComponentID (id);
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        solo_.onClick = [this] {
            proc_.setPadSolo (piece_, solo_.getToggleState());
            if (onListenChanged) onListenChanged();
        };
        mute_.onClick = [this] {
            proc_.setPadMute (piece_, mute_.getToggleState());
            if (onListenChanged) onListenChanged();
        };
        listen_.onClick = [this] {
            if (repeating_) // Stop
            {
                stopRepeat();
                return;
            }
            proc_.auditionPiece ((int) piece_);
            if (repeatSeconds() > 0)
            {
                repeating_ = true;
                nextHitMs_ = juce::Time::getMillisecondCounterHiRes() + repeatSeconds() * 1000.0;
                refreshListen();
            }
        };
        // The repeat: No repeat, or every 1 to 3 s (listening only, not kept with the project).
        repeat_.setComponentID ("sound.repeat");
        repeat_.onChange = [this] {
            if (! repeating_) return;
            if (repeatSeconds() == 0)
                stopRepeat();
            else
                nextHitMs_ = juce::Time::getMillisecondCounterHiRes() + repeatSeconds() * 1000.0;
        };
        addAndMakeVisible (repeat_);
        new_.onClick = [this] {
            newMenu();
        };
        import_.onClick = [this] {
            chooseSysex();
        };
        duplicate_.onClick = [this] {
            const auto p = proc_.padPatch (piece_);
            if (p) proc_.duplicatePadPatch (piece_, copyName (*p));
            rebuild();
        };
        rename_.onClick = [this] {
            askRename();
        };
        delete_.onClick = [this] {
            askDelete();
        };
        rare_.onClick = [this] {
            body_.setRareShown (rare_.getToggleState());
            layoutBody();
        };
        for (auto* l : { &banner_, &info_ })
        {
            l->setFont (dp::theme::font (11.0f));
            addAndMakeVisible (l);
        }
        body_.onChange = [this] (const dp::synth::ParamSpec& spec, float v) {
            proc_.editPadPatch (piece_, [&] (dp::PatchDef& p) { dp::synth::setParam (p, spec, v); }, copyNameNow());
            afterEdit();
        };
        view_.setViewedComponent (&body_, false);
        view_.setScrollBarsShown (true, true);
        addAndMakeVisible (view_);
        tip_.attachTo (*this);
        applyTexts();
        startTimerHz (50); // also the repeat's clock: a hit lands within 20 ms of its time
    }

    ~SoundEditorPanel() override { view_.setViewedComponent (nullptr, false); }

    /**
     * Show the sound of a pad.
     * @param piece the pad.
     */
    void setPad (dp::Piece piece)
    {
        piece_ = piece;
        rebuild();
    }

    /** @return the pad shown. */
    dp::Piece pad() const { return piece_; }

    /** Called after Solo or Mute changed here (the mixer's card shows the same). */
    std::function<void()> onListenChanged;

    /** Stop the repeat (the window closed, or Stop was pressed). */
    void stopRepeat()
    {
        repeating_ = false;
        refreshListen();
    }

    /** @return whether the pad is being played again and again. */
    bool isRepeating() const { return repeating_; }

    void visibilityChanged() override
    {
        if (! isShowing()) stopRepeat();
    }

    void applyTexts()
    {
        const int selected = repeat_.getSelectedId();
        repeat_.clear (juce::dontSendNotification);
        repeat_.addItem (TRANS ("No repeat"), 1);
        for (int s = 1; s <= 3; ++s)
            repeat_.addItem (dp::plug::fillIn (TRANS ("Repeat every %1 s"), { juce::String (s) }), s + 1);
        repeat_.setSelectedId (selected > 0 ? selected : 1, juce::dontSendNotification);
        repeat_.setTooltip (TRANS ("Listen plays the pad once, or again and again at this interval"));
        refreshListen();
        new_.setButtonText (TRANS ("New"));
        new_.setTooltip (TRANS ("A new FM sound for this pad, from a plain sine"));
        import_.setButtonText (TRANS ("Import .syx") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        import_.setTooltip (TRANS ("Add the sounds of a DX7 bank (.syx file, as Dexed reads) to your sounds"));
        duplicate_.setButtonText (TRANS ("Duplicate"));
        duplicate_.setTooltip (TRANS ("Make a copy of this sound for this pad"));
        rename_.setButtonText (TRANS ("Rename"));
        delete_.setButtonText (TRANS ("Delete"));
        rare_.setButtonText (TRANS ("Keyboard and modulation"));
        rare_.setTooltip (TRANS ("Show or hide the keyboard and modulation settings of every operator"));
        solo_.setButtonText (TRANS ("Solo"));
        mute_.setButtonText (TRANS ("Mute"));
        solo_.setTooltip (TRANS ("Hear only the soloed pads, to listen to them. The MIDI is not changed."));
        mute_.setTooltip (
            TRANS ("Silence this pad's internal sound, to listen to the others. The MIDI is not changed."));
        patchBox_.setTooltip (TRANS ("The sound this pad plays"));
        refreshHeader();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (24);
        delete_.setBounds (top.removeFromRight (84));
        top.removeFromRight (4);
        rename_.setBounds (top.removeFromRight (84));
        top.removeFromRight (4);
        duplicate_.setBounds (top.removeFromRight (90));
        top.removeFromRight (4);
        new_.setBounds (top.removeFromRight (70));
        top.removeFromRight (4);
        mute_.setBounds (top.removeFromRight (56));
        top.removeFromRight (4);
        solo_.setBounds (top.removeFromRight (56));
        top.removeFromRight (4);
        listen_.setBounds (top.removeFromRight (90));
        top.removeFromRight (8);
        patchBox_.setBounds (top.removeFromLeft (std::min (top.getWidth(), 260))); // the patch name takes what is left
        r.removeFromTop (4);
        auto second = r.removeFromTop (20);
        rare_.setBounds (second.removeFromRight (200));
        second.removeFromRight (8);
        import_.setBounds (second.removeFromRight (100));
        second.removeFromRight (8);
        repeat_.setBounds (second.removeFromRight (160));
        info_.setBounds (second.removeFromLeft (220));
        banner_.setBounds (second.withTrimmedLeft (8));
        r.removeFromTop (4);
        view_.setBounds (r);
        layoutBody();
    }

    void paint (juce::Graphics& g) override
    { g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId)); }

    /** @return the controls of the sound (for tests). */
    SoundBody& body() { return body_; }

private:
    /** @return the repeat interval in seconds, 0 for No repeat. */
    int repeatSeconds() const { return std::max (0, repeat_.getSelectedId() - 1); }

    void refreshListen()
    {
        listen_.setButtonText (repeating_ ? juce::String::fromUTF8 ("\xE2\x96\xA0 ") + TRANS ("Stop")
                                          : juce::String::fromUTF8 ("\xE2\x96\xB6 ") + TRANS ("Listen"));
        listen_.setTooltip (repeating_ ? TRANS ("Stop repeating the pad") : TRANS ("Play the pad, without the host"));
        listen_.setToggleState (repeating_, juce::dontSendNotification);
    }

    void layoutBody()
    {
        // Below its least width (six operators side by side) the body scrolls sideways instead of squeezing.
        const int w = std::max (view_.getMaximumVisibleWidth(), body_.minimumWidth());
        body_.setSize (w, body_.heightFor (w));
        body_.resized();
    }

    /** The name a copy gets: "<name> (copy)". */
    static juce::String copyName (const dp::PatchDef& p)
    { return juce::String::fromUTF8 (p.displayName.c_str()) + " (" + TRANS ("copy") + ")"; }

    juce::String copyNameNow() const
    {
        const auto p = proc_.padPatch (piece_);
        return p ? copyName (*p) : juce::String();
    }

    /** Build every control again from the pad's patch (another pad, patch or engine). */
    void rebuild()
    {
        const auto p = proc_.padPatch (piece_);
        shownId_ = p ? juce::String (p->id) : juce::String();
        if (p)
        {
            original_ = *p;
            body_.build (*p, proc_.currentTheme());
            body_.setRareShown (rare_.getToggleState());
            rare_.setVisible (p->engine == dp::EngineKind::Fm);
        }
        else
            body_.build ({}, proc_.currentTheme());
        revision_ = proc_.kitRevision();
        fillPatchBox();
        refreshHeader();
        layoutBody();
    }

    /** After the user changed a parameter: the values and marks, the header if a copy was made. */
    void afterEdit()
    {
        const auto p = proc_.padPatch (piece_);
        if (! p) return;
        body_.refresh (*p, &original_);
        if (juce::String (p->id) != shownId_)
        {
            shownId_ = juce::String (p->id); // the shipped sound became the pad's copy
            fillPatchBox();
        }
        revision_ = proc_.kitRevision();
        refreshHeader();
    }

    void fillPatchBox()
    {
        std::map<juce::String, juce::String> names;
        const auto groups = DrumPersonaProcessor::patchGroups (names); // one sub-menu per kind of sound
        patchBox_.clear (juce::dontSendNotification);
        fillGroupedPicker (patchBox_, patchIds_, groups, shownId_,
                           [&names] (const juce::String& id) { return names[id]; });
    }

    void pickPatch()
    {
        const int i = patchBox_.getSelectedId() - 1;
        if (i < 0 || i >= patchIds_.size() || patchIds_[i] == shownId_) return;
        proc_.setPadPatch (piece_, patchIds_[i]);
        rebuild();
    }

    void refreshHeader()
    {
        const auto p = proc_.padPatch (piece_);
        const bool user = p && DrumPersonaProcessor::isUserPatch (juce::String (p->id));
        banner_.setText (p && ! user ? TRANS ("A shipped sound: your first change makes your own copy.")
                                     : juce::String(),
                         juce::dontSendNotification);
        rename_.setEnabled (user);
        delete_.setEnabled (user);
        rename_.setTooltip (user ? TRANS ("Rename this sound") : TRANS ("Only your own sounds can be renamed"));
        delete_.setTooltip (user ? TRANS ("Move this sound to the trash; the pad plays the kit's own sound again")
                                 : TRANS ("Only your own sounds can be deleted"));
        for (auto* b : { &listen_, &duplicate_, &solo_, &mute_ }) b->setEnabled (p.has_value());
        solo_.setToggleState (proc_.padSoloed (piece_), juce::dontSendNotification);
        mute_.setToggleState (proc_.padMuted (piece_), juce::dontSendNotification);
        if (p)
        {
            const auto params = (int) dp::synth::paramsOf (*p).size();
            info_.setText (juce::String (std::string (dp::toString (p->engine))).toUpperCase()
                               + juce::String::fromUTF8 (" \xC2\xB7 ") + juce::String (p->model).replace ("_", " ")
                               + juce::String::fromUTF8 (" \xC2\xB7 ")
                               + dp::plug::fillIn (TRANS ("%1 parameters"), { juce::String (params) }),
                           juce::dontSendNotification);
        }
        else
            info_.setText (TRANS ("This pad has no sound in this kit: New gives it one."), juce::dontSendNotification);
        if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
            w->setName (
                dp::plug::fillIn (TRANS ("Sound of the pad %1"), { labelOf_ ? labelOf_ (piece_) : juce::String() }));
    }

    void newMenu()
    {
        // A new FM sound from the engine's defaults (one sine), for the user to shape.
        proc_.newPadPatch (piece_, dp::EngineKind::Fm, "dx7", TRANS ("New sound"));
        rebuild();
    }

    void chooseSysex()
    {
        chooser_ = std::make_unique<juce::FileChooser> (TRANS ("Import a DX7 bank"), juce::File(), "*.syx");
        juce::Component::SafePointer<SoundEditorPanel> self (this);
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [self] (const juce::FileChooser& c) {
                                   if (self != nullptr && c.getResult() != juce::File())
                                       self->importFile (c.getResult());
                               });
    }

public:
    /**
     * Import a .syx file into the user's sounds and say what came of it (Import .syx... calls it).
     * @param file the file chosen.
     */
    void importFile (const juce::File& file)
    {
        const auto result = proc_.importSysex (file);
        if (result.error.isNotEmpty() && result.ids.isEmpty())
            banner_.setText (TRANS (result.error), juce::dontSendNotification);
        else
            banner_.setText (dp::plug::fillIn (TRANS ("%1 sounds imported from %2: pick one in the sound list."),
                                               { juce::String (result.ids.size()), file.getFileName() }),
                             juce::dontSendNotification);
        fillPatchBox();
    }

private:
    void askRename()
    {
        const auto p = proc_.padPatch (piece_);
        if (! p) return;
        auto* w = new dp::theme::ThemedAlertWindow (TRANS ("Rename the sound"), TRANS ("Name of the sound:"),
                                                    juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", juce::String::fromUTF8 (p->displayName.c_str()), {});
        w->addButton (TRANS ("OK"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SoundEditorPanel> self (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([self, w] (int r) {
                                if (r != 1 || self == nullptr) return;
                                self->proc_.renamePadPatch (self->piece_, w->getTextEditorContents ("name"));
                                self->fillPatchBox();
                            }),
                            true);
    }

    void askDelete()
    {
        const auto p = proc_.padPatch (piece_);
        if (! p) return;
        juce::Component::SafePointer<SoundEditorPanel> self (this);
        dp::theme::showAlert (juce::MessageBoxOptions()
                                  .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                  .withTitle (TRANS ("Delete the sound"))
                                  .withMessage (dp::plug::fillIn (
                                      TRANS ("Move %1 to the trash? The pad plays the kit's own sound again."),
                                      { juce::String::fromUTF8 (p->displayName.c_str()) }))
                                  .withButton (TRANS ("Move to the trash"))
                                  .withButton (TRANS ("Cancel"))
                                  .withAssociatedComponent (this),
                              [self] (int r) {
                                  if (self == nullptr || r != 1) return;
                                  self->proc_.deletePadPatch (self->piece_);
                                  self->rebuild();
                              });
    }

    void timerCallback() override
    {
        if (repeating_ && juce::Time::getMillisecondCounterHiRes() >= nextHitMs_)
        {
            proc_.auditionPiece ((int) piece_);
            nextHitMs_ += repeatSeconds() * 1000.0; // from the planned time: no drift
        }
        // Solo and Mute may change on the pad's card too.
        solo_.setToggleState (proc_.padSoloed (piece_), juce::dontSendNotification);
        mute_.setToggleState (proc_.padMuted (piece_), juce::dontSendNotification);
        // Another kit, a project load, the kit editor: the pad may play another sound now.
        if (proc_.kitRevision() == revision_) return;
        const auto p = proc_.padPatch (piece_);
        if ((p ? juce::String (p->id) : juce::String()) != shownId_)
            rebuild();
        else
            revision_ = proc_.kitRevision();
    }

    DrumPersonaProcessor& proc_;
    std::function<juce::String (dp::Piece)> labelOf_;
    dp::Piece piece_{ dp::Piece::Kick };
    juce::String shownId_;
    dp::PatchDef original_;
    unsigned revision_{ 0 };
    juce::ComboBox patchBox_, repeat_;
    bool repeating_{ false };
    double nextHitMs_{ 0.0 };
    juce::StringArray patchIds_;
    juce::TextButton listen_, new_, import_, duplicate_, rename_, delete_, rare_, solo_, mute_;
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::Label banner_, info_;
    juce::Viewport view_;
    SoundBody body_;
    HoverTip tip_;
};

/** The window of the sound editor: one, moved to whichever pad's Sound button was pressed. */
class SoundWindow : public juce::DocumentWindow
{
public:
    /**
     * @param proc the processor.
     * @param lookAndFeel the editor's (the theme).
     * @param labelOf a pad's name on screen.
     */
    SoundWindow (DrumPersonaProcessor& proc, juce::LookAndFeel& lookAndFeel,
                 std::function<juce::String (dp::Piece)> labelOf)
        : juce::DocumentWindow (TRANS ("Sound"), dp::theme::toColour (proc.currentTheme().panelBgRgba()), closeButton,
                                true)
    {
        setLookAndFeel (&lookAndFeel);
        setUsingNativeTitleBar (true);
        // Over the plug-in's window, as the rhythm visualizer (RhythmWindow, same shortcut).
        setAlwaysOnTop (true);
        panel_ = new SoundEditorPanel (proc, std::move (labelOf));
        setContentOwned (panel_, false);
        setResizable (true, true);
        setResizeLimits (480, 300, 2400, 2000);
        // shortcut: the window's place is not kept with the project (the rhythm visualizer's is); keep it if asked.
        centreWithSize (980, 600);
    }

    ~SoundWindow() override { setLookAndFeel (nullptr); }

    void closeButtonPressed() override
    {
        panel_->stopRepeat();
        setVisible (false);
    }

    /** @return the panel inside. */
    SoundEditorPanel& panel() { return *panel_; }

private:
    SoundEditorPanel* panel_;
};

} // namespace dp::ui
