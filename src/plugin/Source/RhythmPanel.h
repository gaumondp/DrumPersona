// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "PluginProcessor.h"
#include "Theme.h"
#include "ValueSlider.h"
#include "dp_engine/polygon.hpp"
#include "dp_engine/rhythm_view.hpp"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <functional>

namespace dp::ui
{

// The rhythm visualizer: one polygon per pad (corners = the beats of the host's
// bar), the hits of the sounding bar on it, a playhead going round. Read-only,
// lines and circles only. Everything it draws comes from
// DrumPersonaProcessor::rhythmFrame(); it composes nothing.
class RhythmPanel : public juce::Component
{
public:
    RhythmPanel (DrumPersonaProcessor& proc, std::function<juce::String (dp::Piece)> labelOf)
        : proc_ (proc), canvas_ (*this), labelOf_ (std::move (labelOf)),
          vblank_ (this, [this] (double frameAt) { onFrame (frameAt); })
    {
        view_.setViewedComponent (&canvas_, false);
        view_.setScrollBarsShown (true, false);
        addAndMakeVisible (view_);

        // The offset: how far ahead of the sound (+) or behind it (-) to draw, for this computer.
        offsetLabel_.setText (TRANS ("Visual offset"), juce::dontSendNotification);
        offsetLabel_.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (offsetLabel_);
        offset_.setSliderStyle (juce::Slider::LinearHorizontal);
        offset_.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        offset_.setRange (dp::kVisualOffsetMinMs, dp::kVisualOffsetMaxMs, 1.0);
        offset_.setTextValueSuffix (" ms");
        offset_.setDoubleClickReturnValue (true, 0.0);
        offset_.setValue (proc_.visualOffsetMs(), juce::dontSendNotification);
        offset_.setTooltip (TRANS ("Move the visualizer ahead (+) or behind (-) the sound, for this computer's "
                                   "screen and audio interface. Double-click: 0."));
        offset_.setComponentID ("rhythm.offset");
        offset_.onValueChange = [this] {
            proc_.setVisualOffsetMs ((int) offset_.getValue());
        };
        addAndMakeVisible (offset_);
        refresh();
    }

    void resized() override
    {
        auto top = getLocalBounds().removeFromTop (kHintH).reduced (6, 2);
        offset_.setBounds (top.removeFromRight (220));
        offsetLabel_.setBounds (top.removeFromRight (120));
        view_.setBounds (getLocalBounds().withTrimmedTop (kHintH));
        layoutCanvas();
    }

    /**
     * How far ahead of the sound a frame is drawn: the screen shows it about two refreshes after it
     * is drawn (the refresh that asks for it, then the one that shows it), plus the user's offset.
     * @return the lead in seconds.
     */
    double leadSeconds() const { return 2.0 * framePeriod_ + proc_.visualOffsetMs() * 0.001; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (dp::theme::toColour (theme_.panelBgRgba()));
        if (! frame_.hasBar)
        {
            g.setColour (dp::theme::toColour (theme_.textRgba()));
            g.setFont (dp::theme::font (13.0f));
            g.drawText (TRANS ("Play to see the hits"), getLocalBounds().removeFromTop (kHintH).reduced (8, 0),
                        juce::Justification::centredLeft);
        }
    }

private:
    static constexpr int kHintH = 24, kCardMinW = 90, kCardRefW = 170, kDefaultCols = 4, kHeaderH = 22, kGap = 8;
    static constexpr int kIdleEvery = 10;        // screen refreshes between looks while stopped
    static constexpr double kFlashBeats = 0.3; // a hit stays lit this long after the playhead crosses it

    // The scrolled surface: it only paints what the panel last read.
    struct Canvas : juce::Component
    {
        explicit Canvas (RhythmPanel& o) : owner (o) {}
        void paint (juce::Graphics& g) override { owner.paintCards (g); }
        RhythmPanel& owner;
    };

    /**
     * A screen refresh: learn the screen's rate from the times JUCE gives (that of the frame to be
     * shown, juce_VBlankAttachment.h), then refresh.
     * @param frameAt when the next frame is shown, in seconds.
     */
    void onFrame (double frameAt)
    {
        const double step = frameAt - lastFrameAt_;
        lastFrameAt_ = frameAt;
        if (step > 1.0 / 400.0 && step < 1.0 / 20.0) framePeriod_ += (step - framePeriod_) * 0.1; // smoothed
        refresh();
    }

    /** Read a fresh frame; repaint only what changed (the screen refresh calls this). */
    void refresh()
    {
        // Stopped: nothing moves, so look (and redraw) only now and then, to catch a play or an edit.
        if (! frame_.playing && idle_++ % kIdleEvery != 0) return;
        const bool hadBar = frame_.hasBar;
        const auto padCount = frame_.view.pads.size();
        theme_ = proc_.currentTheme();
        frame_ = proc_.rhythmFrame (leadSeconds());
        if (frame_.hasBar != hadBar) repaint();
        if (frame_.view.pads.size() != padCount) layoutCanvas();
        canvas_.repaint();
    }

