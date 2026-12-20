// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The Bar Lab: a window that shows each bar of the song note by note, as it plays (the export's
// path). A grid of one row per piece, the song's bars along the bottom in their parts' colours,
// and an inspector of folding cards (selection, bar, legend) on the right.

#include "HoverTip.h"
#include "PartRow.h"
#include "PluginProcessor.h"
#include "SectionFold.h"
#include "Theme.h"
#include "dp_model/bar_edits.hpp"
#include "dp_model/bar_rows.hpp"
#include "dp_rt/play_clock.hpp"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

#include <functional>
#include <optional>
#include <vector>

namespace dp::ui
{
/** The Bar Lab's colours, all from the theme; the note hues are held to 3:1 on their cell. */
struct BarLabColours
{
    juce::Colour back, panel, cell, fillZone, line, beatLine, text, muted, select;
    juce::Colour composed, edited, accent, fill, silent;

    /**
     * @param t the theme.
     * @return the colours.
     */
    static BarLabColours of (const dp::ThemeDef& t)
    {
        using dp::theme::toColour;
        BarLabColours c;
        c.back = toColour (t.windowBgRgba());
        c.panel = toColour (t.panelBgRgba());
        c.text = toColour (t.textRgba());
        c.cell = c.back.interpolatedWith (c.panel, 0.55f);
        c.line = toColour (t.widgetBgRgba());
        c.beatLine = toColour (t.widgetHoveredRgba());
        c.muted = c.text.interpolatedWith (c.cell, 0.4f);
        c.select = toColour (t.accentRgba());
        c.fillZone = c.cell.interpolatedWith (juce::Colour (0xffa78bfa), 0.12f);
        // A note stands 3:1 on a plain cell and on the fill's shade alike.
        const auto held = [&c] (juce::Colour hue) {
            return dp::theme::standOut (dp::theme::standOut (hue, c.cell, c.text), c.fillZone, c.text);
        };
        c.composed = held (c.text.interpolatedWith (c.cell, 0.55f));
        c.edited = c.text;
        // The hues of an accent (amber) and a fill (violet): fixed, as the hit light, then held
        // to 3:1 on the theme's cell (light themes darken them toward the text).
        c.accent = held (juce::Colour (0xfff59e0b));
        c.fill = held (juce::Colour (0xffa78bfa));
        c.silent = held (juce::Colour (0xffef4444));
        return c;
    }

    /**
     * @param e a note.
     * @return its colour: the fill's, an accent's, the user's or the groove's.
     */
    juce::Colour noteColour (const dp::Event& e) const
    {
        switch (e.origin)
        {
            case dp::NoteOrigin::Accent: return accent;
            case dp::NoteOrigin::Fill:   return fill;
            case dp::NoteOrigin::Edit:   return edited;
            case dp::NoteOrigin::Groove: break;
        }
        return composed;
    }
};

/** The note glyphs, shared by the grid and the legend. */
struct BarLabGlyph
{
    /**
     * Draw one note in its cell.
     * @param g the graphics.
     * @param cell the cell.
     * @param e the note.
     * @param colour its colour.
     */
    /**
     * @param cell a note's cell.
     * @param e the note.
     * @return where its glyph is drawn: a dot centred in the cell, or a block on the cell's floor
     *         as high as the velocity.
     */
    static juce::Rectangle<float> bounds (juce::Rectangle<float> cell, const dp::Event& e)
    {
        if (e.piece == dp::Piece::ClosedHat || e.piece == dp::Piece::OpenHat || e.piece == dp::Piece::HalfOpenHat
            || e.piece == dp::Piece::PedalHat)
            return cell.withSizeKeepingCentre (10.0f, 10.0f);
        const float h = 4.0f + (cell.getHeight() - 8.0f) * (float) e.velocity / 127.0f;
        return juce::Rectangle<float> (cell.getWidth() * 0.7f, h)
            .withCentre ({ cell.getCentreX(), cell.getBottom() - 3.0f - h / 2.0f });
    }

    static void draw (juce::Graphics& g, juce::Rectangle<float> cell, const dp::Event& e, juce::Colour colour)
    {
        g.setColour (colour);
        const auto dot = bounds (cell, e);
        if (e.piece == dp::Piece::ClosedHat)
        {
            g.fillEllipse (dot);
            return;
        }
        if (e.piece == dp::Piece::OpenHat)
        {
            g.drawEllipse (dot.reduced (0.75f), 1.5f);
            return;
        }
        if (e.piece == dp::Piece::HalfOpenHat)
        {
            g.drawEllipse (dot.reduced (0.75f), 1.5f);
            juce::Graphics::ScopedSaveState keep (g);
            g.reduceClipRegion (dot.withWidth (dot.getWidth() / 2.0f).toNearestInt());
            g.fillEllipse (dot);
            return;
        }
        if (e.piece == dp::Piece::PedalHat)
        {
            juce::Path p;
            p.addTriangle (dot.getCentreX(), dot.getY(), dot.getRight(), dot.getBottom(), dot.getX(), dot.getBottom());
            g.fillPath (p);
            return;
        }
        // Any other piece: a block whose height is the velocity.
        g.fillRoundedRectangle (dot, 2.5f);
    }
};

/** The grid: one row per piece, one column per step of the bars shown, the landing column last. */
class BarLabGrid : public juce::Component
{
public:
    static constexpr int kLabelW = 110, kLandingW = 44, kHeaderH = 22, kRowH = 28;

    /** A note picked in the grid: its bar (index in the view), tick and row. */
    struct Pick
    {
        std::size_t view{ 0 };
        std::uint16_t tick{ 0 };
        dp::Piece row{};
        bool operator== (const Pick& o) const noexcept { return view == o.view && tick == o.tick && row == o.row; }
    };

    BarLabGrid()
    {
        setComponentID ("barlab.grid");
        setWantsKeyboardFocus (true);
        setTitle (TRANS ("Bar Lab"));
    }

    std::function<void (std::optional<Pick>)> onPick;
    /** A double-click on a cell (a note or an empty one): add or take away. */
    std::function<void (const Pick&)> onDoubleClick;
    /** The wheel over a note: `steps` up (positive) or down; `opening` with Ctrl/Cmd (the hi-hat). */
    std::function<void (const Pick&, int steps, bool opening)> onWheel;
    /** Delete or Backspace with a note picked: keep its row silent there. */
    std::function<void()> onSilence;

    /**
     * Show bars.
     * @param bars the bars, as they play.
     * @param rows the rows, in order.
     * @param labels each row's name.
     * @param edits each bar's edits (resolveEdits): its silent cells are marked.
     * @param colours the colours.
     */
    void show (std::vector<DrumPersonaProcessor::ViewBar> bars, std::vector<dp::Piece> rows,
               std::vector<juce::String> labels, std::vector<std::vector<dp::NoteEdit>> edits,
               const BarLabColours& colours)
    {
        bars_ = std::move (bars);
        rows_ = std::move (rows);
        labels_ = std::move (labels);
        edits_ = std::move (edits);
        colours_ = colours;
        // The picks whose note is gone (a new take, another bar) go.
        std::vector<Pick> kept;
        for (const auto& p : sel_)
            if (p.view < bars_.size() && noteAt (p) != nullptr) kept.push_back (p);
        if (kept.size() != sel_.size()) setSelection (std::move (kept));
        repaint();
    }

    /**
     * @param p a cell.
     * @return the edit there (one of the user's notes, or a silent cell), or nullptr.
     */
    const dp::NoteEdit* editAt (const Pick& p) const
    {
        if (p.view >= edits_.size()) return nullptr;
        for (const auto& e : edits_[p.view])
            if (e.tick == p.tick && dp::rowOf (e.piece) == p.row) return &e;
        return nullptr;
    }

    /** @return the height the rows need. */
    int preferredHeight() const { return kHeaderH + (int) rows_.size() * kRowH + 2; }

    /** @return the rows shown. */
    const std::vector<dp::Piece>& rows() const noexcept { return rows_; }
    /** @return the bars shown. */
    const std::vector<DrumPersonaProcessor::ViewBar>& bars() const noexcept { return bars_; }
    /** @return the note picked, if any. */
    const std::optional<Pick>& pick() const noexcept { return pick_; }

    /**
     * @param p a pick.
     * @return the note there (the loudest of its row on that tick), or nullptr.
     */
    const dp::Event* noteAt (const Pick& p) const
    {
        if (p.view >= bars_.size()) return nullptr;
        const dp::Event* best = nullptr;
        const auto& bar = bars_[p.view].bar;
        for (const auto* list : { &bar.groove, &bar.locked })
            for (const auto& e : *list)
                if (e.tick == p.tick && dp::rowOf (e.piece) == p.row && (! best || e.velocity > best->velocity))
                    best = &e;
        return best;
    }

    /**
     * Pick a note, or none.
     * @param p the pick.
     */
    void setPick (std::optional<Pick> p)
    {
        if (p == pick_ && sel_.size() == (p ? 1u : 0u)) return;
        pick_ = p;
        sel_.clear();
        if (p) sel_.push_back (*p);
        repaint();
        if (onPick) onPick (pick_);
    }

    /**
     * Pick several notes (the last one is the pick the cards show).
     * @param picks the notes.
     */
    void setSelection (std::vector<Pick> picks)
    {
        sel_ = std::move (picks);
        pick_ = sel_.empty() ? std::nullopt : std::optional<Pick> (sel_.back());
        repaint();
        if (onPick) onPick (pick_);
    }

    /**
     * Add a note to the picked ones, or take it out when it is there.
     * @param p the note.
     */
    void togglePick (const Pick& p)
    {
        auto sel = sel_;
        if (const auto it = std::find (sel.begin(), sel.end(), p); it != sel.end())
            sel.erase (it);
        else
            sel.push_back (p);
        setSelection (std::move (sel));
    }

    /** @return every note picked, the pick last. */
    const std::vector<Pick>& selection() const noexcept { return sel_; }

