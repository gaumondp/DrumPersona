// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The composition core (L2). composeBar turns a StyleDef + PersonaDef + power into a
// deterministic Bar: base groove from style lane weights, base priority, power
// scaling, section density thinning. Persona elements, 1/f feel and the
// playability resolver are layered in subsequent passes.
//
// RNG: dp::Rng (the same seed reproduces the
// same bar).

#include "dp_model/bar.hpp"
#include "dp_model/bar_edits.hpp"
#include "dp_model/def.hpp"

#include <cstdint>
#include <set>
#include <vector>

namespace dp
{

/**
 * Play the user's notes over a composed bar, in place. Each edit owns its row (rowOf its piece)
 * at its tick: the composed notes there go; unless it keeps the row silent (velocity 0), the
 * user's note plays, in bar.locked, marked NoteOrigin::Edit. A hand piece takes its usual hand,
 * the other hand when that one already plays at the tick, and when both do, the composed note of
 * its usual hand gives way. A foot keeps its foot. Pure and idempotent: re-applied to every
 * recomposed bar, the edits stay.
 * @param bar the bar.
 * @param edits its edits (resolveEdits).
 */
void applyEdits (Bar& bar, const std::vector<NoteEdit>& edits);

/**
 * Swing a bar's groove in place: the off-beat ticks pushed toward the triplet, at the tempo.
 * @param groove the bar.
 * @param ticksPerQuarter the bar's ticks a quarter note (no swing when 0).
 * @param mode 0 off / 1 eighth / 2 sixteenth.
 * @param depth 0..1: 1 lands the off-beat on the triplet.
 * @param msPerTick a tick at the tempo (no swing when the tempo is unknown).
 */
void applyShuffle (std::vector<Event>& groove, std::uint16_t ticksPerQuarter, std::uint8_t mode, float depth,
                   float msPerTick);

// Base MIDI priority of a piece (structural hits rank higher).
std::uint8_t basePriority (Piece) noexcept;

// True for the "extensive" hand/Latin percussion the perc_limit control scales.
bool isExtensivePercussion (Piece) noexcept;

// Scale extensive percussion by `limit` (0..1): keep that fraction, dropping the
// quietest extensive-perc hits first. 1.0 keeps all.
void applyPercLimit (std::vector<Event>& events, float limit);

// The limb a piece defaults to (styles store a Limb per lane already; this is
// the fallback used by fills/persona-added voices).
Limb limbDefault (Piece) noexcept;

// The set of pieces a style is allowed to voice (capacity): the pieces of
// its lanes plus its fill pieces. Nothing outside this set ever plays: a routed
// stroke moves to its nearest relative (substitutePiece), a family ornament to
// its nearest family member (nearestInFamily), a piece-defined ornament (snare
// ghost, chimes, hat ending) is dropped.
std::set<Piece> styleCapacity (const StyleDef&);

/**
 * What a drummer may voice in a style: the
 * style's capacity -- its groove and its genre flavours (reach) -- plus the
 * gestures every drummer has on every kit, the crash that marks a section and
 * the hi-hat foot, minus what the style refuses (`avoid`). The kit pass then
 * lands each stroke on what the kit really has.
 * @param style the style.
 * @return the pieces the drummer's habits, fills and final hit may play.
 */
std::set<Piece> gestureCapacity (const StyleDef& style);

/**
 * What this player may voice in a style: gestureCapacity, plus, for a percussionist, every
 * hand percussion piece (isExtensivePercussion) the style does not refuse -- a percussionist
 * plays its own percussion whatever the drum style holds.
 * @param style the style.
 * @param persona the player.
 * @return the pieces it may play.
 */
std::set<Piece> playerCapacity (const StyleDef& style, const PersonaDef& persona);

/**
 * @param p a piece.
 * @return true for what a percussionist plays: the hand percussion (isExtensivePercussion),
 *         the cowbell, tambourine and triangle, and the sticks of a count-in.
 */
bool isPercussionistPiece (Piece p) noexcept;

/**
 * Where a percussionist's follow lane plays on the style's grid: the style's kick (snare, hat or
 * ride) weight on each cell times the lane's amount; Offbeat: `amount` on the off-beat cells of
 * the style's time-keeping where neither kick nor snare is certain.
 * @param lane a lane with follow set.
 * @param style the style the bar is in.
 * @return one weight per cell of the style's bar.
 */
std::vector<float> followWeights (const Lane& lane, const StyleDef& style);

/**
 * The groove lanes a percussionist plays in a style: the ones written for the style's meter
 * (<Meter>) when it has them, else its default lanes.
 * @param persona the percussionist.
 * @param style the style the bar is in (in the host meter).
 * @return the lanes.
 */
const std::vector<Lane>& percussionLanesFor (const PersonaDef& persona, const StyleDef& style);

/**
 * A percussionist's lanes played in a bar (its groove lanes, or its fill lanes): laid on the
 * style's meter and grid by time, the optional cells fewer below a full-groove power and more
 * above it (as its energy escalates). Velocities as authored, before Power scales them.
 * @param lanes the lanes.
 * @param persona the percussionist (its stepsPerBeat, its energy).
 * @param style the style the bar is in.
 * @param power 0..1.
 * @param densityScale the section's density (1 = as written).
 * @param rng the bar's rng.
 * @return the hits.
 */
std::vector<Event> percussionHits (const std::vector<Lane>& lanes, const PersonaDef& persona, const StyleDef& style,
                                   float power, float densityScale, class Rng& rng);
/**
 * The nearest voice of the same family the style has (toms by pitch, ties to
 * the lower tom; snare / hats / ride / crashes / kicks), or nullopt. For a
 * family-defined ornament: a tom pattern stays on toms or does not play.
 * @param p the wanted piece.
 * @param capacity the style's voices (styleCapacity).
 * @return p itself when present, else its nearest relative.
 */
std::optional<Piece> nearestInFamily (Piece p, const std::set<Piece>& capacity);

/**
 * Where a drummer plays a ROUTED stroke the style has no voice for (manual
 *: no hi-hat -> the ride, no ride -> tom 5): its family first, then
 * hat <-> ride -> lowest tom, snare -> highest tom, tom -> snare, crash ->
 * ride. nullopt = no relative (percussion, kick): the stroke is dropped.
 * @param p the wanted piece.
 * @param capacity the style's voices (styleCapacity).
 * @return the piece to play, or nullopt.
 */
std::optional<Piece> substitutePiece (Piece p, const std::set<Piece>& capacity);

/**
 * Pass a composed bar's hits through the kit. A piece the kit plays stays. A
 * muted piece is dropped. A redirected piece moves to its pad (and takes that
 * pad's limb). A piece the kit lacks, with no route, gets its stand-in
 * (substitutePiece over the kit's pads) or is dropped when it has none. When
 * any hit moved, one stroke per limb per tick is enforced again.
 * @param events the bar's hits (groove, fills, intro...).
 * @param kit the kit in effect.
 */
void applyKitRouting (std::vector<Event>& events, const KitDef& kit);

/**
 * A part's "use the 2nd kick and snare" (manual: a lighter kit for a verse):
 * every kick moves to Kick2 and every snare stroke (snare, rimshot, side
 * stick) to Snare2, each keeping its limb -- each only when the kit plays the
 * second drum, so a kit without it keeps the part exactly as it was. Run
 * before the kit pass.
 * @param events the bar's hits.
 * @param kit the kit in effect; nullptr = every piece plays.
 */
void applySecondKickSnare (std::vector<Event>& events, const KitDef* kit);

/**
 * The sticks the hands hold: with brushes or mallets, every hand stroke on a drum or a cymbal
 * (snares, toms, rototoms, rides, crashes, the hat by hand) is struck with them. Feet,
 * percussion and grace notes keep theirs. Run on the drummer's whole bar (groove and fills),
 * before the kit pass.
 * @param events the bar's hits.
 * @param sticks Brush or Mallet; anything else changes nothing.
 */
void applySticks (std::vector<Event>& events, Articulation sticks);

/**
 * No cymbal at all (a mood's cymbals="none"): the hi-hat and ride strokes on the cowbell on the
 * beats the bar is felt in and on the highest tom elsewhere (all on the tom with no cowbell), each
 * crash as the lowest tom and the kick together, the hi-hat foot a soft cross-stick when the left
 * hand is free. Velocities are kept; one stroke per limb per tick after.
 * @param events the bar, changed in place.
 * @param pulses the beats the bar is felt in, ascending ticks (countInPulses); empty: tick 0.
 * @param capacity what may sound (the kit's pads, else the style's gestures and a cowbell).
 */
void applyNoCymbals (std::vector<Event>& events, const std::vector<std::uint16_t>& pulses,
                     const std::set<Piece>& capacity);

/**
 * @param style the style played.
 * @param persona the drummer in its moods.
 * @return the sticks the hands hold: the mood's brushes or mallets, else the style's.
 */
Articulation sticksFor (const StyleDef& style, const PersonaDef& persona) noexcept;

/**
 * Half time: the kick and snare strokes of the bar's first half
 * move to twice their tick, those of the second half go, so a backbeat on 2
 * lands on 3. Their grace notes follow; every other piece stays.
 * @param events the bar's groove (modified).
 * @param ticksPerBar the bar's grid length (0 = nothing to do).
 */
void applyHalfTime (std::vector<Event>& events, std::uint16_t ticksPerBar);

/**
 * The pieces a drummer treats as the same instrument family (both kicks; the
 * six toms high to low; the snare, rimshot and side stick; the hats; the rides;
 * the crashes and effects cymbals).
 * @param p a piece.
 * @return its family including `p`, in family order; empty for a piece with none (percussion).
 */
std::vector<Piece> familyOf (Piece p);

// The whole groove plays from this power up (Reduction lives below it); a
// drummer's escalation starts here.
inline constexpr float kFullGroove = 0.60f;

/** A drummer's escalation factor at a power: 1 up to kFullGroove, then a
    linear rise to 1 + 3 * energy at full power.
    @param power  0..1 (section bias already applied)
    @param energy the drummer's escalation ceiling, 0..1
    @return a multiplier >= 1 for its escalating doses (accents, ghosts,
            optional hits, fill activity) */
float escalation (float power, float energy) noexcept;

// Grid ticks in ONE bar of the style's own meter: subdivision is per whole
// note, so 4/4 @16 = 16, 3/4 @12 = 9, 7/8 @16 = 14. Every generator must stay
// below it (an event at tick >= barTicks is never played and would spill into
// the next bar of a .mid). Falls back to the widest lane for an inexact grid.
std::uint16_t barTicks (const StyleDef&) noexcept;

// Compose one bar deterministically from a style, persona and power. The persona's moods, already
// applied (dp::applyMoods), shift the power (moodPowerBias, the sum clamped into 0..1) and scale the
// density (moodDensity); the drummer as written plays the power as given.
Bar composeBar (const StyleDef&, const PersonaDef&, float power, std::uint64_t seed);

// composeBar for a part: `pattern` is the style pattern the part names (StyleDef::patterns); empty =
// each bar draws one.
Bar composeBarInSection (const StyleDef&, const PersonaDef&, float power, std::uint64_t seed,
                         const std::string& pattern = {});

/**
 * One of the style's patterns, by weight (StyleDef::patterns), the same for the same seed.
 * @param style the style.
 * @param seed what the draw follows: a bar's seed, or a part's for one pattern a part.
 * @return the pattern's name, or "" for a style without patterns.
 */
std::string drawStylePattern (const StyleDef& style, std::uint64_t seed);

/**
 * The style's options a part turned up (StyleDef::options): each stroke of the option's piece,
 * on its cells (all when it names none), moves to the option's other piece or is left out, with
 * the part's amount as the odds. The bar is then made playable again. An option the style does
 * not have is ignored; cells apply only to a bar of the style's own grid.
 * @param groove the bar's strokes.
 * @param style the style (its options and grid).
 * @param amounts the part's amount for each option it turned up, by name (0..1).
 * @param seed the bar's seed: the same bar moves the same strokes.
 * @param ownGrid whether the bar is on the style's own grid (an option's cells apply only there).
 */
void applyStyleOptions (std::vector<Event>& groove, const StyleDef& style,
                        const std::vector<std::pair<std::string, float>>& amounts, std::uint64_t seed,
                        bool ownGrid = true);

// Whether a style can compose in a given host meter (v1 "follow the DAW"):
// true if (num,den) is in supportedTimeSignatures, or equals the style's own
// signature. A style that lists nothing is assumed to support its own only.
bool styleSupportsMeter (const StyleDef&, std::uint8_t num, std::uint8_t den) noexcept;

/**
 * The grid playback, export and the neutral fallback use for this style in a
 * host meter: the style's subdivision when the bar falls on an integer grid
 * (num x subdivision / den), else its smallest exact multiple -- a ternary
 * style (12) in 7/8 plays a 24 grid -- so every meter of manual plays.
 * Realtime-safe (arithmetic only).
 * @param style the style (its subdivision).
 * @param num host numerator.
 * @param den host denominator (a power of two).
 * @return the subdivision, or 0 when the meter is invalid.
 */
std::uint16_t playbackSubdivision (const StyleDef& style, std::uint8_t num, std::uint8_t den) noexcept;

/**
 * Same as above from the style's subdivision alone, so the audio thread can
 * keep that one number in an atomic instead of reading the whole StyleDef.
 * @param subdivision the style's subdivision.
 * @param num host numerator.
 * @param den host denominator (a power of two).
 * @return the subdivision, or 0 when the meter is invalid.
 */
std::uint16_t playbackSubdivision (std::uint16_t subdivision, std::uint8_t num, std::uint8_t den) noexcept;

/**
 * Whether two styles share a bar grid (same subdivision): only then can one
 * replace the other on a part, since a song has one grid.
 * @return true when a part override of `a` fits a song in `b`.
 */
inline bool sameGrid (const StyleDef& a, const StyleDef& b) noexcept { return a.subdivision == b.subdivision; }

// Neutral sober fallback bar for a host meter the style does NOT support
// (AGENTS.md "Product decisions"): a reduced-density grid on the meter's strong
// ticks (kick on group starts, snare on the 2nd accent, a light hat on each
// accent) using the style's own voices. Never silence, never a 4/4 groove
// crammed into an odd meter. `grouping` is the host beat grouping (may be null
// for regular meters; odd meters require it or the bar is empty).
Bar composeNeutralBar (const StyleDef&, float power, std::uint64_t seed, std::uint8_t num, std::uint8_t den,
                       const std::vector<std::uint8_t>* grouping);

} // namespace dp
