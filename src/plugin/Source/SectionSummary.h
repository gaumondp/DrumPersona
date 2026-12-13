// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

// What a folded section shows in its title bar, centred in the room right of the title:
// Global controls: the style, the drummer and the kit. Parts: one letter per part with a dot per
// repeat under it; the part that plays and its repeat light up. Pads: only the Rhythm visualizer button.
namespace dp::ui
{
/**
 * One initial per section kind, in the current language: the first letter of the label's last word
 * ("Drum Solo" gives S), and the first two letters where an earlier kind already took that letter
 * ("Breakdown" gives Br after "Bridge").
 * @param labels the kinds' labels, in kind order.
 * @return the initials, in the same order.
 */
inline juce::StringArray sectionInitials (const juce::StringArray& labels)
{
    juce::StringArray out;
    for (const auto& label : labels)
    {
        const auto trimmed = label.trim();
        const auto word = trimmed.substring (trimmed.lastIndexOfChar (' ') + 1);
        const auto first = word.substring (0, 1).toUpperCase();
        bool taken = false;
        for (const auto& earlier : out) taken = taken || earlier.substring (0, 1) == first;
        out.add (taken ? first + word.substring (1, 2) : first);
    }
    return out;
}

/** One part of the arrangement as the folded Parts bar shows it. */
struct PartMark
{
    juce::String initial; // its letter
    int reps{ 1 };        // how many times it repeats
    int rep{ -1 };        // the repeat that plays (0-based), when it is the playing part
    bool playing{ false };
};

/** One dot of a part: where it is, and which repeat (0-based) it stands for. */
struct MarkDot
{
    juce::Point<float> centre;
    int rep{ 0 };
};

/** Where one part's mark sits: the letter, the dots of the repeats in view under it, and its column. */
struct PartMarkBox
{
    juce::Rectangle<float> letter, column;
    std::vector<MarkDot> dots; // the repeats in view, row by row
    int hiddenAfter{ 0 };      // how many repeats wait below the last row in view
};

inline constexpr int kDotsPerRow = 8;      // repeats beyond this wrap onto a new row
inline constexpr int kMaxRows = 3;         // rows in view; the window scrolls by row with the playback
inline constexpr float kDotDiameter = 5.0f;
inline constexpr float kDotGap = 4.0f;     // between two dots of a row
inline constexpr float kRowGap = 3.0f;     // between two rows
inline constexpr float kColumnGap = 22.0f; // between two parts' columns

/**
 * How many rows of dots the fullest part of an arrangement needs, at most kMaxRows: the height the
 * folded Parts bar must keep for them (at least one).
 * @param marks the parts.
 * @return the rows.
 */
inline int dotRowsNeeded (const std::vector<PartMark>& marks)
{
    int rows = 1;
    for (const auto& m : marks)
        rows = juce::jmax (rows, juce::jmin (kMaxRows, (m.reps + kDotsPerRow - 1) / kDotsPerRow));
    return rows;
}

/**
 * Lay the parts' marks out in a row, centred in `room`: each part a column as wide as its letter or
 * its dots, a letter on the title row (`rowH` high) and the dots on their own rows beneath it,
 * eight to a row. Past three rows the window scrolls by row: it starts at the row of the lit repeat
 * (so a 25-repeat part, at the 9th, drops its first row and shows the 25th on the third line), and
 * stops at the last row so that the last rows always fill the window. A part that does not play
 * shows its first rows. The widths are measured in bold for every letter, so the row does not move
 * when a part starts to play.
 * @param marks the parts, in order.
 * @param room the room of the whole bar (its top is the title row's).
 * @param rowH the height of the title row.
 * @param px the letters' font height.
 * @return one box per part.
 */
inline std::vector<PartMarkBox> layoutPartMarks (const std::vector<PartMark>& marks, juce::Rectangle<float> room,
                                                 float rowH, float px = 16.0f)
{
    const auto bold = dp::theme::font (px, juce::Font::bold);
    const auto dotsWidth = [] (int n) {
        return (float) n * kDotDiameter + (float) (n - 1) * kDotGap;
    };
    std::vector<PartMarkBox> boxes;
    float total = 0.0f;
    for (const auto& m : marks)
    {
        PartMarkBox b;
        const float letterW = juce::GlyphArrangement::getStringWidth (bold, m.initial);
        const float w = juce::jmax (letterW, dotsWidth (juce::jlimit (1, kDotsPerRow, m.reps)));
        b.column = { 0.0f, room.getY(), w, room.getHeight() };
        b.letter = { (w - letterW) * 0.5f, room.getY(), letterW, rowH };
        total += w + (boxes.empty() ? 0.0f : kColumnGap);
        boxes.push_back (b);
    }
    float x = room.getCentreX() - total * 0.5f;
    for (std::size_t i = 0; i < boxes.size(); ++i)
    {
        auto& b = boxes[i];
        const auto& m = marks[i];
        const float w = b.column.getWidth();
        b.letter.translate (x, 0.0f);
        b.column.setX (x);
        const int reps = juce::jmax (1, m.reps);
        const int totalRows = (reps + kDotsPerRow - 1) / kDotsPerRow;
        const int rows = juce::jmin (kMaxRows, totalRows);
        const int litRow = m.rep >= 0 ? juce::jmin (m.rep, reps - 1) / kDotsPerRow : 0;
        const int firstRow = juce::jmin (litRow, totalRows - rows);
        const int from = firstRow * kDotsPerRow, to = juce::jmin (reps, (firstRow + rows) * kDotsPerRow);
        // One row: centred under the letter. Several: a grid, each row from the column's left.
        const float left = totalRows == 1 ? x + (w - dotsWidth (reps)) * 0.5f : x;
        for (int r = from; r < to; ++r)
        {
            const int row = r / kDotsPerRow - firstRow, col = r % kDotsPerRow;
            b.dots.push_back ({ { left + kDotDiameter * 0.5f + (float) col * (kDotDiameter + kDotGap),
                                  room.getY() + rowH + 3.0f + (float) row * (kDotDiameter + kRowGap) },
                                r });
        }
        b.hiddenAfter = reps - to;
        x += w + kColumnGap;
    }
    return boxes;
}

/**
 * Draw the parts' marks. The playing part's letter takes the theme's accent, and the repeat it is
 * on is a lit dot; the repeats already played are a little brighter than those to come. In a Metal
 * theme the lit letter and the lit dot glow, in the theme's glow colour (the accent if it has none).
 * @param g the target.
 * @param marks the parts, in order.
 * @param room the room of the whole bar.
 * @param rowH the height of the title row.
 * @param theme the theme.
 * @param px the letters' font height.
 */
inline void paintPartMarks (juce::Graphics& g, const std::vector<PartMark>& marks, juce::Rectangle<float> room,
                            float rowH, const dp::ThemeDef& theme, float px = 16.0f)
{
    const auto boxes = layoutPartMarks (marks, room, rowH, px);
    const auto ink = dp::theme::toColour (theme.textRgba());
    const auto accent = dp::theme::toColour (theme.accentRgba());
    const auto glow = dp::theme::toColour (theme.glowRgba());
    const bool metal = theme.style == "Metal";
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (room.getSmallestIntegerContainer());
    const auto halo = [&g, &glow] (juce::Point<float> c, float radius, float alpha) {
        g.setGradientFill (
            juce::ColourGradient (glow.withAlpha (alpha), c, glow.withAlpha (0.0f), c.translated (radius, 0.0f), true));
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
    };
    for (std::size_t i = 0; i < marks.size(); ++i)
    {
        const auto& m = marks[i];
        const auto& b = boxes[i];
        if (m.playing && metal) halo (b.letter.getCentre(), 14.0f, 0.55f);
        g.setColour (m.playing ? accent : ink);
        g.setFont (dp::theme::font (px, m.playing ? juce::Font::bold : juce::Font::plain));
        g.drawText (m.initial, b.letter, juce::Justification::centred, false);
        for (const auto& d : b.dots)
        {
            const bool lit = m.playing && d.rep == m.rep;
            const bool past = m.playing && d.rep < m.rep;
            if (lit && metal) halo (d.centre, 7.0f, 0.8f);
            g.setColour (lit ? accent : ink.withAlpha (past ? 0.65f : 0.3f));
            g.fillEllipse (juce::Rectangle<float> (kDotDiameter, kDotDiameter).withCentre (d.centre));
        }
        if (b.hiddenAfter > 0 && ! b.dots.empty())
        {
            // The repeats out of sight below: a small "+9" at the foot of the grid, right of its last row.
            g.setColour (ink.withAlpha (0.5f));
            g.setFont (dp::theme::font (9.0f));
            const auto last = b.dots.back().centre;
            g.drawText ("+" + juce::String (b.hiddenAfter),
                        juce::Rectangle<float> (b.column.getRight() + 2.0f, last.y - 5.0f, kColumnGap - 3.0f, 10.0f),
                        juce::Justification::centredLeft, false);
        }
    }
}

/**
 * A picker's text as its name: what comes before the first " — " (the family, the description
 * and the pad count follow it), without a trailing star.
 * @param text the picker's text.
 * @return the name.
 */
inline juce::String pickName (const juce::String& text)
{
    const auto name = text.upToFirstOccurrenceOf (juce::String::fromUTF8 (" \xE2\x80\x94 "), false, false);
    return name.trimCharactersAtEnd (juce::String::fromUTF8 (" \xE2\x98\x85")).trim();
}

/**
 * The global picks on one line, each by its name, an empty one left out.
 * @param style the style's text as the picker shows it.
 * @param drummer the drummer's.
 * @param kit the kit's.
 * @return "style  ·  drummer  ·  kit".
 */
inline juce::String globalSummary (const juce::String& style, const juce::String& drummer, const juce::String& kit)
{
    juce::StringArray picks;
    for (const auto& p : { style, drummer, kit })
        if (pickName (p).isNotEmpty()) picks.add (pickName (p));
    return picks.joinIntoString (juce::String::fromUTF8 ("  \xC2\xB7  "));
}
} // namespace dp::ui