    /** A click on a row's name: the row's menu, at that point on the screen. */
    std::function<void (dp::Piece, juce::Point<int>)> onRowMenu;

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours_;
        g.fillAll (c.back);
        const auto area = getLocalBounds();
        // Header: the beats and their subdivisions.
        g.setFont (dp::theme::font (11.0f));
        for (std::size_t v = 0; v < bars_.size(); ++v)
        {
            const auto& vb = bars_[v];
            const int perBeat = std::max (1, (int) vb.ticksPerBar / std::max (1, (int) vb.sigNum));
            for (int t = 0; t < vb.ticksPerBar; ++t)
            {
                const auto col = columnOf (v, t);
                juce::String text;
                if (t % perBeat == 0)
                    text = juce::String (t / perBeat + 1);
                else if (perBeat == 4)
                    text = juce::StringArray{ "", "e", "&", "a" }[t % 4];
                else if (perBeat == 3)
                    text = juce::StringArray{ "", "&", "a" }[t % 3];
                else if (perBeat == 2)
                    text = "&";
                g.setColour (t % perBeat == 0 ? c.text : c.muted);
                g.drawText (text, col.withY (0).withHeight (kHeaderH), juce::Justification::centred);
            }
        }
        g.setColour (c.muted);
        g.drawText (juce::String::fromUTF8 ("\xE2\x86\x92") + "1",
                    juce::Rectangle<int> (area.getRight() - kLandingW, 0, kLandingW, kHeaderH),
                    juce::Justification::centred);

        g.setFont (dp::theme::font (13.0f));
        for (std::size_t r = 0; r < rows_.size(); ++r)
        {
            const int y = kHeaderH + (int) r * kRowH;
            const auto label = juce::Rectangle<int> (0, y, kLabelW, kRowH - 1);
            g.setColour (c.panel);
            g.fillRect (label);
            g.setColour (c.text);
            g.drawText (r < labels_.size() ? labels_[r] : juce::String(), label.reduced (8, 0),
                        juce::Justification::centredLeft, true);
            for (std::size_t v = 0; v < bars_.size(); ++v)
            {
                const auto& vb = bars_[v];
                const auto from = fillFrom (vb.bar);
                const int perBeat = std::max (1, (int) vb.ticksPerBar / std::max (1, (int) vb.sigNum));
                for (int t = 0; t < vb.ticksPerBar; ++t)
                {
                    const auto cell = columnOf (v, t).withY (y).withHeight (kRowH - 1);
                    g.setColour (t >= from ? c.fillZone : c.cell);
                    g.fillRect (cell);
                    g.setColour (t % perBeat == 0 ? c.beatLine : c.line);
                    g.fillRect (cell.withWidth (t == 0 ? 2 : 1));
                }
            }
        }
        // The notes, then the pick's outline.
        for (std::size_t v = 0; v < bars_.size(); ++v)
        {
            const auto& bar = bars_[v].bar;
            for (const auto* list : { &bar.groove, &bar.locked })
                for (const auto& e : *list)
                    if (const auto r = rowIndex (e.piece))
                        BarLabGlyph::draw (g, cellOf (v, e.tick, *r).toFloat(), e, c.noteColour (e));
            // The cells the user keeps silent: a cross.
            if (v < edits_.size())
                for (const auto& e : edits_[v])
                    if (const auto r = rowIndex (e.piece); r && e.velocity == 0)
                    {
                        const auto x = cellOf (v, e.tick, *r).toFloat().withSizeKeepingCentre (9.0f, 9.0f);
                        g.setColour (c.silent);
                        g.drawLine (x.getX(), x.getY(), x.getRight(), x.getBottom(), 2.0f);
                        g.drawLine (x.getX(), x.getBottom(), x.getRight(), x.getY(), 2.0f);
                    }
            if (bar.landing && v + 1 == bars_.size())
                if (const auto r = rowIndex (bar.landing->piece))
                {
                    const auto land =
                        juce::Rectangle<int> (area.getRight() - kLandingW, kHeaderH + *r * kRowH, kLandingW, kRowH - 1);
                    BarLabGlyph::draw (g, land.toFloat(), *bar.landing, c.noteColour (*bar.landing));
                }
        }
        // Each pick's outline, around its glyph (the block on the cell's floor, or the dot).
        g.setColour (c.select);
        for (const auto& p : sel_)
            if (const auto r = rowIndex (p.row))
                if (const auto* e = noteAt (p))
                {
                    const auto cell = cellOf (p.view, p.tick, *r).toFloat();
                    g.drawRoundedRectangle (BarLabGlyph::bounds (cell, *e).expanded (3.0f).getIntersection (cell), 3.0f,
                                            2.0f);
                }
        if (! band_.isEmpty())
        {
            g.setColour (c.select.withAlpha (0.15f));
            g.fillRect (band_);
            g.setColour (c.select);
            g.drawRect (band_, 1);
        }
        // The playhead, as a DAW draws it: a line down the rows with a marker in the header.
        if (playhead_)
        {
            const int x = playheadX (*playhead_);
            g.setColour (c.text.withAlpha (0.9f));
            g.fillRect (x - 1, 0, 2, getHeight());
            juce::Path marker;
            marker.addTriangle ((float) x - 5.0f, 0.0f, (float) x + 5.0f, 0.0f, (float) x, 7.0f);
            g.fillPath (marker);
        }
    }

    /**
     * @param p a place in one of the bars shown.
     * @return the x of that place: the bars share the width between the labels and the landing,
     * each as wide as its steps.
     */
    int playheadX (const dp::ViewPlayhead& p) const
    {
        if (p.view >= bars_.size() || bars_[p.view].ticksPerBar <= 0) return kLabelW;
        const int left = columnOf (p.view, 0).getX();
        const int right = columnOf (p.view, (int) bars_[p.view].ticksPerBar - 1).getRight();
        return left + juce::roundToInt ((double) (right - left) * std::clamp (p.phase, 0.0, 1.0));
    }

    /** Move the playhead line (nothing: no line); only the strips it leaves and reaches are redrawn. */
    void setPlayhead (std::optional<dp::ViewPlayhead> p)
    {
        const auto old = playhead_;
        playhead_ = p;
        for (const auto& ph : { old, playhead_ })
            if (ph) repaint (playheadX (*ph) - 6, 0, 12, getHeight());
    }

    /** @return where the playhead line is, if it is in the bars shown. */
    std::optional<dp::ViewPlayhead> playhead() const noexcept { return playhead_; }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        bandFrom_.reset();
        // A row's name: its menu.
        if (e.x < kLabelW && e.y >= kHeaderH)
        {
            const int r = (e.y - kHeaderH) / kRowH;
            if (r < (int) rows_.size() && onRowMenu) onRowMenu (rows_[(std::size_t) r], e.getScreenPosition());
            return;
        }
        const auto p = pickAt (e.getPosition());
        const bool more = e.mods.isShiftDown() || e.mods.isCommandDown();
        if (p && noteAt (*p) != nullptr)
        {
            if (more)
                togglePick (*p);
            else if (std::find (sel_.begin(), sel_.end(), *p) == sel_.end())
                setPick (p);
            return;
        }
        // An empty cell: a drag picks every note it covers; a plain click lets the picks go.
        if (! more) setPick (std::nullopt);
        bandFrom_ = e.getPosition();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! bandFrom_) return;
        band_ = juce::Rectangle<int> (*bandFrom_, e.getPosition());
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! bandFrom_) return;
        bandFrom_.reset();
        if (band_.getWidth() < 4 && band_.getHeight() < 4)
        {
            band_ = {};
            repaint();
            return;
        }
        auto sel = e.mods.isShiftDown() || e.mods.isCommandDown() ? sel_ : std::vector<Pick>{};
        for (std::size_t v = 0; v < bars_.size(); ++v)
            for (int t = 0; t < bars_[v].ticksPerBar; ++t)
                for (std::size_t r = 0; r < rows_.size(); ++r)
                {
                    const Pick p{ v, (std::uint16_t) t, rows_[r] };
                    if (cellOf (v, t, (int) r).intersects (band_) && noteAt (p) != nullptr
                        && std::find (sel.begin(), sel.end(), p) == sel.end())
                        sel.push_back (p);
                }
        band_ = {};
        setSelection (std::move (sel));
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const auto p = pickAt (e.getPosition()); p && onDoubleClick) onDoubleClick (*p);
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const auto p = pickAt (e.getPosition());
        if (! p || noteAt (*p) == nullptr || ! onWheel || w.deltaY == 0.0f)
        {
            juce::Component::mouseWheelMove (e, w); // the viewport scrolls
            return;
        }
        setPick (p);
        onWheel (*p, w.deltaY > 0.0f ? 1 : -1, e.mods.isCommandDown() || e.mods.isCtrlDown());
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey && pick_)
        {
            setPick (std::nullopt);
            return true;
        }
        if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && pick_ && onSilence)
        {
            onSilence();
            return true;
        }
        return false;
    }

    /**
     * @param pos a point in the grid.
     * @return the cell under it, or nullopt (the labels, the header, the landing column).
     */
    std::optional<Pick> pickAt (juce::Point<int> pos) const
    {
        const int r = (pos.y - kHeaderH) / kRowH;
        if (pos.y < kHeaderH || r < 0 || r >= (int) rows_.size()) return std::nullopt;
        for (std::size_t v = 0; v < bars_.size(); ++v)
            for (int t = 0; t < bars_[v].ticksPerBar; ++t)
                if (columnOf (v, t).getHorizontalRange().contains (pos.x))
                    return Pick{ v, (std::uint16_t) t, rows_[(std::size_t) r] };
        return std::nullopt;
    }

    /**
     * @param view a bar of the view.
     * @param tick a tick of it.
     * @param row a row index.
     * @return the cell.
     */
    juce::Rectangle<int> cellOf (std::size_t view, int tick, int row) const
    { return columnOf (view, tick).withY (kHeaderH + row * kRowH).withHeight (kRowH - 1); }