    void layoutCanvas()
    {
        // Everything shows at once, whatever the window: four to a row when they fit, smaller cards
        // in more columns when they do not, scrolling only below a readable size.
        const int w = view_.getMaximumVisibleWidth(), h = view_.getMaximumVisibleHeight();
        grid_ = dp::fitCards ((int) frame_.view.pads.size(), w, h, kHeaderH, kGap, kCardMinW, kDefaultCols);
        canvas_.setSize (w, juce::jmax (1, grid_.scrolls ? grid_.totalH : h));
        if (grid_.scrolls && view_.getMaximumVisibleWidth() != w) // the scroll bar took some width: fit again
        {
            const int w2 = view_.getMaximumVisibleWidth();
            grid_ = dp::fitCards ((int) frame_.view.pads.size(), w2, h, kHeaderH, kGap, kCardMinW, kDefaultCols);
            canvas_.setSize (w2, juce::jmax (1, grid_.scrolls ? grid_.totalH : h));
        }
    }

    void paintCards (juce::Graphics& g)
    {
        const auto text = dp::theme::toColour (theme_.textRgba());
        const auto dim = dp::theme::toColour (theme_.widgetActiveRgba());
        const auto accent = dp::theme::toColour (theme_.accentRgba());
        const auto cardBg = dp::theme::toColour (theme_.windowBgRgba());
        const int cols = juce::jmax (1, grid_.cols), cardW = grid_.cardW;
        k_ = juce::jlimit (0.6f, 2.2f, (float) cardW / (float) kCardRefW); // dots and rings follow the card size
        const auto& v = frame_.view;

        int i = 0;
        for (const auto& pad : v.pads)
        {
            const int x = kGap + (i % cols) * (cardW + kGap), y = kGap + (i / cols) * (cardW + kHeaderH + kGap);
            ++i;
            const juce::Rectangle<int> card (x, y, cardW, cardW + kHeaderH);
            const bool quiet = ! frame_.hasBar || pad.beats.empty(); // nothing to show: pale, same size
            g.setOpacity (1.0f);
            g.setColour (cardBg);
            g.fillRoundedRectangle (card.toFloat(), 4.0f);

            g.setColour (text.withAlpha (quiet ? 0.45f : 1.0f));
            g.setFont (dp::theme::font (12.0f, juce::Font::bold));
            auto head = card.withHeight (kHeaderH).reduced (6, 0);
            g.drawText (labelOf_ (pad.piece), head, juce::Justification::centredLeft, true);

            const auto area = card.withTrimmedTop (kHeaderH).toFloat();
            const float radius =
                juce::jmax (8.0f, juce::jmin (area.getWidth(), area.getHeight()) / 2.0f - (8.0f + 8.0f * k_));
            const auto corners = dp::polygonCorners (v.beats, { area.getCentreX(), area.getCentreY() }, radius);
            if (corners.empty()) continue;
            paintPolygon (g, corners, v, pad, quiet, text, dim, accent);
        }
    }

