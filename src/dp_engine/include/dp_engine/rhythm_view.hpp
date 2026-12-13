// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The rhythm visualizer's model: what a composed bar looks like on the
// polygons, with no JUCE. The plugin only draws a BarView.

#include "dp_model/bar.hpp"
#include "dp_model/def.hpp"

#include <cstdint>
#include <vector>

namespace dp
{

// One pad's card: where its hits fall on the polygon.
struct PadView
{
    Piece piece{};
    std::vector<float> beats; // each hit's position in beats from the downbeat, tick order
    int resolution{ 1 };      // guide points per beat (0 = the ticks do not split into beats: no guides)
};

struct BarView
{
    int beats{ 0 };                // polygon corners = the numerator
    std::vector<bool> groupStart;  // per corner: starts a beat-grouping group
    std::vector<PadView> pads;     // one per listed pad, in the order given
};

/**
 * The smallest number of points per beat that holds every hit of a pad, never
 * finer than the playback grid.
 * @param ticks the pad's hit ticks.
 * @param ticksPerBeat the playback grid's ticks per beat (0 = not whole).
 * @return 1 for no hit, 0 when ticksPerBeat is 0, else the smallest r in
 *         1..ticksPerBeat with tick * r divisible by ticksPerBeat for every hit.
 */
int padResolution (const std::vector<std::uint16_t>& ticks, int ticksPerBeat);

/**
 * The view of one composed bar. A hit at tick t sits at t * sigNum / ticksPerBar
 * beats (micro-timing is ignored). Groove and locked hits both count; a hit on
 * a piece not in `pads` is ignored.
 * @param bar the composed bar (after the kit's routing).
 * @param sigNum the bar's numerator (polygon corners).
 * @param sigDen the bar's denominator (how the beats group, as playback groups them).
 * @param ticksPerBar the playback grid's ticks in the bar.
 * @param styleGrouping the style's beat grouping, or nullptr.
 * @param pads the pieces to show, in display order.
 * @return the polygon description.
 */
BarView buildBarView (const Bar& bar, std::uint8_t sigNum, std::uint8_t sigDen, std::uint16_t ticksPerBar,
                      const std::vector<std::uint8_t>* styleGrouping, const std::vector<Piece>& pads);

// How the cards sit in the window.
struct CardGrid
{
    int cols{ 1 };
    int cardW{ 0 };      // a card is square (cardW) plus its header
    int totalH{ 0 };     // the height the rows take
    bool scrolls{ false }; // even the smallest readable cards do not fit: scroll vertically
};

/**
 * Lay `count` square cards (plus a header band) into a window so that all of
 * them show at once: `defaultCols` to a row when they fit, else more columns
 * with smaller cards, never below `minCardW`; only then does it scroll.
 * @param count the number of cards.
 * @param width the room across.
 * @param height the room down.
 * @param headerH the name band above each card's square.
 * @param gap the space around and between cards.
 * @param minCardW the smallest readable card.
 * @param defaultCols the preferred cards per row.
 * @return the columns, the card size and whether it scrolls.
 */
CardGrid fitCards (int count, int width, int height, int headerH, int gap, int minCardW, int defaultCols);

/**
 * Whether a card shows the playhead going round. A pad with no hit in the bar
 * stays still: a moving marker would suggest sounds that are not planned.
 * @param pad the pad's card.
 * @param playing the host transport runs.
 * @param hasBar a composed bar has sounded.
 * @return true when the playhead is drawn on this card.
 */
inline bool showsPlayhead (const PadView& pad, bool playing, bool hasBar) noexcept
{ return playing && hasBar && ! pad.beats.empty(); }

/**
 * The pads a song can ever show: every piece any of the styles can voice,
 * passed through the kit's real routing, in the kit's order.
 * @param styles the global style and every part's style override.
 * @param kit the kit in effect.
 * @param anyPartUsesSecondKickSnare whether some part plays the second kick and snare.
 * @param anyPercussionist whether some part's player is a percussionist (its percussion
 *        plays whatever the style: playerCapacity).
 * @return the pieces of the kit's pads that can sound.
 */
std::vector<Piece> visiblePads (const std::vector<StyleDef>& styles, const KitDef& kit, bool anyPartUsesSecondKickSnare,
                                bool anyPercussionist = false);

} // namespace dp