private:
    /** @return the column of a step: the bars share the width between the labels and the landing. */
    juce::Rectangle<int> columnOf (std::size_t view, int tick) const
    {
        int steps = 0, before = 0;
        for (std::size_t v = 0; v < bars_.size(); ++v)
        {
            if (v == view) before = steps;
            steps += bars_[v].ticksPerBar;
        }
        const float w = (float) (getWidth() - kLabelW - kLandingW) / (float) std::max (1, steps);
        const int x0 = kLabelW + juce::roundToInt (w * (float) (before + tick));
        const int x1 = kLabelW + juce::roundToInt (w * (float) (before + tick + 1));
        return { x0, 0, x1 - x0, getHeight() };
    }

    /** @return the tick the bar's fill takes over from (past the bar when it has none). */
    static int fillFrom (const dp::Bar& bar)
    {
        int from = 0x7FFF;
        if (bar.isFill)
            for (const auto& e : bar.groove)
                if (e.origin == dp::NoteOrigin::Fill && e.tick > 0) from = std::min (from, (int) e.tick);
        return from;
    }

    std::optional<int> rowIndex (dp::Piece p) const
    {
        const auto row = dp::rowOf (p);
        for (std::size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i] == row) return (int) i;
        return std::nullopt;
    }

    std::vector<DrumPersonaProcessor::ViewBar> bars_;
    std::optional<dp::ViewPlayhead> playhead_;
    std::vector<dp::Piece> rows_;
    std::vector<juce::String> labels_;
    std::vector<std::vector<dp::NoteEdit>> edits_;
    BarLabColours colours_;
    std::optional<Pick> pick_;
    std::vector<Pick> sel_;                    // every note picked, pick_ last
    std::optional<juce::Point<int>> bandFrom_; // a drag that picks the notes it covers
    juce::Rectangle<int> band_;
};

/** The song along the bottom: one box per bar, under its part's name, in its part's colour. */
class BarStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    BarStrip()
    {
        setComponentID ("barlab.strip");
        setTitle (TRANS ("The song's bars"));
        setTooltip (TRANS ("Click a bar to see it"));
    }

    std::function<void (std::uint64_t)> onPickBar;
    /** A drag across bars: the first one and how many (2 to 4). */
    std::function<void (std::uint64_t, std::size_t)> onPickBars;

    /**
     * @param proc the processor (its song).
     * @param shown the first bar shown.
     * @param count how many are shown.
     */
    void update (const DrumPersonaProcessor& proc, std::uint64_t shown, std::size_t count,
                 std::vector<bool> edited = {})
    {
        proc_ = &proc;
        shown_ = shown;
        count_ = count;
        edited_ = std::move (edited);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        if (proc_ == nullptr) return;
        const auto theme = proc_->currentTheme();
        const auto c = BarLabColours::of (theme);
        g.fillAll (c.panel);
        const auto& song = proc_->structure_;
        const auto total = song.totalBars();
        if (total == 0) return;
        const auto litPart = playing_ ? song.partAtNoLoop ((std::uint32_t) *playing_) : std::nullopt;
        g.setFont (dp::theme::font (11.0f));
        for (std::size_t i = 0; i < song.size(); ++i)
        {
            const auto* part = song.at (i);
            const std::uint64_t first = song.barStartOf (i).value_or (0);
            const auto bars = (std::uint64_t) part->bars * part->reps;
            const auto [tint, picked] = PartRow::tintOf (*proc_, theme, i);
            juce::ignoreUnused (picked);
            const bool lit = litPart && *litPart == i; // the part that plays
            // A part that plays is lit: its band and its bars take the text's colour, the bar that plays most.
            const auto bandTint = lit ? tint.interpolatedWith (c.text, 0.4f) : tint;
            const auto band = partBand (i);
            g.setColour (bandTint);
            g.fillRect (band);
            if (lit)
            {
                g.setColour (c.text);
                g.fillRect (band.withTop (band.getBottom() - 2));
            }
            g.setColour (dp::theme::readableOn (bandTint));
            g.drawText (PartRow::kindLabel (part->kind), band.reduced (4, 0), juce::Justification::centredLeft, true);
            for (std::uint64_t b = first; b < first + bars; ++b)
            {
                const auto box = barBox (b);
                const auto cell = c.back.interpolatedWith (tint, (b - first) % 2 == 0 ? 0.70f : 0.55f);
                g.setColour (playing_ && *playing_ == b ? cell.interpolatedWith (c.text, 0.5f)
                                 : lit                  ? cell.interpolatedWith (c.text, 0.15f)
                                                        : cell);
                g.fillRect (box);
                if (b < edited_.size() && edited_[(std::size_t) b])
                {
                    g.setColour (c.text);
                    g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f)
                                       .withPosition ((float) box.getX() + 3.0f, (float) box.getBottom() - 9.0f));
                }
                if (part->locked)
                    paintLock (
                        g, box.withTrimmedTop (box.getHeight() - 12).withTrimmedLeft (box.getWidth() - 12).toFloat(),
                        c.text);
                if (b >= shown_ && b < shown_ + count_)
                {
                    g.setColour (c.select);
                    g.fillRect (box.withTop (box.getBottom() - 3));
                }
                if (b == shown_)
                {
                    g.setColour (c.text);
                    g.drawRect (box, 2);
                }
            }
        }
    }

    /** Light the bar that plays and its part (nothing: none); only the strip is redrawn when it changes. */
    void setPlaying (std::optional<std::uint64_t> bar)
    {
        if (bar == playing_) return;
        playing_ = bar;
        repaint();
    }

    /** @return the bar that is lit, if any. */
    std::optional<std::uint64_t> playing() const noexcept { return playing_; }

    /** @return the x where a bar starts: the song's bars share the strip's width. */
    int xOf (std::uint64_t b) const
    {
        const auto total = proc_ != nullptr ? proc_->structure_.totalBars() : 0;
        const auto area = getLocalBounds().reduced (8, 6);
        return area.getX()
            + juce::roundToInt ((float) area.getWidth() / (float) std::max<std::uint32_t> (1, total) * (float) b);
    }

    /** @return the box of a bar (under its part's band). */
    juce::Rectangle<int> barBox (std::uint64_t b) const
    {
        const auto area = getLocalBounds().reduced (8, 6);
        return { xOf (b), area.getY() + 18, std::max (1, xOf (b + 1) - xOf (b) - 2), area.getHeight() - 18 };
    }

    /** @return the band that names a part, over its bars. */
    juce::Rectangle<int> partBand (std::size_t i) const
    {
        if (proc_ == nullptr || i >= proc_->structure_.size()) return {};
        const auto area = getLocalBounds().reduced (8, 6);
        const std::uint64_t first = proc_->structure_.barStartOf (i).value_or (0);
        const auto* part = proc_->structure_.at (i);
        const auto bars = (std::uint64_t) part->bars * part->reps;
        return { xOf (first), area.getY(), xOf (first + bars) - xOf (first) - 2, 16 };
    }

    void mouseDown (const juce::MouseEvent& e) override { dragFrom_ = barAt (e.x); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (proc_ == nullptr) return;
        const auto b = barAt (std::clamp (e.x, 8, getWidth() - 9));
        if (! b) return;
        if (dragFrom_ && *dragFrom_ != *b && ! e.mouseWasClicked() && onPickBars)
        {
            const auto first = std::min (*dragFrom_, *b);
            onPickBars (first, (std::size_t) std::min<std::uint64_t> (4, std::max (*dragFrom_, *b) - first + 1));
            return;
        }
        if (onPickBar) onPickBar (*b);
    }

    /**
     * @param x a point across the strip.
     * @return the bar there, or nullopt.
     */
    std::optional<std::uint64_t> barAt (int x) const
    {
        const auto total = proc_ != nullptr ? proc_->structure_.totalBars() : 0;
        const auto area = getLocalBounds().reduced (8, 6);
        if (total == 0 || x < area.getX() || x >= area.getRight()) return std::nullopt;
        return (std::uint64_t) ((x - area.getX()) * (std::int64_t) total / std::max (1, area.getWidth()));
    }