    void paintPolygon (juce::Graphics& g, const std::vector<dp::Point>& corners, const dp::BarView& v,
                       const dp::PadView& pad, bool quiet, juce::Colour text, juce::Colour dim, juce::Colour accent)
    {
        const float fade = quiet ? 0.45f : 1.0f;
        // The outline (a two-beat bar is just the segment).
        juce::Path outline;
        outline.startNewSubPath (corners[0].x, corners[0].y);
        for (std::size_t k = 1; k < corners.size(); ++k) outline.lineTo (corners[k].x, corners[k].y);
        if (corners.size() > 2) outline.closeSubPath();
        g.setColour (dim.withMultipliedAlpha (fade));
        g.strokePath (outline, juce::PathStrokeType (1.5f));

        // Guide points: where this pad's hits could fall between the beats.
        if (pad.resolution > 1)
            for (int b = 0; b < v.beats; ++b)
                for (int s = 1; s < pad.resolution; ++s)
                {
                    const auto p = dp::pointAlong (corners, b + (double) s / pad.resolution);
                    g.fillEllipse (p.x - 1.5f * k_, p.y - 1.5f * k_, 3.0f * k_, 3.0f * k_);
                }

        // Corners: numbered (up to 12), ringed when a beat group starts there.
        for (int b = 0; b < v.beats; ++b)
        {
            const auto c = corners[(std::size_t) b];
            g.setColour (dim.withMultipliedAlpha (fade));
            g.drawEllipse (c.x - 3.0f * k_, c.y - 3.0f * k_, 6.0f * k_, 6.0f * k_, 1.0f);
            if (v.groupStart[(std::size_t) b])
            {
                g.setColour (text.withAlpha (fade));
                g.drawEllipse (c.x - 9.0f * k_, c.y - 9.0f * k_, 18.0f * k_, 18.0f * k_, 1.5f);
            }
        }
        if (v.beats <= 12 && v.beats > 2)
        {
            g.setFont (dp::theme::font (10.0f));
            g.setColour (text.withAlpha (0.6f * fade));
            float cx = 0, cy = 0;
            for (const auto& c : corners)
            {
                cx += c.x;
                cy += c.y;
            }
            cx /= (float) corners.size();
            cy /= (float) corners.size();
            for (int b = 0; b < v.beats; ++b)
            {
                const auto c = corners[(std::size_t) b];
                const float px = c.x + (c.x - cx) * 0.22f - 8.0f, py = c.y + (c.y - cy) * 0.22f - 6.0f;
                g.drawText (juce::String (b + 1), juce::Rectangle<float> (px, py, 16.0f, 12.0f),
                            juce::Justification::centred);
            }
        }

        // Hits: filled; the one the playhead just crossed is accent-filled with a thick ring.
        const double headBeat = (double) frame_.phase * v.beats;
        for (const float beat : pad.beats)
        {
            const auto p = dp::pointAlong (corners, beat);
            const bool onBeat = std::abs (beat - std::round (beat)) < 1e-4f;
            const float r = (onBeat ? 6.0f : 4.5f) * k_;
            double since = headBeat - (double) beat;
            if (since < 0) since += v.beats;
            const bool lit = frame_.playing && since < kFlashBeats;
            g.setColour (lit ? accent : text.withAlpha (fade));
            g.fillEllipse (p.x - r, p.y - r, 2 * r, 2 * r);
            if (lit)
                g.drawEllipse (p.x - r - 3.0f * k_, p.y - r - 3.0f * k_, 2 * r + 6.0f * k_, 2 * r + 6.0f * k_, 2.5f);
        }

        // The playhead: a small polygon of the same kind, outline only.
        if (dp::showsPlayhead (pad, frame_.playing, frame_.hasBar))
        {
            const auto p = dp::pointAlong (corners, headBeat);
            const auto m = dp::polygonCorners (juce::jmax (3, v.beats), { p.x, p.y }, 8.0f * k_);
            juce::Path head;
            head.startNewSubPath (m[0].x, m[0].y);
            for (std::size_t k = 1; k < m.size(); ++k) head.lineTo (m[k].x, m[k].y);
            head.closeSubPath();
            g.setColour (accent);
            g.strokePath (head, juce::PathStrokeType (2.5f));
        }
    }

    DrumPersonaProcessor& proc_;
    Canvas canvas_;
    juce::Viewport view_;
    std::function<juce::String (dp::Piece)> labelOf_;
    dp::ThemeDef theme_;
    DrumPersonaProcessor::RhythmFrame frame_;
    unsigned idle_{ 0 };
    dp::CardGrid grid_;
    float k_{ 1.0f }; // size factor of the dots and rings, from the card size
    juce::Label offsetLabel_;
    ValueSlider offset_;
    double framePeriod_{ 1.0 / 60.0 }; // the screen's refresh period, learnt from its frames
    double lastFrameAt_{ 0.0 };
    juce::VBlankAttachment vblank_; // last: its callback runs refresh() on a fully built panel
};

// The floating window: resizable, remembers its size and place for the session.
class RhythmWindow : public juce::DocumentWindow
{
public:
    RhythmWindow (DrumPersonaProcessor& proc, std::function<juce::String (dp::Piece)> labelOf)
        : juce::DocumentWindow (TRANS ("Rhythm visualizer"), dp::theme::toColour (proc.currentTheme().panelBgRgba()),
                                closeButton, true),
          proc_ (proc)
    {
        setUsingNativeTitleBar (true);
        // Over the plug-in's own window (the host's), not behind it. shortcut: on macOS JUCE
        // maps this to the floating window level, so it also floats over other apps' windows;
        // an owned/child native window would only follow the host's -- do that if it annoys.
        setAlwaysOnTop (true);
        setContentOwned (new RhythmPanel (proc, std::move (labelOf)), false);
        setResizable (true, true);
        setResizeLimits (200, 240, 2400, 2400);
        if (proc.rhythmWindowState.isEmpty() || ! restoreWindowStateFromString (proc.rhythmWindowState))
            centreWithSize (720, 520);
        ready_ = true;
    }

    void closeButtonPressed() override { setVisible (false); }
    void moved() override { remember(); }
    void resized() override
    {
        juce::DocumentWindow::resized();
        remember();
    }

private:
    void remember()
    {
        if (ready_) proc_.rhythmWindowState = getWindowStateAsString();
    }
    DrumPersonaProcessor& proc_;
    bool ready_{ false };
};

} // namespace dp::ui
