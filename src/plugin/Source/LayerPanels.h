// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The two layers in Global controls: each column's header (its name, Mute, Solo, the power link,
// the fold) and the percussion's column. A folded column is a strip that keeps its Mute, Solo and
// link (or "+" when it has no player): folding is the view, never a mute.

#include "HoverTip.h"
#include "PluginProcessor.h"
#include "Readout.h"
#include "Theme.h"
#include "ValueSlider.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace dp::ui
{
/** The fold: a rounded rectangle with a filled band on the column's side. */
class PanelIconButton : public juce::Button
{
public:
    explicit PanelIconButton (bool bandOnRight) : juce::Button ("fold"), right_ (bandOnRight) {}
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto c = findColour (juce::Label::textColourId).withAlpha (over ? 1.0f : 0.7f);
        auto r = getLocalBounds().toFloat().withSizeKeepingCentre (20.0f, 16.0f);
        g.setColour (c);
        g.drawRoundedRectangle (r.reduced (0.8f), 3.5f, 1.6f);
        const auto band = r.reduced (2.5f);
        g.fillRoundedRectangle (right_ ? band.withLeft (band.getRight() - 4.5f) : band.withWidth (4.5f), 1.2f);
    }

private:
    bool right_;
};

/** The power link: two rings, joined (linked) or dashed (unlinked). */
class ChainButton : public juce::Button
{
public:
    ChainButton() : juce::Button ("link") { setClickingTogglesState (true); }
    juce::Colour accent{ juce::Colours::teal };
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const bool on = getToggleState();
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (on ? accent.withAlpha (0.18f) : findColour (juce::TextButton::buttonColourId));
        g.fillRoundedRectangle (b, 3.0f);
        const auto ink = on ? accent : findColour (juce::Label::textColourId).withAlpha (over ? 0.9f : 0.55f);
        g.setColour (ink);
        g.drawRoundedRectangle (b, 3.0f, 1.0f);
        auto ring = b.withSizeKeepingCentre (20.0f, 9.0f);
        const auto left = ring.removeFromLeft (10.5f), rightRing = ring.withTrimmedLeft (-1.0f);
        g.drawRoundedRectangle (left, 4.0f, 1.6f);
        if (on)
            g.drawRoundedRectangle (rightRing, 4.0f, 1.6f);
        else
        {
            juce::Path p;
            p.addRoundedRectangle (rightRing, 4.0f);
            juce::Path dashed;
            const float dashes[] = { 3.0f, 2.0f };
            juce::PathStrokeType (1.6f).createDashedStroke (dashed, p, dashes, 2);
            g.fillPath (dashed);
        }
    }
};

/**
 * A column's header: its name, Mute, Solo, the power link (the percussion's), the fold; and, folded,
 * the strip it becomes. Mute and Solo act on the processor's layer; the owner reacts to the fold,
 * the link and "+".
 */