private:
    /** A small padlock: the bar's part is locked. */
    static void paintLock (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
    {
        g.setColour (colour.withAlpha (0.85f));
        const auto body = r.removeFromBottom (r.getHeight() * 0.55f);
        g.fillRoundedRectangle (body, 1.0f);
        juce::Path shackle;
        shackle.addCentredArc (body.getCentreX(), body.getY(), body.getWidth() * 0.32f, r.getHeight() * 0.8f, 0.0f,
                               -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.strokePath (shackle, juce::PathStrokeType (1.2f));
    }

    const DrumPersonaProcessor* proc_{ nullptr };
    std::uint64_t shown_{ 0 };
    std::size_t count_{ 1 };
    std::vector<bool> edited_; // per bar: it holds an edit
    std::optional<std::uint64_t> playing_; // the bar that plays, lit with its part
    std::optional<std::uint64_t> dragFrom_;
};

/** The legend: each glyph and what it means. */
class BarLabLegend : public juce::Component
{
public:
    static constexpr int kLineH = 20, kLines = 10;

    void setColours (const BarLabColours& c)
    {
        colours_ = c;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours_;
        auto ev = [] (dp::Piece p, dp::NoteOrigin o) {
            dp::Event e;
            e.piece = p;
            e.velocity = 100;
            e.origin = o;
            return e;
        };
        struct Line
        {
            std::vector<dp::Event> glyphs;
            juce::String text;
        };
        const Line lines[] = {
            { { ev (dp::Piece::Snare, dp::NoteOrigin::Groove) }, TRANS ("composed") },
            { { ev (dp::Piece::Snare, dp::NoteOrigin::Accent) }, TRANS ("an accent of the drummer") },
            { { ev (dp::Piece::Snare, dp::NoteOrigin::Fill) }, TRANS ("the fill") },
            { { ev (dp::Piece::Snare, dp::NoteOrigin::Edit) }, TRANS ("your note, kept when recomposed") },
            { {}, juce::String::fromUTF8 ("\xE2\x9C\x95 ") + TRANS ("a cell you keep silent") },
            { {}, TRANS ("a block's height is its velocity") },
            { { ev (dp::Piece::ClosedHat, dp::NoteOrigin::Groove), ev (dp::Piece::HalfOpenHat, dp::NoteOrigin::Groove),
                ev (dp::Piece::OpenHat, dp::NoteOrigin::Groove), ev (dp::Piece::PedalHat, dp::NoteOrigin::Groove) },
              TRANS ("hat closed, half, open, foot") },
            { {}, juce::String::fromUTF8 ("\xE2\x86\x92") + "1: " + TRANS ("the crash a fill lands on") },
            { {}, TRANS ("Double-click: add, silence, give back") },
            { {}, TRANS ("Wheel: velocity; Ctrl: the hi-hat opens") },
        };
        g.setFont (dp::theme::font (12.0f));
        int y = 0;
        for (const auto& line : lines)
        {
            auto row = juce::Rectangle<int> (0, y, getWidth(), kLineH);
            if (! line.glyphs.empty())
            {
                auto icons = row.removeFromLeft (16 * (int) line.glyphs.size() + 6);
                for (const auto& e : line.glyphs)
                    BarLabGlyph::draw (g, icons.removeFromLeft (16).toFloat().withSizeKeepingCentre (16.0f, 18.0f), e,
                                       c.noteColour (e));
            }
            g.setColour (line.glyphs.empty() ? c.muted : c.text);
            g.drawText (line.text, row, juce::Justification::centredLeft, true);
            y += kLineH;
        }
    }

private:
    BarLabColours colours_;
};

/** What can be done to the picked note: its velocity, silence it, give the composed note back. */
class NoteControls : public juce::Component
{
public:
    static constexpr int kH = 88;

    /** @param idPrefix the components' ids' start ("barlab.note", "barlab.selbar"). */
    explicit NoteControls (const juce::String& idPrefix)
    {
        velocity.setComponentID (idPrefix + ".velocity");
        silence.setComponentID (idPrefix + ".silence");
        restore.setComponentID (idPrefix + ".restore");
        velocity.setSliderStyle (juce::Slider::LinearHorizontal);
        velocity.setRange (1.0, 127.0, 1.0);
        velocity.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 20);
        // One undo step per gesture: a drag commits when it ends, a key or a click at once.
        velocity.onValueChange = [this] {
            if (! velocity.isMouseButtonDown() && onVelocity) onVelocity ((int) velocity.getValue());
        };
        velocity.onDragEnd = [this] {
            if (onVelocity) onVelocity ((int) velocity.getValue());
        };
        silence.onClick = [this] {
            if (onSilence) onSilence();
        };
        restore.onClick = [this] {
            if (onRestore) onRestore();
        };
        copy.setComponentID (idPrefix + ".copy");
        paste.setComponentID (idPrefix + ".paste");
        copy.onClick = [this] {
            if (onCopy) onCopy();
        };
        paste.onClick = [this] {
            if (onPaste) onPaste();
        };
        for (auto* c : std::initializer_list<juce::Component*>{ &velocity, &silence, &restore, &copy, &paste })
            addAndMakeVisible (c);
        applyTexts();
    }

    std::function<void (int)> onVelocity;
    std::function<void()> onSilence, onRestore, onCopy, onPaste;

    void applyTexts()
    {
        velocity.setTooltip (TRANS ("The note's velocity (the wheel over the note too)"));
        silence.setButtonText (TRANS ("Silence"));
        silence.setTooltip (TRANS ("Keep this row silent here, whatever the drummer plays (Delete)"));
        restore.setButtonText (TRANS ("Composed"));
        restore.setTooltip (TRANS ("Take your edit back: the drummer's note plays here again"));
        copy.setButtonText (TRANS ("Copy"));
        copy.setTooltip (TRANS ("Copy the picked notes (Cmd+C)"));
        paste.setButtonText (TRANS ("Paste"));
        paste.setTooltip (TRANS ("Paste the notes copied, from the picked note's step (Cmd+V)"));
    }

    /**
     * @param note the picked note, or nullptr (nothing picked: the controls are greyed).
     * @param edited whether the user set it (Composed then gives the drummer's back).
     */
    void show (const dp::Event* note, bool edited, bool canPaste = false)
    {
        velocity.setEnabled (note != nullptr);
        silence.setEnabled (note != nullptr);
        restore.setEnabled (edited);
        copy.setEnabled (note != nullptr);
        paste.setEnabled (canPaste);
        if (note != nullptr && ! velocity.isMouseButtonDown()) // never under the user's drag
            velocity.setValue (note->velocity, juce::dontSendNotification);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        velocity.setBounds (r.removeFromTop (26));
        r.removeFromTop (4);
        auto row = r.removeFromTop (26);
        silence.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (0, 0).withTrimmedRight (2));
        restore.setBounds (row.withTrimmedLeft (2));
        r.removeFromTop (4);
        auto row2 = r.removeFromTop (26);
        copy.setBounds (row2.removeFromLeft (row2.getWidth() / 2).withTrimmedRight (2));
        paste.setBounds (row2.withTrimmedLeft (2));
    }

    juce::Slider velocity;
    juce::TextButton silence, restore, copy, paste;
};

/** The bar's choices: which bars an edit belongs to, clear them, export the bar. */
class BarControls : public juce::Component
{
public:
    static constexpr int kH = 148;

    BarControls()
    {
        const char* ids[] = { "barlab.scope.bar", "barlab.scope.repeats", "barlab.scope.part" };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = scope[(std::size_t) i];
            b.setComponentID (ids[i]);
            b.setClickingTogglesState (true);
            b.setRadioGroupId (0x73636f70); // "scop"
            b.onClick = [this, i] {
                if (scope[(std::size_t) i].getToggleState() && onScope) onScope ((dp::EditScope) i);
            };
            addAndMakeVisible (b);
        }
        scope[0].setToggleState (true, juce::dontSendNotification);
        clear.setComponentID ("barlab.clear");
        exportMid.setComponentID ("barlab.export");
        clear.onClick = [this] {
            if (onClear) onClear();
        };
        exportMid.onClick = [this] {
            if (onExport) onExport();
        };
        addAndMakeVisible (clear);
        addAndMakeVisible (exportMid);
        copyBar.setComponentID ("barlab.copyBar");
        pasteBar.setComponentID ("barlab.pasteBar");
        freeze.setComponentID ("barlab.freeze");
        copyBar.onClick = [this] {
            if (onCopyBar) onCopyBar();
        };
        pasteBar.onClick = [this] {
            if (onPasteBar) onPasteBar();
        };
        freeze.onClick = [this] {
            if (onFreeze) onFreeze();
        };
        addAndMakeVisible (copyBar);
        addAndMakeVisible (pasteBar);
        addAndMakeVisible (freeze);
        applyTexts();
    }

    std::function<void (dp::EditScope)> onScope;
    std::function<void()> onClear, onExport, onCopyBar, onPasteBar, onFreeze;

    void applyTexts()
    {
        scope[0].setButtonText (TRANS ("Bar"));
        scope[1].setButtonText (TRANS ("Repeats"));
        scope[2].setButtonText (TRANS ("Part"));
        scope[0].setTooltip (TRANS ("Your edits go on this bar only"));
        scope[1].setTooltip (TRANS ("Your edits go on this bar of the part, on every repeat"));
        scope[2].setTooltip (TRANS ("Your edits go on every bar of the part"));
        clear.setButtonText (TRANS ("Clear edits"));
        clear.setTooltip (TRANS ("Take back every edit of these bars (the choice above)"));
        exportMid.setButtonText (TRANS ("Export .mid"));
        exportMid.setTooltip (TRANS ("This bar as it plays, in a MIDI file"));
        copyBar.setButtonText (TRANS ("Copy bar"));
        copyBar.setTooltip (TRANS ("Copy every note of this bar as it plays"));
        pasteBar.setButtonText (TRANS ("Paste bar"));
        pasteBar.setTooltip (TRANS ("These bars play the bar copied, note for note (the choice above)"));
        freeze.setButtonText (TRANS ("Freeze bar"));
        freeze.setTooltip (
            TRANS ("Keep this bar as it plays now: recomposing no longer changes it (the choice above)"));
    }

    /**
     * @param s the scope shown.
     * @param anyEdit whether these bars have edits (Clear is greyed otherwise).
     */
    void show (dp::EditScope s, bool anyEdit, bool canPasteBar = false)
    {
        scope[(std::size_t) s].setToggleState (true, juce::dontSendNotification);
        clear.setEnabled (anyEdit);
        pasteBar.setEnabled (canPasteBar);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto seg = r.removeFromTop (24);
        const int w = seg.getWidth() / 3;
        for (std::size_t i = 0; i < 3; ++i) scope[i].setBounds (i == 2 ? seg : seg.removeFromLeft (w));
        r.removeFromTop (8);
        auto row = r.removeFromTop (26);
        clear.setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (2));
        exportMid.setBounds (row.withTrimmedLeft (2));
        r.removeFromTop (4);
        auto row2 = r.removeFromTop (26);
        copyBar.setBounds (row2.removeFromLeft (row2.getWidth() / 2).withTrimmedRight (2));
        pasteBar.setBounds (row2.withTrimmedLeft (2));
        r.removeFromTop (4);
        freeze.setBounds (r.removeFromTop (26));
    }

    std::array<juce::TextButton, 3> scope;
    juce::TextButton clear, exportMid, copyBar, pasteBar, freeze;
};

/** The inspector: folding cards, as the main window's sections, and a fold to a narrow rail. */
class BarLabInspector : public juce::Component
{
public:
    static constexpr int kOpenW = 240, kRailW = 34, kTitleH = 26;

    BarLabInspector()
    {
        setComponentID ("barlab.inspector");
        foldBtn_.setComponentID ("barlab.inspector.fold");
        foldBtn_.onClick = [this] {
            setOpen (! open_);
            if (onOpenChanged) onOpenChanged (open_);
        };
        addAndMakeVisible (foldBtn_);
        for (auto* card : { &selection_, &bar_, &legend_ })
        {
            card->fold.onToggle = [this] (bool) {
                resized();
                repaint();
            };
            addChildComponent (card->fold.bar);
            addChildComponent (card->fold.chevron);
            card->text.setJustificationType (juce::Justification::topLeft);
            card->text.setFont (dp::theme::font (12.5f));
            addChildComponent (card->text);
        }
        addChildComponent (legendView_);
        addChildComponent (note);
        addChildComponent (barCtl);
        legend_.fold.setOpen (false); // folded at first: the cards above need the height
        setOpen (true);
        applyTexts();
    }

    NoteControls note{ "barlab.note" }; // in the Selection card
    BarControls barCtl; // in the Bar card

    std::function<void (bool)> onOpenChanged;

    /** The words, in the current language. */
    void applyTexts()
    {
        selection_.setName (TRANS ("Selection"));
        bar_.setName (TRANS ("Bar"));
        legend_.setName (TRANS ("Legend"));
        note.applyTexts();
        barCtl.applyTexts();
        foldBtn_.setTooltip (open_ ? TRANS ("Fold the inspector") : TRANS ("Open the inspector"));
        foldBtn_.setButtonText (juce::String::fromUTF8 (open_ ? "\xE2\x96\xB6" : "\xE2\x97\x80"));
        repaint();
    }

    /** @return whether the inspector is open (not folded to its rail). */
    bool isOpen() const noexcept { return open_; }

