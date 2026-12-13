// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// In-editor tooltip. juce::TooltipWindow stays inert under Reaper's
// plugin embed: its timer only shows a tip when Process::isForegroundProcess()
// / isEmbeddedInForegroundProcess() and Desktop::getComponentUnderMouse()
// agree across the host's view boundary (juce_TooltipWindow.cpp timerCallback
// + getTipFor), which a plugin cannot control. This overlay depends on none of
// that: it is a CHILD of the editor (same peer, no desktop window) and is fed by
// the editor's own mouse events, which every host delivers (hover highlights
// work). It reads the same TooltipClient::getTooltip() text and draws with the
// LookAndFeel's tooltip renderer, so every existing setTooltip() just works.
class HoverTip : public juce::Component, private juce::Timer
{
public:
    HoverTip()
    {
        setInterceptsMouseClicks (false, false); // never steals a click
        setAlwaysOnTop (true);
        setVisible (false);
    }

    /** Hook into `host`: add this overlay as its child and listen to the mouse
        events of all its descendants.
        @param host the editor (the tip is drawn inside its bounds) */
    void attachTo (juce::Component& host)
    {
        host_ = &host;
        host.addChildComponent (this);
        host.addMouseListener (this, true);
    }

    ~HoverTip() override
    {
        if (host_ != nullptr) host_->removeMouseListener (this);
    }

    void paint (juce::Graphics& g) override { getLookAndFeel().drawTooltip (g, tip_, getWidth(), getHeight()); }

    /** Extra text for a component, appended to its own tip (or shown alone when
        it has none): the editor uses it to say why a control is greyed.
        Empty = nothing to add. */
    std::function<juce::String (juce::Component*)> extraTip;

private:
    // Calm by design: EVERY tip needs the mouse to rest on its control for 1 s
    // (longer than JUCE's 700 ms), including a hop from a control whose tip is
    // showing -- no instant re-show, so moving across the panel never chains tips.
    static constexpr int kDelayMs = 1000;

    void mouseMove (const juce::MouseEvent& e) override { track (e); }
    void mouseEnter (const juce::MouseEvent& e) override { track (e); }
    void mouseExit (const juce::MouseEvent&) override
    {
        hide();
        target_ = nullptr;
    }
    void mouseDown (const juce::MouseEvent&) override { hide(); } // target kept: no re-show on the same control
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override { hide(); }

    /** The tip for `c`: its own, else the nearest ancestor's (a slider's text box
        or a combo's label carry none themselves).
        @param c the component under the mouse
        @return the tip text and the component that owns it */
    std::pair<juce::String, juce::Component*> tipFor (juce::Component* c) const
    {
        const auto extra = (extraTip && c != nullptr) ? extraTip (c) : juce::String();
        auto* start = c;
        for (; c != nullptr && c != host_; c = c->getParentComponent())
            if (auto* tc = dynamic_cast<juce::TooltipClient*> (c))
            {
                auto t = tc->getTooltip();
                if (t.isNotEmpty()) return { extra.isEmpty() ? t : t + "\n" + extra, c };
            }
        if (extra.isNotEmpty()) return { extra, start };
        return { {}, nullptr };
    }

    /** Follow the mouse: re-arm the delay when the tipped control changes.
        @param e a mouse event from any descendant of the host */
    void track (const juce::MouseEvent& e)
    {
        if (host_ == nullptr || e.eventComponent == this) return;
        pos_ = host_->getLocalPoint (e.eventComponent, e.getPosition());
        auto [tip, owner] = tipFor (e.eventComponent);
        if (owner == target_ && tip == tip_) return;
        hide();
        target_ = owner;
        tip_ = tip;
        if (owner != nullptr) startTimer (kDelayMs);
    }

    void timerCallback() override
    {
        stopTimer();
        show();
    }

    void show()
    {
        if (host_ == nullptr || tip_.isEmpty()) return;
        // getTooltipBounds keeps the tip inside the area we pass: the editor.
        setBounds (getLookAndFeel().getTooltipBounds (tip_, pos_, host_->getLocalBounds()));
        setVisible (true);
        toFront (false);
        repaint();
    }

    void hide()
    {
        stopTimer();
        setVisible (false);
    }

    juce::Component* host_{ nullptr };
    juce::Component* target_{ nullptr }; // compared only, never dereferenced
    juce::String tip_;
    juce::Point<int> pos_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HoverTip)
};

// A field's caption label that shows its control's tooltip: hovering "Drummer"
// explains the drummer menu below it. The tip is read live from the control, so
// a language change (which re-sets the control's tooltip) needs nothing here.
// Not Label::attachToComponent: that also moves the label next to the control
// (juce_Label.cpp componentMovedOrResized), which would fight our layouts.
class TipLabel : public juce::Label
{
public:
    /** Borrow `control`'s tooltip from now on (idempotent; safe if it dies).
        @param control the field this label captions */
    void tipFrom (juce::Component& control) { control_ = &control; }

    /** The control's tooltip, else the label's own.
        @return the text HoverTip shows */
    juce::String getTooltip() override
    {
        if (auto* tc = dynamic_cast<juce::TooltipClient*> (control_.getComponent()))
            if (auto t = tc->getTooltip(); t.isNotEmpty()) return t;
        return juce::Label::getTooltip();
    }

private:
    juce::Component::SafePointer<juce::Component> control_;
};