class LayerHeader : public juce::Component
{
public:
    LayerHeader (DrumPersonaProcessor& proc, DrumPersonaProcessor::LayerId id)
        : proc_ (proc), id_ (id), fold_ (id == DrumPersonaProcessor::LayerId::Percussion)
    {
        const bool perc = id == DrumPersonaProcessor::LayerId::Percussion;
        const juce::String key = perc ? "perc" : "drums";
        name_.setText (perc ? TRANS ("PERCUSSION") : TRANS ("DRUMS"), juce::dontSendNotification);
        name_.setFont (dp::theme::font (13.0f, juce::Font::bold));
        name_.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (name_);
        for (auto* b : { &mute_, &solo_ })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (*b);
        }
        mute_.setButtonText ("M");
        solo_.setButtonText ("S");
        mute_.setComponentID (key + ".mute");
        solo_.setComponentID (key + ".solo");
        for (auto* b : { &mute_, &solo_ }) b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        mute_.onClick = [this] {
            proc_.setLayerMuted (id_, mute_.getToggleState());
        };
        solo_.onClick = [this] {
            proc_.setLayerSoloed (id_, solo_.getToggleState());
        };
        chain_.setComponentID (key + ".link");
        chain_.onClick = [this] {
            proc_.setPowerLinked (chain_.getToggleState());
        };
        addChildComponent (chain_);
        add_.setButtonText ("+");
        add_.setComponentID (key + ".add");
        add_.onClick = [this] {
            if (onAdd) onAdd();
        };
        addChildComponent (add_);
        volume_.setComponentID (key + ".volume");
        volume_.setSliderStyle (juce::Slider::LinearHorizontal);
        volume_.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 18);
        volumeAttach_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            proc_.apvts, perc ? "percVolume" : "drumsVolume", volume_);
        volume_.setDoubleClickReturnValue (true, 0.0);
        addAndMakeVisible (volume_);
        fold_.setComponentID (key + ".fold");
        fold_.onClick = [this] {
            if (onFold) onFold();
        };
        addAndMakeVisible (fold_);
        applyTips();
        refresh();
    }

    std::function<void()> onFold, onAdd;

    /** Follow the processor: Mute, Solo, the link, whether the layer has a player. */
    void refresh()
    {
        const bool perc = id_ == DrumPersonaProcessor::LayerId::Percussion, has = proc_.hasLayer (id_);
        mute_.setToggleState (proc_.layerMuted (id_), juce::dontSendNotification);
        solo_.setToggleState (proc_.layerSoloed (id_), juce::dontSendNotification);
        chain_.setToggleState (proc_.powerLinked(), juce::dontSendNotification);
        // The link where both layers play; "+" where this one has no player.
        const bool chainShown = perc ? has : (strip_ && proc_.hasLayer (DrumPersonaProcessor::LayerId::Percussion));
        if (chain_.isVisible() != chainShown || add_.isVisible() == has)
        {
            chain_.setVisible (chainShown);
            add_.setVisible (! has);
            resized();
        }
        mute_.setVisible (has);
        solo_.setVisible (has);
    }

    /** @param strip true: folded, a vertical strip. */
    void setStrip (bool strip)
    {
        strip_ = strip;
        name_.setVisible (! strip);
        volume_.setVisible (! strip);
        refresh();
        resized();
        repaint();
    }
    bool isStrip() const { return strip_; }

    /**
     * Mute and Solo take the theme's colour when on.
     * @param c the colour.
     */
    void tintButtons (juce::Colour c)
    {
        mute_.setColour (juce::TextButton::buttonOnColourId, c);
        solo_.setColour (juce::TextButton::buttonOnColourId, c);
        repaint();
    }

    void setAccent (juce::Colour c)
    {
        accent_ = c;
        chain_.accent = c;
        tintButtons (c);
        if (id_ == DrumPersonaProcessor::LayerId::Percussion) name_.setColour (juce::Label::textColourId, c);
        repaint();
    }

    void applyTips()
    {
        mute_.setTooltip (TRANS ("Mute: this layer plays no MIDI and no sound (the host can automate it)"));
        solo_.setTooltip (TRANS ("Solo: only the soloed layer is heard, for listening"));
        chain_.setTooltip (TRANS ("Power linked: the percussion follows the drums' Power and part powers, with its "
                                  "own offset. Click to unlink: each layer its own Power."));
        add_.setTooltip (id_ == DrumPersonaProcessor::LayerId::Percussion ? TRANS ("Add a percussionist")
                                                                          : TRANS ("Add a drummer"));
        fold_.setTooltip (TRANS ("Fold or open this column (it keeps playing)"));
        volume_.setTooltip (id_ == DrumPersonaProcessor::LayerId::Percussion
                                ? TRANS ("Percussion volume (the host can automate it)")
                                : TRANS ("Drums volume (the host can automate it)"));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (strip_)
        {
            r.removeFromTop (6);
            fold_.setBounds (r.removeFromTop (22).withSizeKeepingCentre (26, 22));
            for (juce::Component* c : { (juce::Component*) &mute_, (juce::Component*) &solo_,
                                        (juce::Component*) &chain_, (juce::Component*) &add_ })
                if (c->isVisible())
                {
                    r.removeFromTop (5);
                    c->setBounds (r.removeFromTop (20).withSizeKeepingCentre (c == &chain_ ? 28 : 24, 20));
                }
            stripText_ = r.withTrimmedTop (10).withTrimmedBottom (10);
            return;
        }
        fold_.setBounds (r.removeFromRight (28));
        volume_.setBounds (r.removeFromRight (juce::jmin (170, r.getWidth() / 3)).reduced (0, 2));
        name_.setBounds (r.removeFromLeft (juce::jmax (
            60, juce::roundToInt (juce::GlyphArrangement::getStringWidth (name_.getFont(), name_.getText())) + 8)));
        for (juce::Component* c : { (juce::Component*) &mute_, (juce::Component*) &solo_, (juce::Component*) &chain_,
                                    (juce::Component*) &add_ })
            if (c->isVisible())
            {
                c->setBounds (
                    r.removeFromLeft (c == &chain_ ? 30 : 24).withSizeKeepingCentre (c == &chain_ ? 28 : 22, 20));
                r.removeFromLeft (4);
            }
    }

    void paint (juce::Graphics& g) override
    {
        if (! strip_) return;
        // The name, down the strip, read from the bottom up.
        const auto c =
            id_ == DrumPersonaProcessor::LayerId::Percussion ? accent_ : findColour (juce::Label::textColourId);
        g.setColour (c);
        g.setFont (dp::theme::font (12.0f, juce::Font::bold));
        juce::Graphics::ScopedSaveState s (g);
        const auto centre = stripText_.getCentre().toFloat();
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, centre.x, centre.y));
        g.drawText (name_.getText(), juce::Rectangle<float> ((float) stripText_.getHeight(), 20.0f).withCentre (centre),
                    juce::Justification::centredRight, true); // under the buttons, inside the strip
    }