    /**
     * Open it, or fold it to its rail.
     * @param open the state.
     */
    void setOpen (bool open)
    {
        open_ = open;
        for (auto* card : { &selection_, &bar_, &legend_ })
        {
            card->fold.bar.setVisible (open);
            card->fold.chevron.setVisible (open);
        }
        applyTexts();
        resized();
    }

    /**
     * The cards' texts and colours.
     * @param selection what the picked note is.
     * @param bar where the bar is.
     * @param colours the colours.
     */
    void show (const juce::String& selection, const juce::String& bar, const BarLabColours& colours)
    {
        selection_.text.setText (selection, juce::dontSendNotification);
        bar_.text.setText (bar, juce::dontSendNotification);
        colours_ = colours;
        for (auto* card : { &selection_, &bar_, &legend_ })
        {
            card->text.setColour (juce::Label::textColourId, colours.text);
            card->fold.setColour (colours.text);
        }
        legendView_.setColours (colours);
        repaint();
    }

    /** @return the selection card's text (tests). */
    juce::String selectionText() const { return selection_.text.getText(); }
    /** @return the bar card's text (tests). */
    juce::String barText() const { return bar_.text.getText(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours_.back);
        if (! open_)
        {
            g.setColour (colours_.muted);
            g.setFont (dp::theme::font (11.0f));
            juce::Graphics::ScopedSaveState keep (g);
            const auto centre = getLocalBounds().toFloat().getCentre();
            g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, centre.x, centre.y));
            g.drawText (TRANS ("Inspector").toUpperCase(), juce::Rectangle<float> (200.0f, 20.0f).withCentre (centre),
                        juce::Justification::centred);
            return;
        }
        for (const auto* card : { &selection_, &bar_, &legend_ })
        {
            g.setColour (colours_.panel);
            g.fillRoundedRectangle (card->area.toFloat(), 6.0f);
            g.setColour (colours_.muted);
            g.setFont (dp::theme::font (11.0f, juce::Font::bold));
            g.drawText (card->title().toUpperCase(), card->area.withHeight (kTitleH).reduced (10, 0),
                        juce::Justification::centredLeft, true);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (6);
        foldBtn_.setBounds (area.removeFromTop (24).removeFromRight (open_ ? 34 : area.getWidth()));
        area.removeFromTop (6);
        for (auto* card : { &selection_, &bar_, &legend_ })
        {
            card->text.setVisible (open_ && card != &legend_ && card->fold.isOpen());
            if (! open_)
            {
                card->area = {};
                continue;
            }
            const bool isLegend = card == &legend_;
            constexpr int textH = 50;
            const int body = ! card->fold.isOpen() ? 0
                : isLegend                         ? BarLabLegend::kLines * BarLabLegend::kLineH + 10
                : card == &selection_              ? textH + NoteControls::kH + 8
                                                   : textH + BarControls::kH;
            card->area = area.removeFromTop (kTitleH + body);
            area.removeFromTop (6);
            auto inner = card->area;
            const auto title = inner.removeFromTop (kTitleH);
            card->fold.bar.setBounds (title);
            card->fold.chevron.setBounds (
                title.withTrimmedRight (2).removeFromRight (26).withSizeKeepingCentre (22, 22));
            if (isLegend)
                legendView_.setBounds (inner.reduced (10, 2));
            else
            {
                card->text.setBounds (inner.removeFromTop (textH).reduced (6, 0));
                (card == &selection_ ? (juce::Component&) note : (juce::Component&) barCtl)
                    .setBounds (inner.reduced (10, 0).withTrimmedBottom (6));
            }
        }
        legendView_.setVisible (open_ && legend_.fold.isOpen());
        note.setVisible (open_ && selection_.fold.isOpen());
        barCtl.setVisible (open_ && bar_.fold.isOpen());
        repaint();
    }

private:
    struct Card
    {
        Card (const char* id, const char* title) : fold (id, title), name (title) {}
        SectionFold fold;
        juce::Label text;
        juce::Rectangle<int> area;
        juce::String name; // its title, in the current language
        const juce::String& title() const { return name; }
        void setName (const juce::String& n)
        {
            name = n;
            fold.setName (n);
        }
    };
    Card selection_{ "barlab.card.selection", "Selection" }, bar_{ "barlab.card.bar", "Bar" },
        legend_{ "barlab.card.legend", "Legend" };
    BarLabLegend legendView_;
    juce::TextButton foldBtn_;
    BarLabColours colours_;
    bool open_{ true };
};

/** Everything in the Bar Lab's window. */
class BarLabPanel : public juce::Component, private juce::Timer
{
public:
    /**
     * @param proc the processor.
     * @param labelOf a pad's name on a layer's kit.
     */
    BarLabPanel (DrumPersonaProcessor& proc, std::function<juce::String (dp::plug::LayerId, dp::Piece)> labelOf)
        : proc_ (proc), labelOf_ (std::move (labelOf))
    {
        setComponentID ("barlab.panel");
        layer_ = proc.editedLayer();
        for (auto* b : { &prevBtn_, &nextBtn_, &drumsBtn_, &percBtn_, &recomposeBtn_, &followBtn_, &moreBtn_, &undoBtn_,
                         &redoBtn_ })
            addAndMakeVisible (b);
        undoBtn_.setComponentID ("barlab.undo");
        redoBtn_.setComponentID ("barlab.redo");
        undoBtn_.setButtonText (juce::String::fromUTF8 ("\xE2\x86\xB6"));
        redoBtn_.setButtonText (juce::String::fromUTF8 ("\xE2\x86\xB7"));
        undoBtn_.onClick = [this] {
            proc_.undoBarNotes();
            refresh();
        };
        redoBtn_.onClick = [this] {
            proc_.redoBarNotes();
            refresh();
        };
        prevBtn_.setComponentID ("barlab.prev");
        nextBtn_.setComponentID ("barlab.next");
        drumsBtn_.setComponentID ("barlab.drums");
        percBtn_.setComponentID ("barlab.percussion");
        recomposeBtn_.setComponentID ("barlab.recompose");
        followBtn_.setComponentID ("barlab.follow");
        moreBtn_.setComponentID ("barlab.more");
        prevBtn_.setButtonText (juce::String::fromUTF8 ("\xE2\x97\x80"));
        nextBtn_.setButtonText (juce::String::fromUTF8 ("\xE2\x96\xB6"));
        prevBtn_.onClick = [this] {
            step (-1);
        };
        nextBtn_.onClick = [this] {
            step (+1);
        };
        for (auto* b : { &drumsBtn_, &percBtn_ })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (0x6261726c); // "barl"
        }
        drumsBtn_.onClick = [this] {
            setLayer (dp::plug::LayerId::Drums);
        };
        percBtn_.onClick = [this] {
            setLayer (dp::plug::LayerId::Percussion);
        };
        recomposeBtn_.onClick = [this] {
            if (const auto place = proc_.structure_.locate (bar_))
            {
                proc_.newPartTake (place->part, false);
                refresh();
            }
        };
        followBtn_.setClickingTogglesState (true);
        followBtn_.setToggleState (true, juce::dontSendNotification);
        moreBtn_.onClick = [this] {
            allRows_ = ! allRows_;
            refresh();
        };
        chip_.setComponentID ("barlab.chip");
        chip_.setJustificationType (juce::Justification::centred);
        chip_.setFont (dp::theme::font (12.5f));
        addAndMakeVisible (chip_);
        grid_.onPick = [this] (std::optional<BarLabGrid::Pick>) {
            showInspector();
            resized(); // the selection bar shows or goes
        };
        grid_.onDoubleClick = [this] (const BarLabGrid::Pick& p) {
            toggleAt (p);
        };
        grid_.onWheel = [this] (const BarLabGrid::Pick& p, int steps, bool opening) {
            wheelAt (p, steps, opening);
        };
        grid_.onSilence = [this] {
            silencePick();
        };
        for (auto* n : { &inspector_.note, &selBar_ })
        {
            n->onVelocity = [this] (int v) {
                setPickVelocity (v);
            };
            n->onSilence = [this] {
                silencePick();
            };
            n->onRestore = [this] {
                restorePick();
            };
            n->onCopy = [this] {
                copyNotes();
            };
            n->onPaste = [this] {
                pasteNotes();
            };
        }
        grid_.onRowMenu = [this] (dp::Piece row, juce::Point<int> at) {
            showRowMenu (row, at);
        };
        strip_.onPickBars = [this] (std::uint64_t first, std::size_t n) {
            followBtn_.setToggleState (false, juce::dontSendNotification);
            count_ = n;
            showBar (first);
        };
        inspector_.barCtl.onCopyBar = [this] {
            barClip_ = playsOf (targetView());
            hasBarClip_ = true;
            showInspector();
        };
        inspector_.barCtl.onPasteBar = [this] {
            if (hasBarClip_) playBarAs (barClip_, TRANS ("Paste a bar"));
        };
        inspector_.barCtl.onFreeze = [this] {
            playBarAs (playsOf (targetView()), TRANS ("Freeze a bar"));
        };
        addChildComponent (selBar_);
        inspector_.barCtl.onScope = [this] (dp::EditScope sc) {
            scope_ = sc;
            showInspector();
        };
        inspector_.barCtl.onClear = [this] {
            clearEdits();
        };
        inspector_.barCtl.onExport = [this] {
            exportBar();
        };
        viewport_.setViewedComponent (&grid_, false);
        viewport_.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport_);
        strip_.onPickBar = [this] (std::uint64_t b) {
            followBtn_.setToggleState (false, juce::dontSendNotification);
            count_ = 1;
            showBar (b);
        };
        addAndMakeVisible (strip_);
        inspector_.setOpen (proc.barLabInspectorOpen);
        inspector_.onOpenChanged = [this] (bool open) {
            proc_.barLabInspectorOpen = open;
            resized();
        };
        addAndMakeVisible (inspector_);
        tip_.attachTo (*this);
        applyTexts();
        const auto playing = proc.currentBar_.load (std::memory_order_relaxed);
        showBar (proc.playing_.load (std::memory_order_relaxed) ? playing : 0);
        startTimerHz (kTimerHz);
    }

    ~BarLabPanel() override { stopTimer(); }

    /** The words, in the current language. */
    void applyTexts()
    {
        prevBtn_.setTooltip (TRANS ("The bar before"));
        nextBtn_.setTooltip (TRANS ("The bar after"));
        drumsBtn_.setButtonText (TRANS ("Drums"));
        percBtn_.setButtonText (TRANS ("Percussion"));
        drumsBtn_.setTooltip (TRANS ("The drummer's notes"));
        percBtn_.setTooltip (TRANS ("The percussionist's notes"));
        recomposeBtn_.setButtonText (TRANS ("Recompose"));
        recomposeBtn_.setTooltip (TRANS ("A new take of this bar's part"));
        followBtn_.setButtonText (TRANS ("Follow"));
        followBtn_.setTooltip (TRANS ("Keep the view on the bar that plays"));
        selBar_.applyTexts();
        inspector_.applyTexts();
        refresh();
    }

    /**
     * Show a bar (the view starts there).
     * @param bar an absolute bar.
     */
    void showBar (std::uint64_t bar)
    {
        if (bar != bar_) grid_.setPick (std::nullopt);
        bar_ = bar;
        refresh();
    }

    /** @return the first bar shown. */
    std::uint64_t shownBar() const noexcept { return bar_; }
    /** @return the layer shown. */
    dp::plug::LayerId shownLayer() const noexcept { return layer_; }
    /** @return the grid (tests). */
    BarLabGrid& grid() noexcept { return grid_; }
    /** @return the strip (tests). */
    BarStrip& strip() noexcept { return strip_; }
    /** @return the inspector (tests). */
    BarLabInspector& inspector() noexcept { return inspector_; }
    /** @return the part chip's text (tests). */
    juce::String chipText() const { return chip_.getText(); }
    /** @return whether the view follows the bar that plays. */
    bool following() const { return followBtn_.getToggleState(); }
    /** @param on whether the view follows the bar that plays (the Follow button). */
    void setFollowing (bool on) { followBtn_.setToggleState (on, juce::dontSendNotification); }

    /**
     * One step of the playhead (the timer's): where it is now, moved on from the last audio block
     * by the clock; the line in the bars shown (none when stopped or when it is in another bar);
     * and, when Follow is on, the view paged to the playing bar once the playhead leaves it.
     */
    void followStep()
    {
        if (! proc_.playing_.load (std::memory_order_relaxed))
        {
            grid_.setPlayhead (std::nullopt);
            strip_.setPlaying (std::nullopt);
            return;
        }
        const auto clock = proc_.playClock_.read();
        const double now = (double) juce::Time::getMillisecondCounterHiRes() * 0.001;
        const double lead = 2.0 / kTimerHz + proc_.visualOffsetMs() * 0.001; // as the rhythm visualizer's
        auto at = dp::positionAt (clock, now, lead);
        if (clock.bar == 0) at.bar = proc_.currentBar_.load (std::memory_order_relaxed); // before the first block
        if (followBtn_.getToggleState())
        {
            const auto first = dp::pageFirstBar (at.bar, bar_, grid_.bars().size());
            if (first != bar_) showBar (first);
        }
        grid_.setPlayhead (dp::playheadInView (at, bar_, grid_.bars().size()));
        strip_.setPlaying (at.bar);
    }

    /** Compose the bars shown again and redraw (the song, its settings or the bar changed). */
    void refresh()
    {
        const auto theme = proc_.currentTheme();
        colours_ = BarLabColours::of (theme);
        const bool perc = layer_ == dp::plug::LayerId::Percussion;
        percBtn_.setEnabled (proc_.hasLayer (dp::plug::LayerId::Percussion));
        if (perc && ! percBtn_.isEnabled()) layer_ = dp::plug::LayerId::Drums;
        drumsBtn_.setToggleState (layer_ == dp::plug::LayerId::Drums, juce::dontSendNotification);
        percBtn_.setToggleState (layer_ == dp::plug::LayerId::Percussion, juce::dontSendNotification);

        // 1 to 4 bars, never past the song's end (its ending bar aside).
        const auto total = (std::uint64_t) proc_.structure_.totalBars();
        const auto room = bar_ < total ? total - bar_ : 1;
        auto bars = proc_.barsForView (layer_, bar_, (std::size_t) std::min<std::uint64_t> (count_, room));
        std::vector<dp::Piece> played;
        for (const auto& vb : bars)
            for (const auto* list : { &vb.bar.groove, &vb.bar.locked })
                for (const auto& e : *list) played.push_back (e.piece);
        for (const auto& vb : bars)
            if (vb.bar.landing) played.push_back (vb.bar.landing->piece);
        const auto kit = proc_.layer (layer_).kit_.load();
        auto rows = dp::barLabRows (played, kit.get(), allRows_, layer_ == dp::plug::LayerId::Percussion);
        std::vector<juce::String> labels;
        labels.reserve (rows.size());
        for (auto p : rows) labels.push_back (labelOf_ ? labelOf_ (layer_, p) : juce::String());
        std::vector<std::vector<dp::NoteEdit>> edits;
        edits.reserve (bars.size());
        for (std::size_t v = 0; v < bars.size(); ++v)
            edits.push_back (dp::resolveEdits (proc_.barEdits (layer_), proc_.structure_, bar_ + v));
        grid_.show (std::move (bars), std::move (rows), std::move (labels), std::move (edits), colours_);
        undoBtn_.setEnabled (proc_.canUndoBarNotes());
        redoBtn_.setEnabled (proc_.canRedoBarNotes());
        undoBtn_.setTooltip (proc_.canUndoBarNotes() ? TRANS ("Undo") + ": " + proc_.barNotesUndoText()
                                                     : TRANS ("Nothing to undo"));
        redoBtn_.setTooltip (proc_.canRedoBarNotes() ? TRANS ("Redo") + ": " + proc_.barNotesRedoText()
                                                     : TRANS ("Nothing to redo"));
        moreBtn_.setButtonText (allRows_ ? TRANS ("Fewer pieces") : TRANS ("More pieces"));
        moreBtn_.setTooltip (allRows_ ? TRANS ("Only the pieces that play and the everyday ones")
                                      : TRANS ("Every piece of the kit"));

        // The chip: the part, the bar in it, the bar in the song.
        const auto& song = proc_.structure_;
        juce::String chip;
        juce::Colour tint = colours_.panel;
        if (const auto place = song.locate (bar_))
        {
            const auto* part = song.at (place->part);
            tint = PartRow::tintOf (proc_, theme, place->part).first;
            chip = PartRow::kindLabel (part->kind) + juce::String::fromUTF8 (" \xC2\xB7 ")
                + juce::String ((int) place->rep * part->bars + place->barInPart + 1) + "/"
                + juce::String ((int) part->bars * part->reps) + juce::String::fromUTF8 (" \xC2\xB7 ")
                + (grid_.bars().size() > 1 ? fillIn (TRANS ("bars %1 to %2"),
                                                     { juce::String ((juce::int64) bar_ + 1),
                                                       juce::String ((juce::int64) (bar_ + grid_.bars().size())) })
                                           : fillIn (TRANS ("bar %1"), { juce::String ((juce::int64) bar_ + 1) }));
        }
        else
            chip = TRANS ("After the song");
        chip_.setText (chip, juce::dontSendNotification);
        chip_.setColour (juce::Label::backgroundColourId, tint);
        chip_.setColour (juce::Label::textColourId, dp::theme::readableOn (tint));
        prevBtn_.setEnabled (bar_ > 0);
        nextBtn_.setEnabled (bar_ < (std::uint64_t) song.totalBars());
        std::vector<bool> edited (song.totalBars());
        for (std::size_t b = 0; b < edited.size(); ++b)
            edited[b] = ! dp::resolveEdits (proc_.barEdits (layer_), song, b).empty();
        strip_.update (proc_, bar_, grid_.bars().size(), std::move (edited));
        showInspector();
        resized();
        repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto top = area.removeFromTop (40).reduced (8, 7);
        const auto fit = [] (juce::TextButton& b) {
            return b.getBestWidthForHeight (26) + 8;
        };
        prevBtn_.setBounds (top.removeFromLeft (30));
        top.removeFromLeft (4);
        chip_.setBounds (top.removeFromLeft (
            std::max (170, juce::GlyphArrangement::getStringWidthInt (chip_.getFont(), chip_.getText()) + 24)));
        top.removeFromLeft (4);
        nextBtn_.setBounds (top.removeFromLeft (30));
        top.removeFromLeft (12);
        drumsBtn_.setBounds (top.removeFromLeft (fit (drumsBtn_)));
        top.removeFromLeft (4);
        percBtn_.setBounds (top.removeFromLeft (fit (percBtn_)));
        followBtn_.setBounds (top.removeFromRight (fit (followBtn_)));
        top.removeFromRight (6);
        recomposeBtn_.setBounds (top.removeFromRight (fit (recomposeBtn_)));
        top.removeFromRight (12);
        redoBtn_.setBounds (top.removeFromRight (30));
        top.removeFromRight (4);
        undoBtn_.setBounds (top.removeFromRight (30));

        inspector_.setBounds (
            area.removeFromRight (inspector_.isOpen() ? BarLabInspector::kOpenW : BarLabInspector::kRailW));
        strip_.setBounds (area.removeFromBottom (64));
        auto more = area.removeFromBottom (30).reduced (8, 3);
        moreBtn_.setBounds (more.removeFromLeft (fit (moreBtn_)));
        // The inspector folded: the picked note's controls in a bar under the grid.
        selBar_.setVisible (! inspector_.isOpen() && grid_.pick().has_value());
        if (selBar_.isVisible()) selBar_.setBounds (area.removeFromBottom (NoteControls::kH + 8).reduced (8, 4));
        viewport_.setBounds (area.reduced (8, 6));
        grid_.setSize (viewport_.getMaximumVisibleWidth(), std::max (grid_.preferredHeight(), 40));
    }

    void paint (juce::Graphics& g) override { g.fillAll (colours_.back); }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::leftKey || k == juce::KeyPress::rightKey)
        {
            step (k == juce::KeyPress::leftKey ? -1 : +1);
            return true;
        }
        if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'C' || k.getKeyCode() == 'c'))
        {
            copyNotes();
            return true;
        }
        if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'V' || k.getKeyCode() == 'v'))
        {
            pasteNotes();
            return true;
        }
        if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z'))
        {
            if (k.getModifiers().isShiftDown())
                proc_.redoBarNotes();
            else
                proc_.undoBarNotes();
            refresh();
            return true;
        }
        return false;
    }

    /** @return the scope new edits go to. */
    dp::EditScope scope() const noexcept { return scope_; }
    /** @return the selection bar (tests). */
    NoteControls& selectionBar() noexcept { return selBar_; }
    /** @return how many bars are shown. */
    std::size_t shownCount() const noexcept { return grid_.bars().size(); }

    /** Copy the picked notes (their steps and rows, from the first one). */
    void copyNotes()
    {
        const auto& sel = grid_.selection();
        if (sel.empty()) return;
        notesClip_.clear();
        std::size_t v0 = sel.front().view;
        int t0 = sel.front().tick;
        for (const auto& p : sel)
            if (p.view < v0 || (p.view == v0 && p.tick < t0))
            {
                v0 = p.view;
                t0 = p.tick;
            }
        for (const auto& p : sel)
            if (const auto* e = grid_.noteAt (p))
                notesClip_.push_back ({ (int) p.view - (int) v0, (int) p.tick - t0, e->piece, e->velocity });
        showInspector();
    }

    /** Paste the notes copied: the first on the picked note's step (none picked: the first bar's start). */
    void pasteNotes()
    {
        if (notesClip_.empty() || grid_.bars().empty()) return;
        const auto at = grid_.pick() ? *grid_.pick() : BarLabGrid::Pick{ 0, 0, dp::Piece::Snare };
        std::vector<std::pair<BarLabGrid::Pick, dp::NoteEdit>> notes;
        for (const auto& c : notesClip_)
        {
            const int v = (int) at.view + c.dv;
            if (v < 0 || v >= (int) grid_.bars().size()) continue;
            const int t = (int) at.tick + c.dt;
            if (t < 0 || t >= grid_.bars()[(std::size_t) v].ticksPerBar) continue; // past the bar: left out
            const BarLabGrid::Pick p{ (std::size_t) v, (std::uint16_t) t, dp::rowOf (c.piece) };
            notes.push_back ({ p, dp::NoteEdit{ p.tick, c.piece, c.velocity } });
        }
        setEdits (notes, TRANS ("Paste notes"));
    }

    /**
     * The row's menu: keep it silent or give it back in the bar, its part or the song; copy it; paste
     * the row copied.
     * @param row the row.
     * @param at where on the screen.
     */
    void showRowMenu (dp::Piece row, juce::Point<int> at)
    {
        juce::PopupMenu silenceIn, backIn, menu;
        silenceIn.addItem (1, TRANS ("In this bar"));
        silenceIn.addItem (2, TRANS ("In its part"));
        silenceIn.addItem (3, TRANS ("In the whole song"));
        backIn.addItem (4, TRANS ("In this bar"));
        backIn.addItem (5, TRANS ("In its part"));
        backIn.addItem (6, TRANS ("In the whole song"));
        menu.addSubMenu (TRANS ("Silence the row"), silenceIn);
        menu.addSubMenu (TRANS ("Give the row back"), backIn);
        menu.addSeparator();
        menu.addItem (7, TRANS ("Copy the row"));
        menu.addItem (8, TRANS ("Paste the row"), rowClip_.has_value());
        juce::Component::SafePointer<BarLabPanel> self (this);
        dp::theme::showMenu (menu, *this, juce::PopupMenu::Options().withTargetScreenArea ({ at.x, at.y, 1, 1 }),
                             [self, row] (int id) {
                                 if (self != nullptr && id > 0) self->rowAction (row, id);
                             });
    }

    /**
     * Do what the row's menu chose.
     * @param row the row.
     * @param id the item: 1-3 silence it in the bar, part, song; 4-6 give it back there; 7 copy it;
     *        8 paste the row copied.
     */
    void rowAction (dp::Piece row, int id)
    {
        const auto view = targetView();
        const auto bar = bar_ + view;
        const auto& song = proc_.structure_;
        const auto place = song.locate (bar);
        if (! place || grid_.bars().empty()) return;
        const auto steps = grid_.bars()[view].ticksPerBar;
        if (id == 7)
        {
            rowClip_ = std::make_pair (row, playsOf (view, row));
            return;
        }
        proc_.editBarNotes (layer_,
                            id <= 3       ? TRANS ("Silence a row")
                                : id <= 6 ? TRANS ("Give a row back")
                                          : TRANS ("Paste a row"),
                            [&] (dp::BarEdits& all) {
                                if (id == 1)
                                    dp::silenceRow (all, *dp::editKey (song, bar, dp::EditScope::Bar), row, steps);
                                if (id == 2)
                                    dp::silenceRow (all, *dp::editKey (song, bar, dp::EditScope::Part), row, steps);
                                if (id == 3)
                                    for (std::size_t i = 0; i < song.size(); ++i)
                                        if (const auto start = song.barStartOf (i))
                                            dp::silenceRow (all, *dp::editKey (song, *start, dp::EditScope::Part), row,
                                                            steps);
                                if (id == 4)
                                {
                                    const auto key = *dp::editKey (song, bar, dp::EditScope::Bar);
                                    if (const auto it = all.find (key); it != all.end())
                                    {
                                        auto& list = it->second;
                                        list.erase (std::remove_if (list.begin(), list.end(),
                                                                    [row] (const dp::NoteEdit& e) {
                                                                        return dp::rowOf (e.piece) == dp::rowOf (row);
                                                                    }),
                                                    list.end());
                                        if (list.empty()) all.erase (it);
                                    }
                                }
                                if (id == 5) dp::clearRow (all, row, song.at (place->part)->uid);
                                if (id == 6) dp::clearRow (all, row, 0);
                                if (id == 8 && rowClip_)
                                    if (const auto key = keyFor (bar))
                                    {
                                        auto want = rowClip_->second;
                                        for (auto& w : want) // the copied row on this row
                                            if (dp::rowOf (w.piece) != dp::rowOf (row)) w.piece = row;
                                        dp::playAs (all, *key, playsOf (view, row), want, row);
                                    }
                            });
        followBtn_.setToggleState (false, juce::dontSendNotification);
        refresh();
    }

    /**
     * A double-click on a cell: a note that plays goes silent; a silent cell gets its composed
     * note back; an empty cell gets a note of its row.
     * @param p the cell.
     */
    void toggleAt (const BarLabGrid::Pick& p)
    {
        if (grid_.noteAt (p) != nullptr)
        {
            grid_.setPick (p);
            silencePick();
            return;
        }
        if (const auto* e = grid_.editAt (p); e != nullptr && e->velocity == 0)
        {
            removeEdit (p, TRANS ("Give a note back"));
            return;
        }
        setEdit (p, dp::NoteEdit{ p.tick, p.row, 100 }, TRANS ("Add a note"));
        grid_.setPick (p);
    }