private:
    DrumPersonaProcessor& proc_;
    DrumPersonaProcessor::LayerId id_;
    juce::Label name_;
    juce::TextButton mute_, solo_, add_;
    ChainButton chain_;
    PanelIconButton fold_;
    ValueSlider volume_; // the layer's volume (dB), after its main bus
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volumeAttach_;
    juce::Colour accent_{ juce::Colours::teal };
    juce::Rectangle<int> stripText_;
    bool strip_{ false };
};

/**
 * The percussion's column: its header, its pickers (percussion style, percussionist, mood, MIDI
 * channel, kit) and its dials (Power, Density, Timing). Linked, the Power dial shows the drums'
 * Power it follows and an offset slider sits under it.
 */
class PercussionPanel : public juce::Component
{
public:
    using LayerId = DrumPersonaProcessor::LayerId;
    explicit PercussionPanel (DrumPersonaProcessor& proc) : proc_ (proc), header_ (proc, LayerId::Percussion)
    {
        addAndMakeVisible (header_);
        const auto caption = [this] (TipLabel& l, juce::Component& box, const juce::String& text) {
            l.setText (text, juce::dontSendNotification);
            l.setFont (dp::theme::font (12.0f));
            l.tipFrom (box);
            addAndMakeVisible (l);
            addAndMakeVisible (box);
        };
        caption (styleLabel_, style_, TRANS ("Percussion style"));
        caption (playerLabel_, player_, TRANS ("Percussionist"));
        caption (moodLabel_, mood_, TRANS ("Mood"));
        caption (channelLabel_, channel_, TRANS ("MIDI channel"));
        caption (kitLabel_, kit_, TRANS ("Kit"));
        style_.setComponentID ("perc.style");
        player_.setComponentID ("perc.persona");
        mood_.setComponentID ("perc.mood");
        channel_.setComponentID ("perc.channel");
        kit_.setComponentID ("perc.kit");
        for (int ch = 1; ch <= 16; ++ch) channel_.addItem (TRANS ("Channel") + " " + juce::String (ch), ch);
        channel_.onChange = [this] {
            proc_.setLayerChannel (LayerId::Percussion, channel_.getSelectedId());
        };
        player_.onChange = [this] {
            const int i = player_.getSelectedId() - 2; // 1 = none
            proc_.setLayerPersona (LayerId::Percussion,
                                   i >= 0 && i < playerIds_.size() ? playerIds_[i] : juce::String());
            listed_ = {};
            refresh();
        };
        style_.onChange = [this] {
            const int i = style_.getSelectedId() - 1;
            if (i >= 0 && i < styleIds_.size()) proc_.setLayerPercussionStyle (LayerId::Percussion, styleIds_[i]);
            listed_ = {};
        };
        mood_.onChange = [this] {
            const int k = mood_.getSelectedId() - 2;
            proc_.setLayerSongMood (LayerId::Percussion, k >= 0 && k < moodIds_.size() ? moodIds_[k] : juce::String());
        };
        kit_.onChange = [this] {
            const int i = kit_.getSelectedId() - 1;
            if (i >= 0 && i < kitIds_.size()) proc_.setLayerKit (LayerId::Percussion, kitIds_[i]);
        };

        const auto dial = [this] (ValueSlider& s, TipLabel& l, const juce::String& text) {
            s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 20);
            l.setText (text, juce::dontSendNotification);
            l.setJustificationType (juce::Justification::centred);
            l.tipFrom (s);
            addAndMakeVisible (s);
            addAndMakeVisible (l);
        };
        dial (power_, powerLabel_, TRANS ("Power"));
        dial (density_, densityLabel_, TRANS ("Density"));
        dial (timing_, timingLabel_, TRANS ("Timing"));
        dial (accents_, accentsLabel_, TRANS ("Accents"));
        dial (simplify_, simplifyLabel_, TRANS ("Simplify"));
        simplify_.setComponentID ("perc.simplify");
        simplify_.setDoubleClickReturnValue (true, 0.0);
        simplifyAttach_ = std::make_unique<Attachment> (proc_.apvts, "percSimplify", simplify_);
        accents_.setComponentID ("perc.accents");
        accents_.setRange (0.0, 2.0, 0.01);
        dp::ui::hundredsReadout (accents_, "%");
        accents_.setDoubleClickReturnValue (true, 1.0);
        accents_.onValueChange = [this] {
            proc_.layer (LayerId::Percussion).accents_.store ((float) accents_.getValue());
        };
        power_.setComponentID ("perc.power");
        density_.setComponentID ("perc.density");
        power_.setRange (0.0, 1.0, 0.01);
        power_.textFromValueFunction = [this] (double v) {
            const auto n = juce::String (juce::roundToInt (v * 100.0));
            return proc_.powerLinked() ? n + " " + TRANS ("linked") : n;
        };
        power_.valueFromTextFunction = [] (const juce::String& s) {
            return s.getDoubleValue() / 100.0;
        };
        // The Power is read only while unlinked: no attachment, it is set by hand then.
        power_.onDragStart = [this] {
            gesture (true);
        };
        power_.onDragEnd = [this] {
            gesture (false);
        };
        power_.onValueChange = [this] {
            if (! proc_.powerLinked())
                if (auto* p = proc_.apvts.getParameter ("percPower"))
                    p->setValueNotifyingHost ((float) power_.getValue());
        };
        densityAttach_ = std::make_unique<Attachment> (proc_.apvts, "percDensity", density_);
        timingAttach_ = std::make_unique<Attachment> (proc_.apvts, "percTiming", timing_);
        offset_.setComponentID ("perc.offset");
        offset_.setSliderStyle (juce::Slider::LinearHorizontal);
        offset_.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        offset_.setRange (-0.5, 0.5, 0.01);
        offset_.setDoubleClickReturnValue (true, 0.0);
        offset_.textFromValueFunction = [] (double v) {
            const int n = juce::roundToInt (v * 100.0);
            return (n > 0 ? "+" : "") + juce::String (n);
        };
        offset_.valueFromTextFunction = [] (const juce::String& s) {
            return s.getDoubleValue() / 100.0;
        };
        offset_.onValueChange = [this] {
            proc_.setPercussionPowerOffset ((float) offset_.getValue());
        };
        offset_.updateText();
        addChildComponent (offset_);
        applyTips();
        refresh();
    }

    LayerHeader& header() { return header_; }

    /** Follow the processor (the editor's timer): the lists, the link, the Power it plays at. */
    void refresh()
    {
        header_.refresh();
        const auto key = proc_.layer (LayerId::Percussion).loadedPersona + "|"
            + proc_.layer (LayerId::Percussion).loadedPercussionStyle + "|"
            + proc_.layer (LayerId::Percussion).loadedKit;
        if (key != listed_) rebuildLists();
        const bool has = proc_.hasLayer (LayerId::Percussion), linked = proc_.powerLinked();
        for (juce::Component* c :
             { (juce::Component*) &style_, (juce::Component*) &mood_, (juce::Component*) &channel_,
               (juce::Component*) &kit_, (juce::Component*) &power_, (juce::Component*) &density_,
               (juce::Component*) &timing_, (juce::Component*) &accents_, (juce::Component*) &offset_ })
            c->setEnabled (has);
        power_.setEnabled (has && ! linked);
        power_.setAlpha (linked ? 0.55f : 1.0f);
        if (! power_.isMouseButtonDown())
            power_.setValue (proc_.layerPower (LayerId::Percussion), juce::dontSendNotification);
        power_.updateText();
        if (! accents_.isMouseButtonDown())
            accents_.setValue (proc_.layer (LayerId::Percussion).accents_.load(), juce::dontSendNotification);
        if (offset_.isVisible() != linked)
        {
            offset_.setVisible (linked && ! header_.isStrip());
            resized();
        }
        if (! offset_.isMouseButtonDown()) offset_.setValue (proc_.percussionPowerOffset(), juce::dontSendNotification);
        channel_.setSelectedId (proc_.layerChannel (LayerId::Percussion), juce::dontSendNotification);
    }

    /** @param strip true: folded to a strip (the header alone, vertical). */
    void setStrip (bool strip)
    {
        header_.setStrip (strip);
        for (auto* c : getChildren())
            if (c != &header_) c->setVisible (! strip && (c != &offset_ || proc_.powerLinked()));
        resized();
    }

    void setAccent (juce::Colour c)
    {
        accent_ = c;
        header_.setAccent (c);
        for (auto* l : { &styleLabel_, &playerLabel_, &moodLabel_, &channelLabel_, &kitLabel_ })
            l->setColour (juce::Label::textColourId, c);
        for (auto* s : { &power_, &density_, &timing_, &accents_, &simplify_, &offset_ })
        {
            s->setColour (juce::Slider::rotarySliderFillColourId, c);
            s->setColour (juce::Slider::trackColourId, c);
        }
        repaint();
    }

    /** @return the height its column needs at `width` (the dials' band included). */
    static int preferredHeight (int width) { return width >= kWide ? 24 + 3 * 50 + 8 + 175 : 24 + 5 * 50 + 8 + 175; }

    void applyTips()
    {
        header_.applyTips();
        style_.setTooltip (TRANS ("The percussion's rhythm, played along with the drums' style; the starred ones "
                                  "suit this percussionist"));
        player_.setTooltip (TRANS ("The percussionist: how the percussion plays (None: no percussion)"));
        mood_.setTooltip (TRANS ("The percussionist's way of playing the whole song"));
        channel_.setTooltip (TRANS ("The MIDI channel the percussion plays on"));
        kit_.setTooltip (TRANS ("The percussion's own kit"));
        density_.setTooltip (TRANS ("Density: how much of the percussion style plays"));
        timing_.setTooltip (TRANS ("Timing: the percussion ahead of the beat (negative) or behind it (positive)"));
        accents_.setTooltip (TRANS ("Accents: how busy and ornamented the percussionist plays (100% = as written)"));
        simplify_.setTooltip (TRANS ("Simplify: the higher, the simpler the percussion plays, down to its strokes on "
                                     "the beats at the top. It only takes notes away: how hard it plays stays with "
                                     "Power"));
        offset_.setTooltip (TRANS ("Offset: what the percussion adds to the drums' Power while linked"));
        const auto pct = [] (float v) {
            return juce::String (juce::roundToInt (v * 100.0f));
        };
        const float drums = proc_.layerPower (LayerId::Drums), off = proc_.percussionPowerOffset();
        power_.setTooltip (
            proc_.powerLinked()
                ? TRANS ("Linked to the drums' Power (%1), plus this offset (%2 -> %3). Automation of "
                         "Percussion power is ignored while linked. Click the chain to unlink.")
                      .replace ("%1", pct (drums))
                      .replace ("%2", (off > 0.0f ? "+" : "") + pct (off))
                      .replace ("%3", pct (proc_.layerPower (LayerId::Percussion)))
                : TRANS ("Power: how hard and how much the percussion plays (the host can automate it)"));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        header_.setBounds (header_.isStrip() ? r : r.removeFromTop (24));
        if (header_.isStrip()) return;
        r.removeFromTop (2);
        const auto field = [] (juce::Rectangle<int> a, TipLabel& l, juce::Component& box) {
            l.setBounds (a.removeFromTop (16));
            box.setBounds (a.removeFromTop (22));
        };
        const auto row = [&r] {
            auto a = r.removeFromTop (44);
            r.removeFromTop (6);
            return a;
        };
        if (r.getWidth() >= kWide)
        {
            auto a = row();
            field (a.removeFromLeft (a.getWidth() / 2).reduced (4, 0), styleLabel_, style_);
            field (a.reduced (4, 0), playerLabel_, player_);
            a = row();
            field (a.removeFromLeft (a.getWidth() / 2).reduced (4, 0), kitLabel_, kit_);
            field (a.reduced (4, 0), moodLabel_, mood_);
            a = row();
            a.removeFromLeft (a.getWidth() / 2);
            field (a.reduced (4, 0), channelLabel_, channel_);
        }
        else
        {
            field (row().reduced (4, 0), styleLabel_, style_);
            field (row().reduced (4, 0), playerLabel_, player_);
            auto a = row();
            field (a.removeFromLeft (a.getWidth() / 2).reduced (4, 0), moodLabel_, mood_);
            field (a.reduced (4, 0), channelLabel_, channel_);
            field (row().reduced (4, 0), kitLabel_, kit_);
            row(); // the drums' column is as tall: its MIDI map row
        }
        r.removeFromTop (8);
        auto dials = r.removeFromTop (175);
        const int third = dials.getWidth() / 5; // five places, as the drums' dials
        auto c1 = dials.removeFromLeft (third), c2 = dials.removeFromLeft (third), c3 = dials.removeFromLeft (third),
             c4 = dials.removeFromLeft (third), c5 = dials;
        const auto dialIn = [] (juce::Rectangle<int> col, juce::Slider& s, TipLabel& l) {
            l.setBounds (col.removeFromTop (24));
            col = col.removeFromTop (136).reduced (10);
            s.setBounds (col.withSizeKeepingCentre (juce::jmin (col.getWidth(), juce::jmax (90, col.getHeight() - 20)),
                                                    col.getHeight()));
        };
        dialIn (c1, power_,
                powerLabel_); // the same geometry as the other dials: the offset sits in the spare band below
        offset_.setBounds (c1.removeFromBottom (24).reduced (2, 2));
        dialIn (c2, density_, densityLabel_);
        dialIn (c3, timing_, timingLabel_);
        dialIn (c4, accents_, accentsLabel_);
        dialIn (c5, simplify_, simplifyLabel_);
    }

    void paint (juce::Graphics& g) override
    {
        // The column's frame, in the layer's colour (brighter while the dock edits it: the editor sets `active`).
        g.setColour (active ? accent_ : accent_.withAlpha (0.45f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (active ? 1.0f : 0.5f), 7.0f, active ? 2.0f : 1.0f);
    }

    bool active{ false };
    static constexpr int kWide = 700; // from this width, two pickers a row (as the drums' wide column)

private:
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    void gesture (bool begin)
    {
        if (proc_.powerLinked()) return;
        if (auto* p = proc_.apvts.getParameter ("percPower"))
        {
            if (begin)
                p->beginChangeGesture();
            else
                p->endChangeGesture();
        }
    }

    /** The pickers' lists: the percussionists, the percussion styles (the player's starred), its moods, the kits. */
    void rebuildLists()
    {
        const auto& P = proc_.layer (LayerId::Percussion);
        listed_ = P.loadedPersona + "|" + P.loadedPercussionStyle + "|" + P.loadedKit;
        const auto star = juce::String::fromUTF8 (" \xE2\x98\x85");
        player_.clear (juce::dontSendNotification);
        playerIds_.clear();
        player_.addItem (TRANS ("None"), 1);
        for (const auto& [title, ids] : DrumPersonaProcessor::personaGroups())
            if (title == "Percussionists")
                for (const auto& id : ids)
                {
                    playerIds_.add (id);
                    player_.addItem (DrumPersonaProcessor::personaLabel (id), playerIds_.size() + 1);
                }
        player_.setSelectedId (P.loadedPersona.isEmpty() ? 1 : playerIds_.indexOf (P.loadedPersona) + 2,
                               juce::dontSendNotification);

        style_.clear (juce::dontSendNotification);
        styleIds_.clear();
        const auto current = proc_.effectivePercussionStyle (P);
        for (const auto& [family, ids] : DrumPersonaProcessor::percussionStyleGroups())
            for (const auto& id : ids)
            {
                styleIds_.add (id);
                const bool suits = DrumPersonaProcessor::percussionistsOf (id).contains (P.loadedPersona);
                style_.addItem (DrumPersonaProcessor::percussionStyleLabel (id) + (suits ? star : juce::String()),
                                styleIds_.size());
            }
        style_.setSelectedId (styleIds_.indexOf (current) + 1, juce::dontSendNotification);

        mood_.clear (juce::dontSendNotification);
        moodIds_.clear();
        mood_.addItem (TRANS ("Normal"), 1);
        for (const auto& m : DrumPersonaProcessor::moodChoices (P.persona_))
        {
            moodIds_.add (m.id);
            mood_.addItem (m.label, moodIds_.size() + 1);
        }
        mood_.setSelectedId (P.songMood_.isEmpty() ? 1 : moodIds_.indexOf (P.songMood_) + 2,
                             juce::dontSendNotification);

        kit_.clear (juce::dontSendNotification);
        kitIds_.clear();
        const auto suggested = DrumPersonaProcessor::suggestedKitOf (P.loadedPersona);
        for (const auto& [group, ids] : DrumPersonaProcessor::kitGroups())
            for (const auto& id : ids)
            {
                kitIds_.add (id);
                kit_.addItem (DrumPersonaProcessor::kitLabel (id) + (id == suggested ? star : juce::String()),
                              kitIds_.size());
            }
        kit_.setSelectedId (kitIds_.indexOf (P.loadedKit) + 1, juce::dontSendNotification);
    }

    DrumPersonaProcessor& proc_;
    LayerHeader header_;
    TipLabel styleLabel_, playerLabel_, moodLabel_, channelLabel_, kitLabel_, powerLabel_, densityLabel_, timingLabel_,
        accentsLabel_, simplifyLabel_;
    juce::ComboBox style_, player_, mood_, channel_, kit_;
    juce::StringArray playerIds_, styleIds_, moodIds_, kitIds_;
    ValueSlider power_, density_, timing_, accents_, simplify_, offset_;
    std::unique_ptr<Attachment> densityAttach_, timingAttach_, simplifyAttach_;
    juce::Colour accent_{ juce::Colours::teal };
    juce::String listed_;
};
} // namespace dp::ui