private:
    /** @return the key of the bars an edit of the bar shown goes to. */
    std::optional<dp::EditKey> keyNow() const
    { return dp::editKey (proc_.structure_, bar_ + (grid_.pick() ? grid_.pick()->view : 0), scope_); }

    /** @return the bar of the view an action on "this bar" acts on: the pick's, else the first. */
    std::size_t targetView() const { return grid_.pick() ? grid_.pick()->view : 0; }

    /** @return the key of the bars the scope chosen takes from an absolute bar. */
    std::optional<dp::EditKey> keyFor (std::uint64_t bar) const { return dp::editKey (proc_.structure_, bar, scope_); }

    /**
     * @param view a bar of the view.
     * @param row only this row, or every row.
     * @return what it plays, one note per cell (the loudest), as edits.
     */
    std::vector<dp::NoteEdit> playsOf (std::size_t view, std::optional<dp::Piece> row = std::nullopt) const
    {
        std::vector<dp::NoteEdit> out;
        if (view >= grid_.bars().size()) return out;
        const auto& bar = grid_.bars()[view].bar;
        for (const auto* list : { &bar.groove, &bar.locked })
            for (const auto& e : *list)
            {
                if (row && dp::rowOf (e.piece) != dp::rowOf (*row)) continue;
                auto it = std::find_if (out.begin(), out.end(), [&e] (const dp::NoteEdit& o) {
                    return o.tick == e.tick && dp::rowOf (o.piece) == dp::rowOf (e.piece);
                });
                if (it == out.end())
                    out.push_back (dp::NoteEdit{ e.tick, e.piece, e.velocity });
                else if (e.velocity > it->velocity)
                    *it = dp::NoteEdit{ e.tick, e.piece, e.velocity };
            }
        return out;
    }

    /** Make the target bar's bars (the scope chosen) play `want`, for Undo. */
    void playBarAs (const std::vector<dp::NoteEdit>& want, const juce::String& what)
    {
        const auto view = targetView();
        const auto key = keyFor (bar_ + view);
        if (! key) return;
        const auto now = playsOf (view);
        proc_.editBarNotes (layer_, what, [&] (dp::BarEdits& all) { dp::playAs (all, *key, now, want); });
        followBtn_.setToggleState (false, juce::dontSendNotification);
        refresh();
    }

    /** Set notes on cells, one undo step. */
    void setEdits (const std::vector<std::pair<BarLabGrid::Pick, dp::NoteEdit>>& notes, const juce::String& what)
    {
        if (notes.empty()) return;
        proc_.editBarNotes (layer_, what, [&] (dp::BarEdits& all) {
            for (const auto& [p, e] : notes)
                if (const auto key = keyFor (bar_ + p.view)) dp::setNoteEdit (all, *key, e);
        });
        followBtn_.setToggleState (false, juce::dontSendNotification);
        refresh();
    }

    /** Set a note on a cell, for Undo. */
    void setEdit (const BarLabGrid::Pick& p, const dp::NoteEdit& e, const juce::String& what)
    { setEdits ({ { p, e } }, what); }

    /** Take edits back on cells: from the scope chosen, else from the closest that has one. */
    void removeEdits (const std::vector<BarLabGrid::Pick>& picks, const juce::String& what)
    {
        proc_.editBarNotes (layer_, what, [&] (dp::BarEdits& all) {
            for (const auto& p : picks)
                for (const auto sc : { scope_, dp::EditScope::Bar, dp::EditScope::Repeats, dp::EditScope::Part })
                    if (const auto key = dp::editKey (proc_.structure_, bar_ + p.view, sc))
                        if (dp::removeNoteEdit (all, *key, p.tick, p.row)) break;
        });
        refresh();
    }

    void removeEdit (const BarLabGrid::Pick& p, const juce::String& what) { removeEdits ({ p }, what); }

    void silencePick()
    {
        const auto sel = grid_.selection();
        if (sel.empty()) return;
        grid_.setPick (std::nullopt);
        std::vector<std::pair<BarLabGrid::Pick, dp::NoteEdit>> notes;
        notes.reserve (sel.size());
        for (const auto& p : sel) notes.push_back ({ p, dp::NoteEdit{ p.tick, p.row, 0 } });
        setEdits (notes, sel.size() > 1 ? TRANS ("Silence notes") : TRANS ("Silence a note"));
    }

    void restorePick()
    {
        const auto sel = grid_.selection();
        if (! sel.empty()) removeEdits (sel, TRANS ("Give a note back"));
    }

    /** Every picked note at `v`, or each moved by `steps` x 4 when `v` is 0. */
    void setPickVelocity (int v, int steps = 0)
    {
        std::vector<std::pair<BarLabGrid::Pick, dp::NoteEdit>> notes;
        for (const auto& p : grid_.selection())
            if (const auto* e = grid_.noteAt (p))
            {
                const int to = juce::jlimit (1, 127, steps != 0 ? (int) e->velocity + 4 * steps : v);
                if (to != e->velocity) notes.push_back ({ p, dp::NoteEdit{ p.tick, e->piece, (std::uint8_t) to } });
            }
        setEdits (notes, TRANS ("Change a velocity"));
    }

    void wheelAt (const BarLabGrid::Pick& p, int steps, bool opening)
    {
        const auto* e = grid_.noteAt (p);
        if (e == nullptr) return;
        if (opening && p.row == dp::Piece::ClosedHat)
        {
            // The hi-hat opens a step (closed, half open, open) or closes one.
            // From the opening the user set (a kit without a half open hat plays it open).
            const auto* mine = grid_.editAt (p);
            const auto now = mine != nullptr && mine->velocity > 0 ? mine->piece : e->piece;
            const dp::Piece order[] = { dp::Piece::ClosedHat, dp::Piece::HalfOpenHat, dp::Piece::OpenHat };
            int i = 0;
            while (i < 2 && order[i] != now) ++i;
            const int to = juce::jlimit (0, 2, i + steps);
            if (to != i) setEdit (p, dp::NoteEdit{ p.tick, order[to], e->velocity }, TRANS ("Open the hi-hat"));
            return;
        }
        // Over a picked note: every picked note; else this one alone (it becomes the pick).
        const auto& sel = grid_.selection();
        if (std::find (sel.begin(), sel.end(), p) == sel.end()) grid_.setPick (p);
        setPickVelocity (0, steps);
    }

    void clearEdits()
    {
        if (const auto key = keyNow())
        {
            proc_.editBarNotes (layer_, TRANS ("Clear edits"), [&] (dp::BarEdits& all) { all.erase (*key); });
            refresh();
        }
    }

    void exportBar()
    {
        chooser_ = std::make_unique<juce::FileChooser> (
            TRANS ("Export this bar to MIDI"),
            juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                .getChildFile ("bar-" + juce::String ((juce::int64) bar_ + 1) + ".mid"),
            "*.mid");
        juce::Component::SafePointer<BarLabPanel> self (this);
        const auto bar = bar_;
        chooser_->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [self, bar] (const juce::FileChooser& fc) {
                                   const auto f = fc.getResult();
                                   if (self == nullptr || f == juce::File{}) return;
                                   const auto msg = self->proc_.exportBarMidi (bar, f, 120.0);
                                   juce::NativeMessageBox::showMessageBoxAsync (
                                       juce::AlertWindow::InfoIcon, TRANS ("MIDI export"), msg, self.getComponent());
                               });
    }

    void step (int dir)
    {
        followBtn_.setToggleState (false, juce::dontSendNotification);
        const auto total = (std::uint64_t) proc_.structure_.totalBars();
        if (dir < 0 && bar_ > 0) showBar (bar_ - 1);
        if (dir > 0 && bar_ < total) showBar (bar_ + 1);
    }

    void setLayer (dp::plug::LayerId id)
    {
        layer_ = id;
        grid_.setPick (std::nullopt);
        refresh();
    }

    /** The cards: the picked note, the bar's place. */
    void showInspector()
    {
        juce::String sel = TRANS ("Click a note to see it here.");
        if (grid_.selection().size() > 1)
            sel = fillIn (TRANS ("%1 notes picked"), { juce::String ((int) grid_.selection().size()) });
        else if (const auto& p = grid_.pick())
            if (const auto* e = grid_.noteAt (*p))
            {
                const juce::String origin = e->origin == dp::NoteOrigin::Accent ? TRANS ("an accent of the drummer")
                    : e->origin == dp::NoteOrigin::Fill                         ? TRANS ("the fill")
                    : e->origin == dp::NoteOrigin::Edit                         ? TRANS ("your note")
                                                                                : TRANS ("the groove");
                sel = (labelOf_ ? labelOf_ (layer_, e->piece) : juce::String()) + "\n"
                    + fillIn (TRANS ("Velocity %1"), { juce::String ((int) e->velocity) }) + "\n"
                    + fillIn (TRANS ("From %1"), { origin });
            }
        juce::String where;
        if (! grid_.bars().empty())
        {
            const auto& vb = grid_.bars()[targetView()];
            where = fillIn (TRANS ("Meter %1/%2"), { juce::String ((int) vb.sigNum), juce::String ((int) vb.sigDen) });
            if (vb.bar.isFill) where << "\n" << TRANS ("A fill bar");
            if (vb.bar.frozen) where << "\n" << TRANS ("Its part is locked");
            if (const auto place = proc_.structure_.locate (bar_ + targetView()); place && place->rep > 0)
                where << "\n" << fillIn (TRANS ("Repeat %1"), { juce::String ((int) place->rep + 1) });
        }
        inspector_.show (sel, where, colours_);
        const auto& pick = grid_.pick();
        const dp::Event* note = pick ? grid_.noteAt (*pick) : nullptr;
        const bool edited = pick && grid_.editAt (*pick) != nullptr;
        inspector_.note.show (note, edited, ! notesClip_.empty());
        selBar_.show (note, edited, ! notesClip_.empty());
        const auto key = keyNow();
        inspector_.barCtl.show (scope_, key && proc_.barEdits (layer_).count (*key) != 0, hasBarClip_);
    }

    void timerCallback() override
    {
        // The playhead line, and the view paged when it follows; and every half second, compose
        // the view again (a setting, the song or the take may have changed: about a millisecond
        // for a bar).
        const auto before = bar_;
        followStep();
        if (bar_ != before)
        {
            ticks_ = 0; // the view was just composed
            return;
        }
        if (++ticks_ >= kTimerHz / 2)
        {
            ticks_ = 0;
            refresh();
        }
    }

    static constexpr int kTimerHz = 30; // a playhead that moves smoothly, as the rhythm visualizer's

    /** @return `text` with %1, %2... replaced. */
    static juce::String fillIn (juce::String text, std::initializer_list<juce::String> args)
    {
        int n = 1;
        for (const auto& a : args) text = text.replace ("%" + juce::String (n++), a);
        return text;
    }

    DrumPersonaProcessor& proc_;
    std::function<juce::String (dp::plug::LayerId, dp::Piece)> labelOf_;
    dp::plug::LayerId layer_{ dp::plug::LayerId::Drums };
    std::uint64_t bar_{ ~std::uint64_t{ 0 } };
    bool allRows_{ false };
    int ticks_{ 0 };
    dp::EditScope scope_{ dp::EditScope::Bar };
    std::size_t count_{ 1 }; // the bars asked for (1 to 4)
    struct ClipNote
    {
        int dv, dt; // from the first note copied: bars and steps
        dp::Piece piece;
        std::uint8_t velocity;
    };
    std::vector<ClipNote> notesClip_;
    std::vector<dp::NoteEdit> barClip_;
    bool hasBarClip_{ false };
    std::optional<std::pair<dp::Piece, std::vector<dp::NoteEdit>>> rowClip_;
    std::unique_ptr<juce::FileChooser> chooser_;
    BarLabColours colours_;
    juce::TextButton prevBtn_, nextBtn_, drumsBtn_, percBtn_, recomposeBtn_, followBtn_, moreBtn_, undoBtn_, redoBtn_;
    NoteControls selBar_{ "barlab.selbar" }; // the picked note's controls while the inspector is folded
    juce::Label chip_;
    BarLabGrid grid_;
    juce::Viewport viewport_;
    BarStrip strip_;
    BarLabInspector inspector_;
    HoverTip tip_;
};

/** The window: resizable, over the plug-in's, remembers its size and place for the session. */
class BarLabWindow : public juce::DocumentWindow
{
public:
    /**
     * @param proc the processor.
     * @param lookAndFeel the editor's (the theme).
     * @param labelOf a pad's name on a layer's kit.
     */
    BarLabWindow (DrumPersonaProcessor& proc, juce::LookAndFeel& lookAndFeel,
                  std::function<juce::String (dp::plug::LayerId, dp::Piece)> labelOf)
        : juce::DocumentWindow (TRANS ("Bar Lab"), dp::theme::toColour (proc.currentTheme().windowBgRgba()),
                                closeButton, true),
          proc_ (proc)
    {
        setLookAndFeel (&lookAndFeel);
        setUsingNativeTitleBar (true);
        setAlwaysOnTop (true); // over the host's window, as the rhythm visualizer
        panel_ = new BarLabPanel (proc, std::move (labelOf));
        setContentOwned (panel_, false);
        setResizable (true, true);
        setResizeLimits (900, 420, 3000, 2400);
        if (proc.barLabWindowState.isEmpty() || ! restoreWindowStateFromString (proc.barLabWindowState))
            centreWithSize (1100, 620);
        ready_ = true;
    }

    ~BarLabWindow() override { setLookAndFeel (nullptr); }

    void closeButtonPressed() override { setVisible (false); }
    void moved() override { remember(); }
    void resized() override
    {
        juce::DocumentWindow::resized();
        remember();
    }

    /** @return the panel inside. */
    BarLabPanel& panel() { return *panel_; }

private:
    void remember()
    {
        if (ready_) proc_.barLabWindowState = getWindowStateAsString();
    }
    DrumPersonaProcessor& proc_;
    BarLabPanel* panel_{ nullptr };
    bool ready_{ false };
};

} // namespace dp::ui
