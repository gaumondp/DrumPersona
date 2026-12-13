// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/compose.hpp"
#include "dp_compose/feel.hpp"
#include "dp_compose/fill.hpp"
#include "dp_compose/grid.hpp"
#include "dp_compose/meter_fit.hpp"
#include "dp_compose/playability.hpp"
#include "dp_compose/rng.hpp"
#include "dp_model/kit_edit.hpp"
#include "dp_time/time.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <unordered_set>
#include <variant>

namespace dp
{
namespace
{
/** @return whether the hand keeps time on it: a hi-hat struck by the hand, or a ride. */
bool isTimeCymbal (Piece p) noexcept
{
    return p == Piece::ClosedHat || p == Piece::HalfOpenHat || p == Piece::OpenHat || p == Piece::Ride
        || p == Piece::Ride2 || p == Piece::RideBell;
}

/**
 * The ticks of one beat (of the meter's numerator), never 0: a bar that does not divide evenly
 * rounds down. The one rule for every pass that steps by the beat.
 * @param ticksPerBar the bar's ticks.
 * @param beats the meter's numerator.
 * @return ticksPerBar / beats, at least 1.
 */
std::uint16_t perBeatOf (std::uint32_t ticksPerBar, std::uint32_t beats) noexcept
{ return std::max<std::uint16_t> (1, (std::uint16_t) (beats == 0 ? ticksPerBar : ticksPerBar / beats)); }
} // namespace

std::uint8_t basePriority (Piece p) noexcept
{
    switch (p)
    {
        case Piece::Kick:
        case Piece::Kick2:        return 9;
        case Piece::Snare:        return 8;
        case Piece::SnareRimshot:
        case Piece::Snare2:       return 8;
        case Piece::Crash1:
        case Piece::Crash2:       return 7;
        default:                  return 4;
    }
}
void applyEdits (Bar& bar, const std::vector<NoteEdit>& edits)
{
    auto drop = [] (std::vector<Event>& v, auto&& gone) {
        v.erase (std::remove_if (v.begin(), v.end(), gone), v.end());
    };
    for (const auto& e : edits)
    {
        const auto row = rowOf (e.piece);
        const auto onRow = [&] (const Event& n) {
            return n.tick == e.tick && rowOf (n.piece) == row;
        };
        drop (bar.groove, onRow);
        drop (bar.locked, onRow);
        if (e.velocity == 0) continue; // the row kept silent there
        Limb limb = limbDefault (e.piece);
        if (limb == Limb::LeftHand || limb == Limb::RightHand)
        {
            const auto busy = [&] (Limb l) {
                const auto at = [&] (const Event& n) {
                    return n.tick == e.tick && n.limb == l;
                };
                return std::any_of (bar.groove.begin(), bar.groove.end(), at)
                    || std::any_of (bar.locked.begin(), bar.locked.end(), at);
            };
            const Limb other = limb == Limb::LeftHand ? Limb::RightHand : Limb::LeftHand;
            if (busy (limb) && ! busy (other))
                limb = other;
            else if (busy (limb)) // both hands play there: the composed stroke of its own hand gives way
                drop (bar.groove, [&] (const Event& n) { return n.tick == e.tick && n.limb == limb; });
        }
        Event n;
        n.tick = e.tick;
        n.limb = limb;
        n.piece = e.piece;
        n.velocity = e.velocity;
        n.priority = 9;
        n.origin = NoteOrigin::Edit;
        bar.locked.push_back (n);
    }
}

void applyShuffle (std::vector<Event>& groove, std::uint16_t ticksPerQuarter, std::uint8_t mode, float depth,
                   float msPerTick)
{
    // Swing as a time warp inside each beat (eighth swing) or each eighth (sixteenth swing): the
    // off-beat moves toward the triplet -- at depth 1 it lands on the last third -- and the cells
    // around it move in proportion, so their order holds; the beats themselves stay.
    if (mode == 0 || depth <= 0.0f || msPerTick <= 0.0f || ticksPerQuarter == 0) return;
    const std::uint16_t unit = mode == 1 ? ticksPerQuarter : (std::uint16_t) (ticksPerQuarter / 2);
    if (unit < 2 || unit % 2 != 0 || (mode == 2 && ticksPerQuarter % 2 != 0)) return;
    const float s = std::clamp (depth, 0.0f, 1.0f) / 6.0f;
    for (auto& e : groove)
    {
        const float pos = (float) (e.tick % unit) / (float) unit;
        const float moved = pos < 0.5f ? pos * (1.0f + 2.0f * s) : 0.5f + s + (pos - 0.5f) * (1.0f - 2.0f * s);
        e.microTimingMs += (moved - pos) * (float) unit * msPerTick;
    }
}

namespace
{
float unitHash (std::uint64_t seed, std::uint32_t tick, std::uint32_t salt) noexcept;
}

std::string drawStylePattern (const StyleDef& style, std::uint64_t seed)
{
    float total = 0.0f;
    for (const auto& p : style.patterns) total += std::max (0.0f, p.weight);
    if (total <= 0.0f) return style.patterns.empty() ? std::string() : style.patterns.front().name;
    float r = unitHash (seed, 0, 31) * total;
    for (const auto& p : style.patterns)
    {
        r -= std::max (0.0f, p.weight);
        if (r < 0.0f) return p.name;
    }
    return style.patterns.back().name;
}

void applyStyleOptions (std::vector<Event>& groove, const StyleDef& style,
                        const std::vector<std::pair<std::string, float>>& amounts, std::uint64_t seed, bool ownGrid)
{
    bool changed = false;
    for (const auto& entry : amounts)
    {
        const auto& name = entry.first;
        const float amount = entry.second;
        if (amount <= 0.0f) continue;
        const auto opt = std::find_if (style.options.begin(), style.options.end(),
                                       [&] (const StyleDef::Option& o) { return o.name == name; });
        if (opt == style.options.end()) continue;
        std::uint64_t salt = 1469598103934665603ULL; // FNV-1a: the same on every platform
        for (const char c : name) salt = (salt ^ (unsigned char) c) * 1099511628211ULL;
        if (! opt->cells.empty() && ! ownGrid) continue; // its cells are the style's own bar's
        std::vector<Event> kept;
        kept.reserve (groove.size());
        for (auto e : groove)
        {
            const bool onCell =
                opt->cells.empty() || std::find (opt->cells.begin(), opt->cells.end(), e.tick) != opt->cells.end();
            if (e.piece == opt->from && e.articulation != Articulation::Grace && onCell
                && unitHash (seed ^ salt, e.tick, 29) < amount)
            {
                changed = true;
                if (! opt->to) continue; // left out
                e.piece = *opt->to;
            }
            kept.push_back (e);
        }
        groove = std::move (kept);
    }
    if (changed) resolvePlayability (groove);
}

float escalation (float power, float energy) noexcept
{
    // At full power a drummer of energy 1 multiplies its escalating doses by 4.
    constexpr float kMaxEscalation = 4.0f;
    if (power <= kFullGroove) return 1.0f;
    const float t = std::clamp ((power - kFullGroove) / (1.0f - kFullGroove), 0.0f, 1.0f);
    return 1.0f + (kMaxEscalation - 1.0f) * std::clamp (energy, 0.0f, 1.0f) * t;
}

std::uint16_t barTicks (const StyleDef& style) noexcept
{
    if (const auto ts = TimeSignature::make (style.timeSignature.first, style.timeSignature.second))
        if (const auto t = ts->ticksPerBar (style.subdivision); t && *t > 0) return *t;
    std::uint16_t widest = std::max<std::uint16_t> (style.subdivision, 1);
    for (const auto& lane : style.lanes) widest = std::max (widest, (std::uint16_t) lane.weights.size());
    return widest;
}

std::set<Piece> styleCapacity (const StyleDef& style)
{
    std::set<Piece> cap;
    for (const auto& lane : style.lanes) cap.insert (lane.piece);
    for (const auto& p : style.fillRules.pieces) cap.insert (p);
    for (const auto& p : style.reach) cap.insert (p); // what the genre tolerates beyond its lanes
    // A hi-hat is one instrument: a style that plays it closed can also open
    // it (Hat ending, Open-hat lead-in) and chick it with the foot (HH foot)
    // without declaring extra lanes.
    if (cap.count (Piece::ClosedHat) || cap.count (Piece::OpenHat) || cap.count (Piece::PedalHat)
        || cap.count (Piece::HalfOpenHat))
        cap.insert ({ Piece::ClosedHat, Piece::HalfOpenHat, Piece::OpenHat, Piece::PedalHat });
    // Likewise a snare is played on the head, the rim (rimshot) or across it
    // (cross-stick): the drummer's AutoCrossStick / AutoRimshot habits need no
    // extra style lane.
    if (cap.count (Piece::Snare) || cap.count (Piece::SnareRimshot) || cap.count (Piece::SideStick))
        cap.insert ({ Piece::Snare, Piece::SnareRimshot, Piece::SideStick });
    // And the bell is part of the ride.
    if (cap.count (Piece::Ride)) cap.insert (Piece::RideBell);
    // Any style can be counted in: the sticks are the drummer's, not a voice of
    // the groove (an Intro count-in, never added by a habit or a fill).
    cap.insert (Piece::Sticks);
    return cap;
}

std::set<Piece> gestureCapacity (const StyleDef& style)
{
    auto cap = styleCapacity (style);
    cap.insert ({ Piece::Crash1, Piece::PedalHat });
    for (const Piece p : style.avoid) cap.erase (p);
    return cap;
}

std::set<Piece> playerCapacity (const StyleDef& style, const PersonaDef& persona)
{
    auto cap = gestureCapacity (style);
    if (! persona.percussionist) return cap;
    for (int i = 0; i < kNumPieces; ++i)
        if (const auto p = (Piece) i;
            isPercussionistPiece (p) && std::find (style.avoid.begin(), style.avoid.end(), p) == style.avoid.end())
            cap.insert (p);
    return cap;
}

bool isPercussionistPiece (Piece p) noexcept
{
    return isExtensivePercussion (p) || p == Piece::Cowbell || p == Piece::Tambourine || p == Piece::Triangle
        || p == Piece::Sticks; // the count-in is the player's own
}

namespace
{
void playLane (const Lane&, float, const std::vector<std::pair<std::size_t, std::uint16_t>>&, Rng&, std::vector<Event>&,
               std::string* linked = nullptr, const std::vector<bool>* offGrid = nullptr);
std::vector<std::pair<std::size_t, std::uint16_t>> percussionCells (std::size_t, const StyleDef&, std::uint8_t,
                                                                    std::vector<bool>* offGrid = nullptr);
} // namespace

const std::vector<Lane>& percussionLanesFor (const PersonaDef& persona, const StyleDef& style)
{
    for (const auto& m : persona.percussion.meters)
        if (m.sig == style.timeSignature) return m.lanes; // a rhythm of this meter (a 9/8 karsilama)
    return persona.percussion.lanes;
}

std::vector<float> followWeights (const Lane& lane, const StyleDef& style)
{
    const std::size_t n = barTicks (style);
    std::vector<float> kick (n, 0.0f), snare (n, 0.0f), hat (n, 0.0f), out (n, 0.0f);
    bool hasHat = false;
    for (const auto& l : style.lanes)
    {
        if (l.limb == Limb::Percussion) continue; // the style's own percussion is not its groove
        std::vector<float>* role = nullptr;
        switch (l.piece)
        {
            case Piece::Kick:
            case Piece::Kick2:        role = &kick; break;
            case Piece::Snare:
            case Piece::Snare2:
            case Piece::SnareRimshot:
            case Piece::SideStick:
            case Piece::BrushSweep:
            case Piece::HandClap:     role = &snare; break;
            case Piece::ClosedHat:
            case Piece::HalfOpenHat:
            case Piece::OpenHat:
            case Piece::PedalHat:
            case Piece::Ride:
            case Piece::Ride2:
            case Piece::RideBell:
                role = &hat;
                hasHat = true;
                break;
            default: break;
        }
        if (role == nullptr) continue;
        for (std::size_t i = 0; i < n && i < l.weights.size(); ++i) (*role)[i] = std::max ((*role)[i], l.weights[i]);
    }
    const std::size_t beat = std::max<std::size_t> (1, n / std::max<std::uint8_t> (style.timeSignature.first, 1));
    // The off-beat cell of a beat: its half, or its last third on a triplet grid (the swung note).
    const std::size_t off = beat % 2 == 0 ? beat / 2 : beat - 1;
    for (std::size_t i = 0; i < n; ++i) switch (lane.follow)
        {
            case Lane::Follow::Kick:    out[i] = kick[i] * lane.amount; break;
            case Lane::Follow::Snare:   out[i] = snare[i] * lane.amount; break;
            case Lane::Follow::Hat:     out[i] = hat[i] * lane.amount; break;
            case Lane::Follow::Offbeat: {
                // Off the beat, between the kick and the snare: on the style's time-keeping, or
                // on the half-beats of a style that keeps none.
                const bool keeps = hasHat ? hat[i] > 0.0f : beat > 1 && i % beat == off;
                if (i % beat != 0 && kick[i] < 1.0f && snare[i] < 1.0f && keeps) out[i] = lane.amount;
                break;
            }
            case Lane::Follow::Accent: out[i] = kick[i] >= 1.0f || snare[i] >= 1.0f ? lane.amount : 0.0f; break;
            case Lane::Follow::Rest:
                out[i] = kick[i] <= 0.0f && snare[i] <= 0.0f && hat[i] <= 0.0f ? lane.amount : 0.0f;
                break;
            case Lane::Follow::Lane: // another lane's strokes: percussionHits lays them
            case Lane::Follow::None: break;
        }
    if (lane.follow == Lane::Follow::Offbeat
        && std::all_of (out.begin(), out.end(), [] (float w) { return w <= 0.0f; }))
    {
        // A groove with no free off-beat stroke (a blast beat, a brushed snare, a busy samba
        // kick): the half-beats, off the kick and the snare when they leave any, else all of them.
        for (int pass = 0; pass < 2; ++pass)
        {
            for (std::size_t i = 0; i < n; ++i)
                if (beat > 1 && i % beat == off && (pass == 1 || (kick[i] < 1.0f && snare[i] < 1.0f)))
                    out[i] = lane.amount;
            if (std::any_of (out.begin(), out.end(), [] (float w) { return w > 0.0f; })) break;
        }
    }
    return out;
}

namespace
{
/**
 * How many of a percussionist's optional cells play: fewer below a full groove (none at 0),
 * more above it, as far as the player's energy escalates.
 * @param persona the percussionist.
 * @param power 0..1.
 * @param densityScale the section's density.
 * @return the scale of its optional weights.
 */
float percussionScale (const PersonaDef& persona, float power, float densityScale)
{
    return power < kFullGroove ? std::max (0.0f, power) / kFullGroove
                               : densityScale * escalation (power, persona.energy);
}

/**
 * Every cell of a lane written on the style's grid, at its own tick.
 * @param size the lane's cells.
 * @return (cell, tick) pairs.
 */
std::vector<std::pair<std::size_t, std::uint16_t>> identityCells (std::size_t size)
{
    std::vector<std::pair<std::size_t, std::uint16_t>> cells;
    cells.reserve (size);
    for (std::size_t t = 0; t < size; ++t) cells.emplace_back (t, (std::uint16_t) t);
    return cells;
}
} // namespace

std::vector<Event> percussionHits (const std::vector<Lane>& lanes, const PersonaDef& persona, const StyleDef& style,
                                   float power, float densityScale, Rng& rng)
{
    const float scale = percussionScale (persona, power, densityScale);
    std::vector<Event> out;
    // The lanes of one rhythm pick together: a variant name the first lane draws plays in every
    // lane that has one of that name (the doum and the tek of a maqsum, never a baladi's doum).
    std::string rhythm;
    for (const auto& lane : lanes)
    {
        if (lane.follow != Lane::Follow::None)
        {
            // Locked on the style's groove (the style carries the pattern, the player the manner):
            // weights taken from the style's grid, the lane's own steps unused.
            Lane laid = lane;
            laid.weights = followWeights (lane, style);
            if (lane.follow == Lane::Follow::Lane) // where an earlier lane of the part struck, strong enough
                for (const auto& e : out)
                    if (e.piece == lane.followPiece && e.velocity >= lane.followMinVel && e.tick < laid.weights.size())
                        laid.weights[e.tick] = lane.amount;
            laid.variants.clear();
            laid.bias.reset();
            laid.velProfile.clear();
            playLane (laid, scale, identityCells (laid.weights.size()), rng, out);
            continue;
        }
        std::vector<bool> offGrid; // the lane's steps between two of the bar's ticks
        const auto cells = percussionCells (lane.weights.size(), style, persona.percussion.stepsPerBeat, &offGrid);
        playLane (lane, scale, cells, rng, out, &rhythm, &offGrid);
    }
    return out;
}

namespace
{
// Families, in order. Toms run high -> low (manual Appendix B: Tom 1..Tom 5).
const std::vector<std::vector<Piece>>& families()
{
    static const std::vector<std::vector<Piece>> f{
        // The rototoms first, above the high tom: a kit without them plays them on its highest toms.
        { Piece::Rototom1, Piece::Rototom2, Piece::Rototom3, Piece::Rototom4, Piece::HighTom, Piece::HighMidTom,
          Piece::LowMidTom, Piece::LowTom, Piece::FloorTom, Piece::LowFloorTom },
        // The 2nd snare first: a kit without it plays its strokes on the snare
        // (the nearest; a tie would go to the later member).
        { Piece::Snare2, Piece::Snare, Piece::SnareRimshot, Piece::SideStick },
        // Half open between closed and open: a kit without it plays it open (a tie goes to the later).
        { Piece::ClosedHat, Piece::HalfOpenHat, Piece::OpenHat, Piece::PedalHat },
        // The 2nd ride first, as the 2nd snare: a kit without it plays the ride, not its bell.
        { Piece::Ride2, Piece::Ride, Piece::RideBell },
        { Piece::Crash1, Piece::Crash2, Piece::China, Piece::Splash },
        { Piece::Kick, Piece::Kick2 },
    };
    return f;
}
enum Fam : std::size_t
{
    Toms,
    Snares,
    Hats,
    Rides,
    Crashes
};
std::optional<Piece> firstIn (const std::vector<Piece>& family, const std::set<Piece>& cap, bool reverse)
{
    if (reverse)
    {
        for (auto it = family.rbegin(); it != family.rend(); ++it)
            if (cap.count (*it)) return *it;
        return std::nullopt;
    }
    for (Piece p : family)
        if (cap.count (p)) return p;
    return std::nullopt;
}
} // namespace

std::optional<Piece> nearestInFamily (Piece p, const std::set<Piece>& capacity)
{
    if (capacity.count (p)) return p;
    for (const auto& fam : families())
    {
        const auto at = std::find (fam.begin(), fam.end(), p);
        if (at == fam.end()) continue;
        const long i = at - fam.begin();
        std::optional<Piece> best;
        long bestDist = 1L << 30;
        for (long j = 0; j < (long) fam.size(); ++j)
            if (capacity.count (fam[(std::size_t) j]) && std::labs (j - i) <= bestDist)
            {
                bestDist = std::labs (j - i); // <= : a tie goes to the later (lower) member
                best = fam[(std::size_t) j];
            }
        return best;
    }
    return std::nullopt;
}

namespace
{
/**
 * The stand-in of a percussion slot the kit lacks: the nearest sound of the same drum (Slap ->
 * Open -> Bass; Mute -> Slap -> Open -> Bass; Open -> Bass; Bass -> Open), then the same on each
 * drum numbered below; a percussion's Alt falls to its Main (a Main to its Alt), then to the
 * slot below. A kit with no hand drum at all plays them on General MIDI: drum 1 on the congas
 * (Bass low, the rest high), 2 on the bongo, 3 on the timbale, 4 on the low conga, else on
 * whichever of those the kit has. The
 * percussion slots have no General MIDI stand-in.
 * @param p the slot piece.
 * @param capacity what the kit plays.
 * @return the stand-in, or nullopt when there is none.
 */
std::optional<Piece> slotStandIn (Piece p, const std::set<Piece>& capacity)
{
    if (const auto drum = handDrumOf (p))
    {
        using S = DrumSound;
        std::vector<S> chain;
        switch (drum->second)
        {
            case S::Slap: chain = { S::Slap, S::Open, S::Bass }; break;
            case S::Mute: chain = { S::Mute, S::Slap, S::Open, S::Bass }; break;
            case S::Open: chain = { S::Open, S::Bass }; break;
            case S::Bass: chain = { S::Bass, S::Open }; break;
        }
        for (int d = drum->first; d >= 1; --d)
            for (const auto s : chain)
                if (capacity.count (handDrumPiece (d, s))) return handDrumPiece (d, s);
        for (int d = 1; d <= kHandDrums; ++d)
            for (const auto s : { S::Bass, S::Open, S::Slap, S::Mute })
                if (capacity.count (handDrumPiece (d, s))) return std::nullopt; // a slot kit: no GM guess
        Piece gm = Piece::CongaLow;
        switch (drum->first)
        {
            case 1:  gm = drum->second == S::Bass ? Piece::CongaLow : Piece::CongaHigh; break;
            case 2:  gm = Piece::Bongo; break;
            case 3:  gm = Piece::Timbale; break;
            default: gm = Piece::CongaLow; break;
        }
        if (capacity.count (gm)) return gm;
        for (const auto any : { Piece::CongaHigh, Piece::CongaLow, Piece::Bongo, Piece::Timbale })
            if (capacity.count (any)) return any; // the hand drum the kit has
        return std::nullopt;
    }
    if (const auto perc = percOf (p))
    {
        const auto other = perc->second == PercSound::Alt ? PercSound::Main : PercSound::Alt;
        for (int n = perc->first; n >= 1; --n)
            for (const auto s : { perc->second, other })
                if (capacity.count (percPiece (n, s))) return percPiece (n, s);
    }
    return std::nullopt;
}
} // namespace

std::optional<Piece> substitutePiece (Piece p, const std::set<Piece>& capacity)
{
    if (isSlotPiece (p)) return capacity.count (p) ? std::optional<Piece> (p) : slotStandIn (p, capacity);
    // A count-in on a kit with no sticks clicks on the rimshot, else on the snare.
    if (p == Piece::Sticks)
    {
        for (const Piece q : { Piece::Sticks, Piece::SnareRimshot })
            if (capacity.count (q)) return q;
        return nearestInFamily (Piece::Snare, capacity);
    }
    // A brush sweep (in no family) has no stick equivalent: dropped on a kit without it.
    if (auto same = nearestInFamily (p, capacity)) return same;
    const auto& f = families();
    const auto in = [&] (Fam fam) {
        return std::find (f[fam].begin(), f[fam].end(), p) != f[fam].end();
    };
    // Each fallback: a family, and whether to take its LAST present member.
    std::vector<std::pair<Fam, bool>> chain;
    if (in (Hats))
        chain = { { Rides, false }, { Toms, true } };        //: ride, then tom 5
    else if (in (Rides))
        chain = { { Hats, false }, { Toms, true } };   // the other time-keeper
    else if (in (Snares))
        chain = { { Toms, false } };                  // the highest tom
    else if (in (Toms))
        return nearestInFamily (Piece::Snare, capacity); // the snare (not the 2nd snare listed first)
    else if (in (Crashes))
        chain = { { Rides, false } };
    for (const auto& [fam, last] : chain)
        if (auto q = firstIn (f[fam], capacity, last)) return q;
    return std::nullopt;
}

void applySecondKickSnare (std::vector<Event>& events, const KitDef* kit)
{
    const auto active = kit ? kitActivePieces (*kit) : std::set<Piece>{};
    const bool kick2 = ! kit || active.count (Piece::Kick2);
    const bool snare2 = ! kit || active.count (Piece::Snare2);
    for (auto& e : events)
    {
        if (kick2 && e.piece == Piece::Kick)
            e.piece = Piece::Kick2;
        else if (snare2 && (e.piece == Piece::Snare || e.piece == Piece::SnareRimshot || e.piece == Piece::SideStick))
            e.piece = Piece::Snare2;
    }
}

Articulation sticksFor (const StyleDef& style, const PersonaDef& persona) noexcept
{ return isStickArticulation (persona.moodSticks) ? persona.moodSticks : style.sticks; }

void applyNoCymbals (std::vector<Event>& events, const std::vector<std::uint16_t>& pulses,
                     const std::set<Piece>& capacity)
{
    const auto toms = familyOf (Piece::HighTom); // high to low
    const auto firstTom = [&] (bool lowest) -> std::optional<Piece> {
        if (lowest)
        {
            for (auto it = toms.rbegin(); it != toms.rend(); ++it)
                if (capacity.count (*it)) return *it;
        }
        else
            for (const Piece t : toms)
                if (capacity.count (t)) return t;
        return std::nullopt;
    };
    const auto high = firstTom (false), low = firstTom (true);
    const bool cowbell = capacity.count (Piece::Cowbell) != 0;
    const auto onPulse = [&] (std::uint16_t t) {
        return pulses.empty() ? t == 0 : std::binary_search (pulses.begin(), pulses.end(), t);
    };
    const auto leftHandAt = [&] (std::uint16_t t) {
        return std::any_of (events.begin(), events.end(),
                            [t] (const Event& e) { return e.tick == t && e.limb == Limb::LeftHand; });
    };
    std::vector<Event> kicks;
    for (auto& e : events) switch (e.piece)
        {
            case Piece::ClosedHat:
            case Piece::HalfOpenHat:
            case Piece::OpenHat:
            case Piece::Ride:
            case Piece::Ride2:
            case Piece::RideBell:
                // The time on the skins: the cowbell marks the beats, the tom plays the rest.
                if (cowbell && onPulse (e.tick))
                    e.piece = Piece::Cowbell;
                else if (high)
                    e.piece = *high;
                else
                    e.velocity = 0; // no tom: dropped below
                e.limb = Limb::RightHand;
                e.articulation = Articulation::Single;
                break;
            case Piece::Crash1:
            case Piece::Crash2:
            case Piece::China:
            case Piece::Splash:
                // A crash becomes a skin hit: the lowest tom and the kick together.
                if (! low)
                {
                    e.velocity = 0;
                    break;
                }
                e.piece = *low;
                e.limb = Limb::RightHand;
                e.articulation = Articulation::Single;
                if (std::none_of (events.begin(), events.end(), [&e] (const Event& k) {
                        return k.tick == e.tick && (k.piece == Piece::Kick || k.piece == Piece::Kick2);
                    }))
                {
                    Event k = e;
                    k.piece = Piece::Kick;
                    k.limb = Limb::RightFoot;
                    kicks.push_back (k);
                }
                break;
            case Piece::PedalHat:
                // The hi-hat foot: a soft cross-stick when the left hand is free, else nothing.
                if (capacity.count (Piece::SideStick) && ! leftHandAt (e.tick))
                {
                    e.piece = Piece::SideStick;
                    e.limb = Limb::LeftHand;
                    e.velocity = (std::uint8_t) std::max (1, e.velocity / 2);
                }
                else
                    e.velocity = 0;
                break;
            default: break;
        }
    events.erase (std::remove_if (events.begin(), events.end(), [] (const Event& e) { return e.velocity == 0; }),
                  events.end());
    events.insert (events.end(), kicks.begin(), kicks.end());
    resolvePlayability (events);
}

void applySticks (std::vector<Event>& events, Articulation sticks)
{
    if (! isStickArticulation (sticks)) return;
    const auto drumOrCymbal = [] (Piece p) {
        switch (p)
        {
            case Piece::Snare:
            case Piece::Snare2:
            case Piece::SnareRimshot:
            case Piece::Crash1:
            case Piece::Crash2:
            case Piece::China:
            case Piece::Splash:       return true;
            default:                  return isTimeCymbal (p) || familyOf (p) == familyOf (Piece::HighTom); // a tom
        }
    };
    for (auto& e : events)
        if ((e.limb == Limb::LeftHand || e.limb == Limb::RightHand) && e.articulation != Articulation::Grace
            && drumOrCymbal (e.piece))
            e.articulation = sticks;
}

void applyHalfTime (std::vector<Event>& events, std::uint16_t ticksPerBar)
{
    if (ticksPerBar == 0) return;
    const auto backbone = [] (Piece p) {
        return p == Piece::Kick || p == Piece::Kick2 || p == Piece::Snare || p == Piece::SnareRimshot
            || p == Piece::SideStick || p == Piece::Snare2;
    };
    // The map tick -> 2 x tick is one-to-one, so no two backbone strokes meet.
    events.erase (std::remove_if (events.begin(), events.end(),
                                  [&] (const Event& e) { return backbone (e.piece) && 2 * e.tick >= ticksPerBar; }),
                  events.end());
    for (auto& e : events)
        if (backbone (e.piece)) e.tick = static_cast<std::uint16_t> (2 * e.tick);
    resolvePlayability (events); // a moved stroke may meet another piece of its limb
}

std::vector<Piece> familyOf (Piece p)
{
    for (const auto& fam : families())
        if (std::find (fam.begin(), fam.end(), p) != fam.end()) return fam;
    return {};
}

void applyKitRouting (std::vector<Event>& events, const KitDef& kit)
{
    const auto active = kitActivePieces (kit);
    std::vector<Event> routed;
    routed.reserve (events.size());
    bool moved = false;
    for (auto e : events)
    {
        if (! active.count (e.piece))
        {
            moved = true; // moved or dropped: the bar's strokes changed
            std::optional<Piece> to;
            switch (padState (kit, e.piece))
            {
                case PadState::Muted:    continue;
                case PadState::Redirect: to = padRedirectTarget (kit, e.piece); break;
                default:                 to = substitutePiece (e.piece, active); break;
            }
            if (! to || ! active.count (*to)) continue;
            e.piece = *to;
            e.limb = limbDefault (*to);
        }
        // A brush or mallet stroke the pad cannot sound apart: the plain stroke, at the velocity the
        // style or mood wrote for it (a brush style is written soft; lowering it again doubles it).
        if (isStickArticulation (e.articulation) && ! findKitArticulation (kit, e.piece, e.articulation))
            e.articulation = Articulation::Single;
        routed.push_back (e);
    }
    events = std::move (routed);
    if (moved) resolvePlayability (events);
}

bool isExtensivePercussion (Piece p) noexcept
{
    switch (p)
    {
        case Piece::CongaHigh:
        case Piece::CongaLow:
        case Piece::Bongo:
        case Piece::Timbale:
        case Piece::Maracas:
        case Piece::Cabasa:
        case Piece::Claves:
        case Piece::Guiro:
        case Piece::Agogo:
        case Piece::WoodBlock:
        case Piece::HandClap:  return true;
        default:               return isSlotPiece (p); // a percussion slot is hand percussion too
    }
}

Limb limbDefault (Piece p) noexcept
{
    if (isSlotPiece (p)) return Limb::Percussion; // the percussion section's own hands, one per piece
    switch (p)
    {
        case Piece::Kick:
        case Piece::Kick2:      return Limb::RightFoot;
        case Piece::PedalHat:   return Limb::LeftFoot;
        case Piece::Snare:
        case Piece::Snare2:
        case Piece::BrushSweep:
        case Piece::SideStick:  return Limb::LeftHand;
        case Piece::Maracas:
        case Piece::Cabasa:
        case Piece::Tambourine:
        case Piece::CongaLow:   return Limb::LeftHand;
        default:                return Limb::RightHand;
    }
}

void applyPercLimit (std::vector<Event>& events, float limit)
{
    limit = std::clamp (limit, 0.0f, 1.0f);
    if (limit >= 1.0f) return;
    std::vector<std::size_t> perc;
    for (std::size_t i = 0; i < events.size(); ++i)
        if (isExtensivePercussion (events[i].piece)) perc.push_back (i);
    if (perc.empty()) return;
    const std::size_t keep = static_cast<std::size_t> (std::round (static_cast<float> (perc.size()) * limit));
    // Drop the quietest extensive-perc hits first.
    std::sort (perc.begin(), perc.end(),
               [&] (std::size_t a, std::size_t b) { return events[a].velocity < events[b].velocity; });
    std::unordered_set<std::size_t> drop;
    for (std::size_t i = 0; i + keep < perc.size(); ++i) drop.insert (perc[i]);
    std::vector<Event> kept;
    kept.reserve (events.size() - drop.size());
    for (std::size_t i = 0; i < events.size(); ++i)
        if (drop.find (i) == drop.end()) kept.push_back (events[i]);
    events = std::move (kept);
}

namespace
{
// Apply one persona element to the groove.
// Feel only records timing_std + pocket (applied later in step 4).
/** A deterministic 0..1 value for (bar seed, tick, salt): accents decide with
    it instead of drawing from the bar rng, so adding or tuning an accent never
    shifts the bar's other random choices.
    @return a value in [0, 1) */
float unitHash (std::uint64_t seed, std::uint32_t tick, std::uint32_t salt) noexcept
{
    std::uint64_t h = seed ^ (0x9E3779B97F4A7C15ULL * (tick + 1)) ^ (0xC2B2AE3D27D4EB4FULL * (salt + 1));
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDULL;
    h ^= h >> 33;
    h *= 0xC4CEB9FE1A85EC53ULL;
    h ^= h >> 33;
    return (float) (h >> 40) / (float) (1ULL << 24);
}

/**
 * The beats of the host bar, in cells: each beat in x/2 and x/4, each group head in x/8 and x/16
 * (the meter's grouping: 7/8 = 2+2+3 has three).
 * @param style the style laid in the host meter.
 * @param ticksPerBar the bar's cells.
 * @return the beats' first cells, in order.
 */
std::vector<std::uint16_t> barBeats (const StyleDef& style, std::uint16_t ticksPerBar)
{
    const auto [num, den] = style.timeSignature;
    std::vector<std::uint16_t> beats;
    if (num == 0 || ticksPerBar == 0) return beats;
    const auto pulse = perBeatOf (ticksPerBar, num);
    if (den <= 4)
    {
        for (std::uint16_t b = 0; b < num; ++b) beats.push_back ((std::uint16_t) (b * pulse));
        return beats;
    }
    std::uint16_t at = 0;
    for (const auto g : meterGrouping (num, den, style.beatGrouping ? &*style.beatGrouping : nullptr))
    {
        if (at >= ticksPerBar) break;
        beats.push_back (at);
        at = (std::uint16_t) (at + g * pulse);
    }
    return beats;
}

/**
 * Where a pulse falls in the host bar (see PulseElement).
 * @param style the style laid in the host meter.
 * @param ticksPerBar the bar's cells.
 * @param where the places.
 * @return the cells (every cell for All).
 */
std::set<std::uint16_t> pulseTicks (const StyleDef& style, std::uint16_t ticksPerBar, PulseElement::Where where)
{
    using W = PulseElement::Where;
    std::set<std::uint16_t> at;
    const auto beats = barBeats (style, ticksPerBar);
    switch (where)
    {
        case W::All:
            for (std::uint16_t t = 0; t < ticksPerBar; ++t) at.insert (t);
            break;
        case W::Beats: at.insert (beats.begin(), beats.end()); break;
        case W::Backbeat:
            for (std::size_t i = 1; i < beats.size(); i += 2) at.insert (beats[i]);
            break;
        case W::Beat3:
            if (beats.size() > 2) at.insert (beats[2]);
            break;
        case W::Offbeats: {
            const auto [num, den] = style.timeSignature;
            if (den >= 8 && num > 0)
            {
                // The pulses inside each group: 7/8 = 2+2+3 -> the 2nd, 4th, 6th and 7th eighths.
                const auto pulse = perBeatOf (ticksPerBar, num);
                const std::set<std::uint16_t> heads (beats.begin(), beats.end());
                for (std::uint16_t t = 0; t < ticksPerBar; t = (std::uint16_t) (t + pulse))
                    if (! heads.count (t)) at.insert (t);
                break;
            }
            // Between two beats: the "and", or the last triplet of a beat cut in three (a shuffle).
            for (std::size_t i = 0; i < beats.size(); ++i)
            {
                const int len = (i + 1 < beats.size() ? beats[i + 1] : ticksPerBar) - beats[i];
                if (len < 2) continue;
                const int off = len % 2 != 0 && len % 3 == 0 ? (2 * len) / 3 : len / 2;
                at.insert ((std::uint16_t) (beats[i] + off));
            }
            break;
        }
    }
    return at;
}

void applyElement (const PersonaElement& element, float power, std::vector<Event>& groove, float& timingStd,
                   std::map<Piece, float>& pocket, std::array<float, 3>& strengthFactors, Rng& rng,
                   std::uint16_t ticksPerBar, std::uint8_t beats, const std::set<Piece>& cap, float esc,
                   const StyleDef& style)
{
    if (auto* f = std::get_if<FeelElement> (&element))
    {
        timingStd = f->timingStdMs;
        for (const auto& [p, ms] : f->pocketMsPerPiece) pocket[p] = ms;
        strengthFactors = f->strengthFactors;
    }
    else if (auto* r = std::get_if<RedirectionElement> (&element))
    {
        // Manual: the events move to another sound. A target the style
        // lacks moves them to its nearest relative, never nowhere.
        const auto to = substitutePiece (r->to, cap);
        if ((! r->whenPowerAbove.has_value() || power >= *r->whenPowerAbove) && to)
            for (auto& ev : groove)
                if (ev.piece == r->from)
                {
                    ev.piece = *to;
                    ev.limb = limbDefault (*to);
                }
    }
    else if (auto* ph = std::get_if<LeadHandElement> (&element))
    {
        // Manual: at high power the hat hand moves to the ride, semi-open
        // or open hats, or a crash. If the style has no such voice (a hard-rock
        // kit with no ride), open the hat instead -- the hand still lifts; it
        // must never fall silent (the capacity gate would delete a route to an
        // absent ride, so "louder" used to mean "no hats at all").
        const Piece to = cap.count (ph->routeTo) ? ph->routeTo : Piece::OpenHat;
        if (power >= ph->threshold && cap.count (to))
        {
            float moved = 0.0f, velSum = 0.0f;
            for (auto& ev : groove)
                if (ev.piece == Piece::ClosedHat)
                {
                    ev.piece = to;
                    moved += 1.0f;
                    velSum += ev.velocity;
                }
            // The left foot keeps time on the hat the hand has left.
            if (moved > 0.0f) applyHihatFoot (groove, ph->foot, ticksPerBar, style, velSum / moved);
        }
        // A style with no hi-hat at all (a ride- or crash-led metal groove):
        // the hand is already off the hat, so at the same power the foot keeps
        // time on the stand every kit has.
        if (power >= ph->threshold && ! cap.count (Piece::ClosedHat) && cap.count (Piece::PedalHat))
        {
            float vel = 0.0f;
            for (const auto& ev : groove)
                if (ev.limb == Limb::RightHand) vel = std::max (vel, (float) ev.velocity);
            if (vel > 0.0f) applyHihatFoot (groove, ph->foot, ticksPerBar, style, vel);
        }
    }
    else if (auto* acs = std::get_if<AutoCrossStickElement> (&element))
    {
        if (power <= acs->threshold && cap.count (Piece::SideStick))
            for (auto& ev : groove)
                if (ev.piece == Piece::Snare) ev.piece = Piece::SideStick;
    }
    else if (auto* ar = std::get_if<AutoRimshotElement> (&element))
    {
        if (power >= ar->threshold && cap.count (ar->routeTo))
            for (auto& ev : groove)
                if (ev.piece == Piece::Snare) ev.piece = ar->routeTo;
    }
    else if (auto* red = std::get_if<ReductionElement> (&element))
    {
        // Progressive cascade as power drops: cross-stick, then
        // ghosts and open/ride hats go, then the snare turns to kick and toms/
        // crashes go, then hats only. It lives in the LOWER part of the range:
        // the whole groove plays from kFullGroove up for every drummer, so the
        // top of the Power knob means "play out", never "already thinning".
        // `curve` sets how long a drummer holds on below that: a higher curve
        // starts each stage later (lower power).
        const float c = std::max (red->curve, 0.01f);
        const float p = power;
        const float stage1 = std::min (0.36f / c, kFullGroove);
        const float stage2 = std::min (0.26f / c, stage1 - 0.01f);
        const float stage3 = std::min (0.16f / c, stage2 - 0.01f);
        const float stage4 = std::min (0.06f / c, stage3 - 0.01f);

        if (p < stage1)
            for (auto& ev : groove)
                if (ev.piece == Piece::Snare && ev.priority >= 7)
                {
                    ev.piece = Piece::SideStick;
                    ev.limb = Limb::LeftHand;
                }

        if (p < stage2)
        {
            groove.erase (std::remove_if (groove.begin(), groove.end(),
                                          [] (const Event& ev) {
                                              return (ev.piece == Piece::Snare || ev.piece == Piece::SideStick)
                                                  && ev.priority < 7;
                                          }),
                          groove.end());
            for (auto& ev : groove)
                if (ev.piece != Piece::ClosedHat && isTimeCymbal (ev.piece))
                {
                    ev.piece = Piece::ClosedHat;
                    ev.limb = Limb::RightHand;
                }
        }

        if (p < stage3)
        {
            for (auto& ev : groove)
                if (ev.piece == Piece::Snare || ev.piece == Piece::SideStick)
                {
                    ev.piece = Piece::Kick;
                    ev.limb = Limb::RightFoot;
                }
            groove.erase (std::remove_if (groove.begin(), groove.end(),
                                          [] (const Event& ev) {
                                              switch (ev.piece)
                                              {
                                                  case Piece::HighTom:
                                                  case Piece::HighMidTom:
                                                  case Piece::LowMidTom:
                                                  case Piece::LowTom:
                                                  case Piece::FloorTom:
                                                  case Piece::LowFloorTom:
                                                  case Piece::Crash1:
                                                  case Piece::Crash2:
                                                  case Piece::China:
                                                  case Piece::Splash:      return true;
                                                  default:                 return false;
                                              }
                                          }),
                          groove.end());
            // Drop duplicate kicks on the same tick, keeping the louder.
            std::sort (groove.begin(), groove.end(), [] (const Event& a, const Event& b) {
                if (a.tick != b.tick) return a.tick < b.tick;
                return a.velocity > b.velocity;
            });
            groove.erase (std::unique (groove.begin(), groove.end(),
                                       [] (const Event& a, const Event& b) {
                                           return a.tick == b.tick && a.piece == Piece::Kick && b.piece == Piece::Kick;
                                       }),
                          groove.end());
        }

        if (p < stage4)
            groove.erase (std::remove_if (groove.begin(), groove.end(),
                                          [] (const Event& ev) {
                                              return ! (ev.piece == Piece::ClosedHat || ev.piece == Piece::PedalHat
                                                        || ev.piece == Piece::HalfOpenHat
                                                        || ev.piece == Piece::OpenHat);
                                          }),
                          groove.end());
    }
    else if (auto* sg = std::get_if<GhostLayerElement> (&element))
    {
        // A ghost is a low-power copy of the nearest FOLLOWING snare stroke
        // (reference: "Ghosting" = a low power clone of the nearest following
        // hit, with a velocity range): ~45% of it, so it tracks the backbeat
        // instead of a flat 30 that a GM kit barely voices. The +-6 spread is a
        // hash of the tick and that stroke, NOT an rng draw, so adding ghosts
        // leaves the rest of the bar's random choices untouched; same bar ->
        // same ghosts on every replay.
        constexpr float kGhostShare = 0.45f;
        constexpr int kGhostSpread = 6;
        // Reference strokes = the snares already in the bar, read BEFORE any
        // ghost is added (so a ghost never copies a ghost).
        auto followingSnareVel = [snares = groove] (std::uint16_t t) {
            int best = -1, bestDist = 1 << 30;
            for (const auto& ev : snares)
            {
                if (ev.piece != Piece::Snare) continue;
                const int d =
                    (int) ev.tick > (int) t ? (int) ev.tick - (int) t : (int) ev.tick - (int) t + (1 << 16); // wrap
                if (d < bestDist)
                {
                    bestDist = d;
                    best = ev.velocity;
                }
            }
            return best > 0 ? best : 90; // no snare stroke in the bar: a typical backbeat
        };
        // One ghost per beat at most, on the beat's off-partial (the "&" of a
        // 16th grid: tick 2, 6, 10, 14 in 4/4 @16), computed from the bar's
        // real grid so 3/4, 7/8 or a triplet grid never get a ghost past the
        // bar line.
        const std::uint16_t perBeat = perBeatOf (ticksPerBar, beats);
        // An energetic drummer ghosts more as it plays out (esc > 1 above a
        // full-groove power); never more than one per beat.
        const float density = std::min (1.0f, sg->density * esc);
        const std::size_t n = std::min<std::size_t> (beats, static_cast<std::size_t> (density * (float) beats));
        for (std::size_t k = 0; k < n; ++k)
        {
            Event e;
            e.tick = static_cast<std::uint16_t> (k * perBeat + perBeat / 2);
            if (e.tick >= ticksPerBar) break;
            e.limb = Limb::LeftHand;
            e.piece = Piece::Snare;
            const int ref = followingSnareVel (e.tick);
            const std::uint32_t h = ((std::uint32_t) e.tick * 2654435761u) ^ ((std::uint32_t) ref * 40503u);
            const int jitter = (int) ((h >> 11) % (2 * kGhostSpread + 1)) - kGhostSpread;
            // Always softer than the stroke it copies, even on a quiet style.
            const int v = std::min ((int) std::lround (kGhostShare * (float) ref) + jitter, ref - 1);
            e.velocity = (std::uint8_t) std::clamp (v, 1, 127);
            e.priority = 2;
            groove.push_back (e);
        }
        // Ghosts on the toms too: one a beat at most, on the beat's last partial (the "a" of a
        // 16th grid), floor tom and low tom in turn, as soft as the snare ghosts. Never on the
        // snare ghost's own cell, never on a tom the drummer may not play here.
        const float tomDensity = std::min (1.0f, sg->toms * esc);
        const std::size_t nt = std::min<std::size_t> (beats, static_cast<std::size_t> (tomDensity * (float) beats));
        for (std::size_t k = 0; k < nt; ++k)
        {
            const auto tick = static_cast<std::uint16_t> (k * perBeat + (perBeat * 3) / 4);
            if (tick >= ticksPerBar) break;
            if (tick == k * perBeat + perBeat / 2 || tick == k * perBeat) continue;
            const auto tom = nearestInFamily (k % 2 == 0 ? Piece::FloorTom : Piece::LowTom, cap);
            if (! tom) continue;
            Event e;
            e.tick = tick;
            e.limb = Limb::LeftHand;
            e.piece = *tom;
            const int ref = followingSnareVel (e.tick);
            const std::uint32_t h = ((std::uint32_t) e.tick * 2246822519u) ^ ((std::uint32_t) ref * 40503u);
            const int jitter = (int) ((h >> 11) % (2 * kGhostSpread + 1)) - kGhostSpread;
            const int v = std::min ((int) std::lround (kGhostShare * (float) ref) + jitter, ref - 1);
            e.velocity = (std::uint8_t) std::clamp (v, 1, 127);
            e.priority = 2;
            groove.push_back (e);
        }
    }
    else if (auto* tg = std::get_if<TomPatternElement> (&element))
    {
        // Pick the melodic motif for this bar: the base pattern, or one of the
        // named altPatterns, chosen uniformly and deterministically by the bar
        // rng. Empty altPatterns -> always the base pattern (unchanged).
        const std::vector<std::pair<std::uint16_t, Piece>>* motif = &tg->pattern;
        if (! tg->altPatterns.empty())
        {
            // index 0 = base pattern, 1..N = altPatterns.
            const std::size_t choices = tg->altPatterns.size() + 1;
            const std::size_t pick = (std::size_t) (rng.nextFloat() * (float) choices);
            if (pick >= 1 && pick <= tg->altPatterns.size()) motif = &tg->altPatterns[pick - 1].pattern;
        }
        // A tom pattern plays on the style's own toms: each step on
        // the nearest one; a style with no tom has no tom pattern.
        for (const auto& [tick, wanted] : *motif)
        {
            const auto piece = nearestInFamily (wanted, cap);
            if (! piece) continue;
            Event e;
            e.tick = tick;
            e.limb = limbDefault (*piece);
            e.piece = *piece;
            e.velocity = 90;
            e.priority = tg->priority;
            groove.push_back (e);
        }
        // Continuous tom roll woven into the groove: scatter extra tom hits on
        // empty cells at probability `roll`, at a velocity share set by amount.
        if (tg->roll > 0.0f && ticksPerBar > 0)
        {
            static const Piece toms[] = { Piece::HighTom, Piece::HighMidTom, Piece::LowMidTom, Piece::LowTom,
                                          Piece::FloorTom };
            const std::uint8_t vel = (std::uint8_t) std::clamp (60.0f + 50.0f * tg->amount, 1.0f, 127.0f);
            for (std::uint16_t t = 0; t < ticksPerBar; ++t)
            {
                if (rng.nextFloat() >= tg->roll) continue;
                // skip a cell already busy on a hand voice to stay playable
                bool busyHand = false;
                for (const auto& ev : groove)
                    if (ev.tick == t && (ev.limb == Limb::LeftHand || ev.limb == Limb::RightHand))
                    {
                        busyHand = true;
                        break;
                    }
                if (busyHand) continue;
                const auto tom = nearestInFamily (toms[(std::size_t) (rng.nextFloat() * 5.0f) % 5], cap);
                if (! tom) continue;
                Event e;
                e.tick = t;
                e.piece = *tom;
                e.limb = limbDefault (e.piece);
                e.velocity = vel;
                e.priority = tg->priority;
                groove.push_back (e);
            }
        }
    }
    else if (auto* tr = std::get_if<TomRedirectElement> (&element))
    {
        // Move a groove voice onto a tom at/above the power threshold -- only
        // onto a tom the style has (else the voice would vanish, not move).
        // The nearest tom the style has stands in for an absent one; no tom at
        // all -> the voice stays where it is.
        const auto toTom = nearestInFamily (tr->toTom, cap);
        if (power >= tr->threshold && toTom)
        {
            const Piece from = tr->from == TomRedirectElement::From::Snare ? Piece::Snare : Piece::ClosedHat;
            for (auto& ev : groove)
                if (ev.piece == from)
                {
                    ev.piece = *toTom;
                    ev.limb = limbDefault (*toTom);
                }
        }
    }
    else if (auto* fl = std::get_if<FlamElement> (&element))
    {
        // Turn strong left-hand snare/tom hits into flams: a soft grace note on
        // the SAME grid tick, kFlamLeadMs ahead of the main hit (a flam is a
        // grace a few tens of ms early, not a 16th-note double strike). Tagged
        // Articulation::Grace; anchorGraceNotes keeps it kFlamLeadMs ahead of
        // its main stroke whatever feel is added later, so the flam sounds the
        // same every replay.
        auto isSnareOrTom = [] (Piece p) {
            return p == Piece::Snare || p == Piece::SnareRimshot || p == Piece::HighTom || p == Piece::HighMidTom
                || p == Piece::LowMidTom || p == Piece::LowTom || p == Piece::FloorTom || p == Piece::LowFloorTom;
        };
        std::vector<Event> flams;
        for (const auto& ev : groove)
        {
            if (ev.limb != Limb::LeftHand) continue;
            if (! isSnareOrTom (ev.piece)) continue;
            if (ev.velocity < fl->minVel) continue;
            if (ev.articulation == Articulation::Grace) continue; // never flam a grace
            if (rng.nextFloat() >= fl->amount) continue;
            Event g = ev;
            g.velocity = static_cast<std::uint8_t> (std::clamp ((int) ev.velocity - 35, 1, 127));
            g.articulation = Articulation::Grace;
            g.microTimingMs = ev.microTimingMs - kFlamLeadMs;
            g.priority = ev.priority;
            flams.push_back (g);
        }
        groove.insert (groove.end(), flams.begin(), flams.end());
    }
    else if (auto* bias = std::get_if<BiasElement> (&element))
    {
        groove.erase (std::remove_if (groove.begin(), groove.end(),
                                      [&] (const Event& ev) {
                                          if (ev.piece != bias->piece) return false;
                                          const std::size_t t = ev.tick;
                                          const bool allowed =
                                              t < bias->allowedTicks.size() ? bias->allowedTicks[t] : true;
                                          return ! allowed;
                                      }),
                      groove.end());
    }
    // RudimentElement: colours fills, no-op on the base groove.
}

/** Add the drummer's accents to a composed groove (after its other habits).
    Every accent stays inside the style's vocabulary (`cap`) and the bar, and
    decides with unitHash, never the bar rng.
    @param a       the drummer's accent doses
    @param groove  the bar so far (modified in place)
    @param power   0..1 section power
    @param esc     the drummer's escalation at this power (>= 1)
    @param seed    the bar seed
    @param ticksPerBar, beats  the bar grid
    @param cap     the style's voices */
void applyAccents (const AccentElement& a, std::vector<Event>& groove, float power, float esc, std::uint64_t seed,
                   std::uint16_t ticksPerBar, std::uint8_t beats, const std::set<Piece>& cap)
{
    if (power < a.minPower || groove.empty()) return;
    // Every note the accents add or change is marked as theirs at the end (one exit, below).
    const std::vector<Event> before = groove;
    const auto dose = [esc] (float d) {
        return std::clamp (d * esc, 0.0f, 1.0f);
    };
    const std::uint16_t perBeat = perBeatOf (ticksPerBar, beats);
    auto strokeAt = [&groove] (std::uint16_t t, Piece p) {
        return std::find_if (groove.begin(), groove.end(),
                             [&] (const Event& e) {
                                 return e.tick == t && e.piece == p && e.articulation != Articulation::Grace;
                             })
            != groove.end();
    };
    auto add = [&groove] (std::uint16_t t, Piece p, Limb l, int vel, std::uint8_t prio) {
        Event e;
        e.tick = t;
        e.piece = p;
        e.limb = l;
        e.velocity = (std::uint8_t) std::clamp (vel, 1, 127);
        e.priority = prio;
        groove.push_back (e);
    };
    auto loudest = [&groove] (Piece p, int def) {
        int v = 0;
        for (const auto& e : groove)
            if (e.piece == p) v = std::max (v, (int) e.velocity);
        return v > 0 ? v : def;
    };

    // Cymbals: at most one crash per bar, on a beat that carries a kick.
    if (const float d = dose (a.cymbals); d > 0.0f && unitHash (seed, 0, 1) < d)
    {
        // Which cymbal: the ones the style has (its lanes, fills, reach), by taste.
        // The crash is the everyday one; the second crash and the china come out
        // as the power rises (aggressive styles list them, others never do); a
        // splash is the light one. With a single cymbal available, that one.
        std::optional<Piece> cym;
        {
            const std::pair<Piece, float> taste[] = { { Piece::Crash1, 4.0f },
                                                      { Piece::Crash2, 2.0f * (0.4f + power) },
                                                      { Piece::China, 1.5f * power },
                                                      { Piece::Splash, 1.2f - power } };
            float total = 0.0f;
            for (const auto& [p, w] : taste)
                if (cap.count (p)) total += std::max (w, 0.05f);
            float roll = unitHash (seed, 0, 6) * total;
            for (const auto& [p, w] : taste)
                if (cap.count (p))
                {
                    cym = p; // the last one stays if rounding leaves a hair
                    roll -= std::max (w, 0.05f);
                    if (roll < 0.0f) break;
                }
        }
        std::vector<std::uint16_t> beatsWithKick;
        for (std::uint16_t t = 0; t < ticksPerBar; t = (std::uint16_t) (t + perBeat))
            if (strokeAt (t, Piece::Kick)) beatsWithKick.push_back (t);
        if (cym && ! beatsWithKick.empty())
        {
            const auto t = beatsWithKick[(std::size_t) (unitHash (seed, 0, 2) * (float) beatsWithKick.size())];
            // Priority 8: the hand leaves the hat, or a crash lane, for this cymbal.
            add (t, *cym, Limb::RightHand, loudest (Piece::Kick, 100) + 5, 8);
        }
    }

    // Open hats: the last off-beat closed hat opens most often, others rarely.
    // A hand that rides the ride (no hi-hat in the groove) rings its bell
    // there instead: the same lift, on the cymbal it is playing.
    const bool onHat =
        std::any_of (groove.begin(), groove.end(), [] (const Event& e) { return e.piece == Piece::ClosedHat; });
    const Piece rides = onHat ? Piece::ClosedHat : Piece::Ride;
    const Piece opens = onHat ? Piece::OpenHat : Piece::RideBell;
    if (const float d = dose (a.openHats); d > 0.0f && cap.count (opens))
    {
        std::vector<Event*> offs;
        for (auto& e : groove)
            if (e.piece == rides && e.tick % perBeat != 0) offs.push_back (&e);
        std::sort (offs.begin(), offs.end(), [] (const Event* x, const Event* y) { return x->tick < y->tick; });
        int opened = 0;
        for (std::size_t i = 0; i < offs.size() && opened < 2; ++i)
        {
            const bool last = i + 1 == offs.size();
            if (unitHash (seed, offs[i]->tick, 3) < (last ? d : d * 0.25f))
            {
                offs[i]->piece = opens;
                ++opened;
            }
        }
    }

    // Leading hats: the hat (or ride) stroke just before a backbeat snare opens, so the hand
    // leads into the backbeat. A snare on a beat other than the first is a backbeat here.
    if (const float d = dose (a.leadingHats); d > 0.0f && cap.count (opens))
    {
        std::vector<std::uint16_t> backbeats;
        for (const auto& e : groove)
            if ((e.piece == Piece::Snare || e.piece == Piece::SnareRimshot || e.piece == Piece::SideStick)
                && e.articulation != Articulation::Grace && e.tick > 0 && e.tick % perBeat == 0)
                backbeats.push_back (e.tick);
        for (const auto s : backbeats)
        {
            Event* lead = nullptr;
            for (auto& e : groove)
                if (e.piece == rides && e.tick < s && e.tick + perBeat > s && (! lead || e.tick > lead->tick))
                    lead = &e;
            if (lead && unitHash (seed, lead->tick, 17) < d) lead->piece = opens;
        }
    }

    // Hat chatter: soft sixteenths slipped between the hi-hat's eighths, a few
    // of them opened -- a busy, talking right hand. Only on a straight grid
    // with sixteenths, and only where the hand is free.
    if (const float d = dose (a.hatChatter); d > 0.0f && cap.count (Piece::ClosedHat) && perBeat % 4 == 0)
    {
        const auto sixteenth = (std::uint16_t) (perBeat / 4);
        std::vector<Event> slips;
        for (const auto& e : groove)
        {
            const auto t = (std::uint16_t) (e.tick + sixteenth);
            if (e.piece != Piece::ClosedHat || e.tick % (2 * sixteenth) != 0 || t >= ticksPerBar) continue;
            const bool handBusy = std::any_of (groove.begin(), groove.end(), [t] (const Event& x) {
                return x.tick == t && x.limb == Limb::RightHand;
            });
            if (handBusy || unitHash (seed, e.tick, 11) >= d * 0.6f) continue;
            Event s;
            s.tick = t;
            // A slip it opens opens half way (the kit pass plays it open on a kit without one).
            s.piece = unitHash (seed, e.tick, 12) < d * 0.25f ? Piece::HalfOpenHat : Piece::ClosedHat;
            s.limb = Limb::RightHand;
            s.velocity = (std::uint8_t) std::clamp ((int) std::lround (0.6 * e.velocity), 1, 127);
            s.priority = 2;
            slips.push_back (s);
        }
        groove.insert (groove.end(), slips.begin(), slips.end());
    }

    // Gallop: a kick right before a backbeat snare (the cell before it), where the foot is free.
    // At most one before each backbeat; two a bar.
    if (const float d = dose (a.gallop); d > 0.0f && cap.count (Piece::Kick))
    {
        const int vel = (int) std::lround (0.85 * loudest (Piece::Kick, 95));
        int added = 0;
        for (std::uint16_t b = perBeat; b < ticksPerBar && added < 2; b = (std::uint16_t) (b + 2 * perBeat))
        {
            const auto t = (std::uint16_t) (b - 1);
            const bool footBusy = std::any_of (groove.begin(), groove.end(), [t] (const Event& e) {
                return e.tick == t && e.limb == Limb::RightFoot;
            });
            // The backbeat as it is played here: the snare, a rimshot or a cross-stick.
            const bool backbeat =
                strokeAt (b, Piece::Snare) || strokeAt (b, Piece::SnareRimshot) || strokeAt (b, Piece::SideStick);
            if (backbeat && ! footBusy && unitHash (seed, t, 14) < d * 0.7f)
            {
                add (t, Piece::Kick, Limb::RightFoot, vel, basePriority (Piece::Kick));
                ++added;
            }
        }
    }

    // Throw-ins: one small figure at the end of a beat -- a soft snare, then the high tom on the
    // beat's last sixteenth, the hand leaving the hat for it. Only on a grid with sixteenths,
    // where the left hand is free, and on a voice the style allows.
    if (const float d = dose (a.throwIns); d > 0.0f && perBeat % 4 == 0 && unitHash (seed, 0, 15) < d * 0.6f)
    {
        const Piece tom = cap.count (Piece::HighTom) ? Piece::HighTom
            : cap.count (Piece::HighMidTom)          ? Piece::HighMidTom
                                                     : Piece::Snare;
        const auto sixteenth = (std::uint16_t) (perBeat / 4);
        const auto beatsInBar = (std::uint16_t) (ticksPerBar / perBeat);
        const auto beat = (std::uint16_t) std::min<int> (beatsInBar - 1, (int) (unitHash (seed, 0, 16) * beatsInBar));
        const auto last = (std::uint16_t) ((beat + 1) * perBeat - sixteenth);
        const auto before = (std::uint16_t) (last - sixteenth);
        const bool leftBusy = std::any_of (groove.begin(), groove.end(), [&] (const Event& e) {
            return (e.tick == before || e.tick == last) && e.limb == Limb::LeftHand;
        });
        if (! leftBusy && cap.count (Piece::Snare))
        {
            groove.erase (
                std::remove_if (groove.begin(), groove.end(),
                                [last] (const Event& e) { return e.tick == last && e.limb == Limb::RightHand; }),
                groove.end());
            const int vel = (int) std::lround (0.6 * loudest (Piece::Snare, 100));
            add (before, Piece::Snare, Limb::LeftHand, vel, 3);
            add (last, tom, Limb::RightHand, vel + 6, 3);
        }
    }

    // Extra kicks: a 16th push right next to a kick, on an empty foot cell.
    if (const float d = dose (a.extraKicks); d > 0.0f && cap.count (Piece::Kick))
    {
        const int vel = (int) std::lround (0.8 * loudest (Piece::Kick, 95));
        int added = 0;
        for (std::uint16_t t = 1; t < ticksPerBar && added < 2; ++t)
        {
            const bool footBusy = std::any_of (groove.begin(), groove.end(), [t] (const Event& e) {
                return e.tick == t && e.limb == Limb::RightFoot;
            });
            const bool nextToKick = strokeAt ((std::uint16_t) (t - 1), Piece::Kick)
                || (t + 1 < ticksPerBar && strokeAt ((std::uint16_t) (t + 1), Piece::Kick));
            if (! footBusy && nextToKick && unitHash (seed, t, 4) < d * 0.5f)
            {
                add (t, Piece::Kick, Limb::RightFoot, vel, basePriority (Piece::Kick));
                ++added;
            }
        }
    }

    // Double kick: a run of kicks on consecutive ticks alternates between the two
    // kick drums (the other foot plays every second stroke). No note is added: the
    // run is the same rhythm, played by two feet. Only a style that lists Kick2 in
    // its reach allows it, and a kit without a 2nd kick maps it back to the kick.
    if (const float d = dose (a.doubleKick); d > 0.0f && cap.count (Piece::Kick2))
    {
        std::vector<std::uint16_t> kickTicks;
        for (const auto& e : groove)
            if (e.piece == Piece::Kick && e.articulation != Articulation::Grace) kickTicks.push_back (e.tick);
        std::sort (kickTicks.begin(), kickTicks.end());
        kickTicks.erase (std::unique (kickTicks.begin(), kickTicks.end()), kickTicks.end());
        for (std::size_t i = 0; i < kickTicks.size();)
        {
            std::size_t j = i;
            while (j + 1 < kickTicks.size() && kickTicks[j + 1] == kickTicks[j] + 1) ++j;
            if (j > i && unitHash (seed, kickTicks[i], 7) < d)
                for (std::size_t k = i + 1; k <= j; k += 2)
                    for (auto& e : groove)
                        if (e.tick == kickTicks[k] && e.piece == Piece::Kick)
                        {
                            e.piece = Piece::Kick2;
                            e.limb = Limb::LeftFoot;
                        }
            i = j + 1;
        }
    }

    // Ride bell: a ride hit on a beat rings the bell (at most two a bar).
    if (const float d = dose (a.rideBell); d > 0.0f && cap.count (Piece::RideBell))
    {
        int bells = 0;
        for (auto& e : groove)
            if (e.piece == Piece::Ride && e.tick % perBeat == 0 && bells < 2 && unitHash (seed, e.tick, 8) < d * 0.6f)
            {
                e.piece = Piece::RideBell;
                e.velocity = (std::uint8_t) std::clamp ((int) e.velocity + 6, 1, 127);
                ++bells;
            }
    }

    // Layers: a tambourine on the off-beats the left hand leaves free.
    if (const float d = dose (a.layers); d > 0.0f && cap.count (Piece::Tambourine))
    {
        const std::uint16_t eighth = std::max<std::uint16_t> (1, (std::uint16_t) (perBeat / 2));
        const int vel = (int) std::lround (0.55 * loudest (Piece::Snare, 100));
        int added = 0;
        for (std::uint16_t t = eighth; t < ticksPerBar && added < 6; t = (std::uint16_t) (t + eighth))
        {
            if (t % perBeat == 0) continue; // the beats themselves belong to the groove
            const bool leftBusy = std::any_of (
                groove.begin(), groove.end(), [t] (const Event& e) { return e.tick == t && e.limb == Limb::LeftHand; });
            if (! leftBusy && unitHash (seed, t, 9) < d * 0.7f)
            {
                add (t, Piece::Tambourine, Limb::LeftHand, vel, 3);
                ++added;
            }
        }
    }

    // Trailing toms: a short descending run after the last backbeat.
    if (const float d = dose (a.trailingToms); d > 0.0f && unitHash (seed, 0, 5) < d * 0.5f)
    {
        std::vector<Piece> toms;
        for (Piece p : { Piece::HighTom, Piece::HighMidTom, Piece::LowMidTom, Piece::LowTom, Piece::FloorTom,
                         Piece::LowFloorTom })
            if (cap.count (p)) toms.push_back (p);
        const auto lastBeat = (std::uint16_t) (ticksPerBar - perBeat);
        if (! toms.empty() && perBeat >= 2)
        {
            const int vel = (int) std::lround (0.85 * loudest (Piece::Snare, 100));
            std::size_t k = 0;
            for (std::uint16_t t = (std::uint16_t) (lastBeat + 1); t < ticksPerBar; ++t, ++k)
            {
                // Spread the run from high to low over the toms the style has.
                const auto pick = std::min (toms.size() - 1, k * toms.size() / (perBeat - 1u));
                // Alternate hands; the run takes priority over the hat it meets.
                add (t, toms[pick], k % 2 == 0 ? Limb::RightHand : Limb::LeftHand, vel, 6);
            }
        }
    }

    for (auto& e : groove)
    {
        const bool kept = std::any_of (before.begin(), before.end(), [&e] (const Event& b) {
            return b.tick == e.tick && b.limb == e.limb && b.piece == e.piece && b.velocity == e.velocity;
        });
        if (! kept) e.origin = NoteOrigin::Accent;
    }
}

/**
 * The hits of one lane in a bar (a style's, or a percussionist's): one motif picked by the bar
 * rng (its variants; above scale 1 the busier ones are favoured: each variant's odds times (its
 * hits / the sparsest variant's hits) ^ (scale - 1)), then each cell played with its weight. An
 * optional cell (0 < w < 1) has its weight scaled by `scale` (more of them above 1, fewer below);
 * a certain cell (w == 1) always plays, an empty one (w == 0) never. Same rng draw per cell, so
 * the rest of the bar's choices stay unchanged.
 * @param lane the lane.
 * @param scale how much more (or less) likely the optional cells are.
 * @param cells (lane cell, bar tick) to play, in order: the lane laid on the bar.
 * @param rng the bar's rng.
 * @param out receives the hits.
 * @param linked when given: a variant of that name, if the lane has one, plays instead of a draw;
 *        when empty, the drawn variant's name is written there (the lanes of one rhythm agree).
 * @param offGrid when given, per lane cell: true between two ticks of a binary grid. A variant
 *        that strikes such a cell, or strikes two cells on one tick, is not drawn (a tigun in
 *        triplets on a 16th grid, a chaugun in 16ths on a triplet grid): moved to the ticks it
 *        would be another rhythm. A swung eighth on a triplet grid plays.
 */
void playLane (const Lane& lane, float scale, const std::vector<std::pair<std::size_t, std::uint16_t>>& cells, Rng& rng,
               std::vector<Event>& out, std::string* linked, const std::vector<bool>* offGrid)
{
    // A variant the grid cannot play: a stroke off a binary grid, or two strokes on one tick
    // (sixteenths on a triplet-eighth grid). Moved to the ticks, it would be another rhythm.
    const auto playable = [offGrid, &cells] (const Lane::Variant& v) {
        if (offGrid == nullptr) return true;
        std::map<std::uint16_t, std::size_t> cellAt; // tick -> the cell struck there
        for (const auto& [cell, tick] : cells)
        {
            if (cell >= v.weights.size() || v.weights[cell] <= 0.0f) continue;
            if (cell < offGrid->size() && (*offGrid)[cell]) return false;
            if (const auto [it, fresh] = cellAt.try_emplace (tick, cell); ! fresh && it->second != cell) return false;
        }
        return true;
    };
    const std::vector<float>* active = &lane.weights;
    const auto same = linked != nullptr && ! linked->empty()
        ? std::find_if (lane.variants.begin(), lane.variants.end(),
                        [&] (const Lane::Variant& v) { return v.name == *linked; })
        : lane.variants.end();
    if (same != lane.variants.end() && playable (*same))
        active = &same->weights;
    else if (! lane.variants.empty())
    {
        auto hits = [] (const std::vector<float>& w) {
            float n = 0.0f;
            for (float x : w) n += std::max (0.0f, x);
            return n;
        };
        float sparsest = 0.0f;
        for (const auto& v : lane.variants)
            if (const float n = hits (v.weights); n > 0.0f && (sparsest == 0.0f || n < sparsest)) sparsest = n;
        auto oddsOf = [&] (const auto& v) {
            const float base = playable (v) ? std::max (0.0f, v.weight) : 0.0f;
            if (scale <= 1.0f || sparsest <= 0.0f) return base;
            return base * std::pow (std::max (hits (v.weights), sparsest) / sparsest, scale - 1.0f);
        };
        float total = 0.0f;
        for (const auto& v : lane.variants) total += oddsOf (v);
        if (total > 0.0f)
        {
            float r = rng.nextFloat() * total;
            for (const auto& v : lane.variants)
            {
                r -= oddsOf (v);
                if (r < 0.0f)
                {
                    active = &v.weights;
                    if (linked != nullptr && linked->empty()) *linked = v.name;
                    break;
                }
            }
        }
    }
    const std::vector<float>& weights = *active;
    for (const auto& [cell, tick] : cells)
    {
        if (cell >= weights.size()) continue;
        const float w = weights[cell] > 0.0f && weights[cell] < 1.0f && scale != 1.0f
            ? std::min (1.0f, weights[cell] * scale)
            : weights[cell];
        if (w <= 0.0f) continue;
        if (lane.bias && cell < lane.bias->size() && (*lane.bias)[cell] == false) continue;
        if (rng.nextFloat() < w)
        {
            const auto [vmin, vmax] = lane.velocity;
            float v = vmax > vmin ? (float) rng.rangeU8 (vmin, vmax) : (float) vmin;
            // velProfile: per-cell multiplier over the bar (empty = flat).
            if (cell < lane.velProfile.size()) v *= lane.velProfile[cell];
            // velJitter: human jitter, up to +-35 velocity at spread 1.
            if (lane.velJitter > 0.0f) v += rng.range (-1.0f, 1.0f) * lane.velJitter * 35.0f;
            Event e;
            e.tick = tick;
            e.limb = lane.limb;
            e.piece = lane.piece;
            e.velocity = (std::uint8_t) std::clamp (v, 1.0f, 127.0f);
            e.articulation = Articulation::Single;
            e.microTimingMs = 0.0f;
            e.priority = basePriority (lane.piece);
            out.push_back (e);
        }
    }
}

/**
 * A percussionist's lane laid on the bar: its steps (stepsPerBeat a quarter) placed by time, the
 * lane repeated from its start when the bar is longer, a step past the bar line dropped, a step
 * between two ticks on the nearest one (see the loop).
 * @param laneSize the lane's cells.
 * @param style the style (its grid and meter).
 * @param stepsPerBeat the lane's steps a quarter.
 * @param offGrid when given: per lane cell, whether it falls between two ticks in this bar.
 * @return (lane cell, bar tick) pairs.
 */
std::vector<std::pair<std::size_t, std::uint16_t>>
percussionCells (std::size_t laneSize, const StyleDef& style, std::uint8_t stepsPerBeat, std::vector<bool>* offGrid)
{
    std::vector<std::pair<std::size_t, std::uint16_t>> cells;
    if (offGrid != nullptr) offGrid->assign (laneSize, false);
    const long ticks = (long) barTicks (style);
    const long num = style.timeSignature.first, den = style.timeSignature.second;
    if (laneSize == 0 || ticks <= 0 || num == 0 || den == 0 || stepsPerBeat == 0) return cells;
    // The bar holds num * 4 / den quarters, so num * 4 * stepsPerBeat / den steps. A step between
    // two ticks (an eighth on a triplet grid) takes the nearest one, a tie the later: the swung
    // note, as a player shuffles it. Two steps on one tick are one stroke (resolvePlayability).
    const long stepsNum = num * 4 * stepsPerBeat;
    // A step between two ticks counts as off the grid only on a binary grid: on a ternary one it
    // is the swung note (above); on a binary one a triplet would play uneven.
    const bool binary = (ticks * den) % (num * 4 * 3) != 0; // ticks a quarter not a multiple of 3
    for (long k = 0; k * den < stepsNum; ++k)
    {
        const long tick = (2 * k * ticks * den + stepsNum) / (2 * stepsNum); // round half up
        if (tick < ticks) cells.emplace_back ((std::size_t) k % laneSize, (std::uint16_t) tick);
        if (offGrid != nullptr && binary && (k * ticks * den) % stepsNum != 0)
            (*offGrid)[(std::size_t) k % laneSize] = true;
    }
    return cells;
}

Bar composeBarCore (const StyleDef& style, const PersonaDef& persona, float power, std::uint64_t seed,
                    float densityScale, const std::string& pattern = {})
{
    Rng rng (seed);
    std::vector<Event> groove;

    // Soundless: a soundless persona produces NO note, whatever the
    // settings. Return an empty bar before any generation.
    if (persona.soundless)
    {
        Bar bar;
        bar.seed = seed;
        return bar;
    }

    // How much this drummer has escalated at this power: it scales the style's
    // optional hits together with a busier section (densityScale), its ghosts
    // and its accents. 1 at or below a full-groove power.
    const float esc = escalation (power, persona.energy);
    const float laneScale = densityScale * esc;

    // 1. Base groove: the style's lanes; a percussionist's own lanes instead (2a). A percussionist
    //    is a player of its own beside the drum set and the percussion
    //    section: it leaves the drums to the drummer. A percussion part the style writes (a mambo's
    //    clave and tumbao) is the style's pattern: the percussionist plays it, in place of its own
    //    lane of the same piece (two clave parts at once would clash). Its certain cells always
    //    play, its optional ones come with Power.
    if (persona.percussionist)
    {
        // A follow lane follows the groove the drummer plays: the style's pattern for this bar.
        StyleDef patterned;
        const std::string drawnFor = pattern.empty() ? drawStylePattern (style, seed) : pattern;
        if (! drawnFor.empty())
        {
            patterned = style;
            for (auto& lane : patterned.lanes)
            {
                const auto own = std::find_if (lane.variants.begin(), lane.variants.end(),
                                               [&] (const Lane::Variant& v) { return v.name == drawnFor; });
                if (own != lane.variants.end()) lane.weights = own->weights;
                lane.variants.clear();
            }
        }
        const StyleDef& played = drawnFor.empty() ? style : patterned;
        // Two shakers or two bells at once clash like two claves: one part per role.
        const auto role = [] (Piece p) {
            return p == Piece::Cabasa ? Piece::Maracas : p == Piece::Agogo ? Piece::Cowbell : p;
        };
        std::set<Piece> written, roles;
        for (const auto& lane : style.lanes)
            if (isPercussionistPiece (lane.piece) && lane.piece != Piece::Sticks)
            {
                written.insert (lane.piece);
                roles.insert (role (lane.piece));
            }
        std::vector<Lane> own;
        for (const auto& lane : percussionLanesFor (persona, style))
            if (! roles.count (role (lane.piece))) own.push_back (lane);
        groove = percussionHits (own, persona, played, power, densityScale, rng);
        const float scale = percussionScale (persona, power, densityScale);
        for (const auto& lane : played.lanes)
            if (written.count (lane.piece)) playLane (lane, scale, identityCells (lane.weights.size()), rng, groove);
    }
    else
    {
        // The style's pattern for this bar: the part's, else one drawn by weight. Its lanes play
        // their variant of that name together; a lane with none plays its own weights.
        // shortcut: drawn by weight alone (a lane's own variants lean busier with Power); weigh
        // the patterns by how busy they are if a style's patterns need Power to choose them.
        std::string drawn = pattern.empty() ? drawStylePattern (style, seed) : pattern;
        for (const auto& lane : style.lanes)
        {
            std::vector<std::pair<std::size_t, std::uint16_t>> cells;
            cells.reserve (lane.weights.size());
            for (std::size_t tick = 0; tick < lane.weights.size(); ++tick)
                cells.emplace_back (tick, (std::uint16_t) tick);
            // Above 1 only: a sparser section thins later (2b); it never scales a style weight down.
            if (style.patterns.empty())
            {
                playLane (lane, std::max (1.0f, laneScale), cells, rng, groove);
                continue;
            }
            Lane laid = lane;
            const auto own = std::find_if (lane.variants.begin(), lane.variants.end(),
                                           [&] (const Lane::Variant& v) { return v.name == drawn; });
            if (own != lane.variants.end()) laid.weights = own->weights;
            laid.variants.clear();
            playLane (laid, std::max (1.0f, laneScale), cells, rng, groove);
        }
    }

    // 2. Apply persona elements in order (only enabled ones).
    float timingStd = 0.0f;
    std::map<Piece, float> pocket;
    std::array<float, 3> strengthFactors{ 1.0f, 1.0f, 1.0f }; // FeelElement::strengthFactors
    // The bar's real grid (meter-aware) and beat count, for every element that
    // places notes by position (roll, ghosts): never a tick past the bar.
    const std::uint16_t ticksPerBar = barTicks (style);
    const std::uint8_t beats = std::max<std::uint8_t> (style.timeSignature.first, 1);
    // Routing elements may only move a hit onto a voice the drummer may play
    // here (the style's, plus the crash and hat foot every kit has); a route
    // to an absent voice would be deleted by the capacity gate below. A percussionist
    // also has its own hand percussion (playerCapacity).
    const auto cap = playerCapacity (style, persona);
    for (const auto& el : persona.personality)
    {
        if (! el.enabled) continue;
        applyElement (el.element, power, groove, timingStd, pocket, strengthFactors, rng, ticksPerBar, beats, cap, esc,
                      style);
    }
    // 2a. Accents last, so they decorate the groove the other habits shaped.
    for (const auto& el : persona.personality)
        if (el.enabled)
            if (const auto* acc = std::get_if<AccentElement> (&el.element))
                applyAccents (*acc, groove, power, esc, seed, ticksPerBar, beats, cap);
    // 2a''. Accentuation: the time-keeping hand marks the beat -- the eighths between the beats
    //       softer, the sixteenths softer still (a drummer's own contour over any style's).
    for (const auto& el : persona.personality)
        if (el.enabled)
            if (const auto* fe = std::get_if<FeelElement> (&el.element); fe && fe->accentuation > 0.0f)
            {
                const std::uint16_t perBeat = perBeatOf (ticksPerBar, beats);
                for (auto& e : groove)
                {
                    const bool hand = isTimeCymbal (e.piece);
                    const auto in = e.tick % perBeat;
                    if (! hand || in == 0) continue;
                    const bool eighth = perBeat % 2 == 0 && in == perBeat / 2;
                    const float k = 1.0f - fe->accentuation * (eighth ? 0.3f : 0.5f);
                    e.velocity = (std::uint8_t) std::clamp ((int) std::lround (e.velocity * k), 1, 127);
                }
            }
    // 2a'. Linear playing, after everything that adds a cymbal stroke: the hat
    //      or ride steps aside where the kick or the snare strikes.
    for (const auto& el : persona.personality)
        if (el.enabled)
            if (const auto* lin = std::get_if<LinearElement> (&el.element))
            {
                std::set<std::uint16_t> drums;
                for (const auto& e : groove)
                    if (e.articulation != Articulation::Grace
                        && (e.piece == Piece::Kick || e.piece == Piece::Kick2 || e.piece == Piece::Snare
                            || e.piece == Piece::SnareRimshot || e.piece == Piece::SideStick))
                        drums.insert (e.tick);
                groove.erase (std::remove_if (groove.begin(), groove.end(),
                                              [&] (const Event& e) {
                                                  return isTimeCymbal (e.piece) && drums.count (e.tick)
                                                      && unitHash (seed, e.tick, 13) < lin->amount;
                                              }),
                              groove.end());
            }

    // 2a''. Cross rhythm, after the linear pass (a cross stroke never steps aside): the time hand
    //       plays even strokes against the beat, on the cymbal it was keeping time on.
    for (const auto& el : persona.personality)
        if (el.enabled)
            if (const auto* cr = std::get_if<CrossElement> (&el.element); cr != nullptr && ticksPerBar > 0)
            {
                const auto isTime = [] (const Event& e) {
                    return e.articulation != Articulation::Grace && isTimeCymbal (e.piece);
                };
                std::map<Piece, int> uses;
                int loudest = 0;
                for (const auto& e : groove)
                    if (isTime (e))
                    {
                        ++uses[e.piece];
                        loudest = std::max (loudest, (int) e.velocity);
                    }
                if (uses.empty()) continue; // no time hand to cross
                const Piece hand = std::max_element (uses.begin(), uses.end(), [] (const auto& a, const auto& b) {
                                       return a.second < b.second;
                                   })->first;
                groove.erase (std::remove_if (groove.begin(), groove.end(), isTime), groove.end());
                // Even strokes when the bar divides; else a three-cell figure from the bar line.
                const std::uint16_t step =
                    ticksPerBar % cr->strokes == 0 ? (std::uint16_t) (ticksPerBar / cr->strokes) : std::uint16_t{ 3 };
                for (std::uint16_t t = 0; t < ticksPerBar; t = (std::uint16_t) (t + step))
                {
                    Event e;
                    e.tick = t;
                    e.piece = hand;
                    e.limb = Limb::RightHand;
                    const float level = t == 0 ? 1.0f : 0.78f + 0.08f * unitHash (seed, t, 29);
                    e.velocity = (std::uint8_t) std::clamp ((int) std::lround (loudest * level), 1, 127);
                    e.priority = 8; // the cross wins its limb's cell
                    groove.push_back (e);
                }
            }

    // 2a'''. Pulses have the last word on the groove: a piece added, skipped or kept alone at
    //        places the host meter defines (after the accents and the linear pass, so nothing
    //        puts back what a pulse took out).
    for (const auto& el : persona.personality)
        if (el.enabled)
            if (const auto* pu = std::get_if<PulseElement> (&el.element))
            {
                const auto at = pulseTicks (style, ticksPerBar, pu->where);
                if (pu->mode == PulseElement::Mode::Add)
                {
                    if (! cap.count (pu->piece)) continue;
                    for (const auto t : at)
                    {
                        const bool there = std::any_of (groove.begin(), groove.end(), [&] (const Event& e) {
                            return e.piece == pu->piece && e.tick == t;
                        });
                        if (there) continue;
                        Event e;
                        e.tick = t;
                        e.piece = pu->piece;
                        e.limb = limbDefault (pu->piece);
                        e.velocity = (std::uint8_t) std::clamp ((int) std::lround (127.0f * pu->velocity), 1, 127);
                        e.priority = 9; // the pulse wins its limb's cell
                        groove.push_back (e);
                    }
                }
                else
                {
                    const bool keep = pu->mode == PulseElement::Mode::Keep;
                    groove.erase (std::remove_if (groove.begin(), groove.end(),
                                                  [&] (const Event& e) {
                                                      return at.count (e.tick) > 0
                                                          && (keep ? e.piece != pu->piece : e.piece == pu->piece);
                                                  }),
                                  groove.end());
                }
            }

    // 2b. Section density thinning (densityScale < 1.0): keep the N highest-
    //     priority (louder/structural) hits.
    if (densityScale < 1.0f && ! groove.empty())
    {
        const std::size_t keep = std::max<std::size_t> (
            1, static_cast<std::size_t> (std::round (static_cast<float> (groove.size()) * densityScale)));
        if (keep < groove.size())
        {
            std::sort (groove.begin(), groove.end(), [] (const Event& a, const Event& b) {
                if (a.priority != b.priority) return a.priority > b.priority;
                if (a.velocity != b.velocity) return a.velocity > b.velocity;
                return a.tick < b.tick;
            });
            groove.resize (keep);
            std::sort (groove.begin(), groove.end(), [] (const Event& a, const Event& b) { return a.tick < b.tick; });
        }
    }

    // 3. Power scaling of velocities.
    for (auto& ev : groove)
    {
        const float scaled = std::round (static_cast<float> (ev.velocity) * (0.5f + 0.5f * power));
        ev.velocity = static_cast<std::uint8_t> (std::clamp (scaled, 1.0f, 127.0f));
    }

    // 4. Feel: 1/f micro-timing + pocket, applied last (it touches timing).
    if (timingStd > 0.0f || ! pocket.empty())
    {
        auto series = microTimingSeries (groove.size(), timingStd, 0.0f, rng);
        const auto ticksPerBeat = static_cast<std::uint16_t> (ticksPerBar % beats == 0 ? ticksPerBar / beats : 0);
        for (std::size_t i = 0; i < groove.size(); ++i)
        {
            auto it = pocket.find (groove[i].piece);
            const float pk = it == pocket.end() ? 0.0f : it->second;
            // The pocket reaches further on the off-beats.
            const auto w = static_cast<std::size_t> (beatStrength (groove[i].tick, ticksPerBeat));
            groove[i].microTimingMs += series[i] + pk * strengthFactors[w];
        }
    }

    // 5. Playability resolver: at most one strike per limb per tick.
    resolvePlayability (groove);

    // 6. Capacity filter: drop any event whose piece is outside what the
    //    drummer may voice here (gestureCapacity: the style's lanes, fills and
    //    reach, plus the crash and hat foot every kit has, minus its avoid).
    //    The single musical-sense gate at generation time -- a persona element
    //    or a per-part override can never force a genre voice the style lacks.
    {
        // Same gate for the bar line: a drummer's pattern authored on a 4/4
        // 16th grid (a TomPattern step at tick 14) must not play in a 12-tick
        // shuffle bar -- playback would drop it, a .mid would push it into
        // the next bar.
        groove.erase (
            std::remove_if (groove.begin(), groove.end(),
                            [&] (const Event& e) { return cap.find (e.piece) == cap.end() || e.tick >= ticksPerBar; }),
            groove.end());
    }

    Bar bar;
    bar.groove = std::move (groove);
    bar.seed = seed;
    return bar;
}
} // namespace

Bar composeBar (const StyleDef& style, const PersonaDef& persona, float power, std::uint64_t seed)
{ return composeBarInSection (style, persona, power, seed); }

Bar composeBarInSection (const StyleDef& style, const PersonaDef& persona, float power, std::uint64_t seed,
                         const std::string& pattern)
{
    const float moodPower = std::clamp (power + persona.moodPowerBias, 0.0f, 1.0f);
    return composeBarCore (style, persona, moodPower, seed, persona.moodDensity, pattern);
}

bool styleSupportsMeter (const StyleDef& style, std::uint8_t num, std::uint8_t den) noexcept
{
    if (style.timeSignature.first == num && style.timeSignature.second == den) return true;
    for (const auto& ts : style.supportedTimeSignatures)
        if (ts.first == num && ts.second == den) return true;
    return false;
}

std::uint16_t playbackSubdivision (const StyleDef& style, std::uint8_t num, std::uint8_t den) noexcept
{ return playbackSubdivision (style.subdivision, num, den); }

std::uint16_t playbackSubdivision (std::uint16_t subdivision, std::uint8_t num, std::uint8_t den) noexcept
{
    if (num == 0 || den == 0 || subdivision == 0) return 0;
    // den is a power of two (<= 64): some multiple up to x64 always divides.
    for (std::uint32_t k = 1; k <= 64; k *= 2)
    {
        const std::uint32_t sub = subdivision * k;
        if (sub > 65535) return 0;
        // Whole ticks per beat too (a 12 style in 6/8: 24, 3 ticks per eighth),
        // so a style fitted to the meter lays every pulse on the grid.
        if (sub % den == 0) return (std::uint16_t) sub;
    }
    return 0;
}

Bar composeNeutralBar (const StyleDef& style, float power, std::uint64_t seed, std::uint8_t num, std::uint8_t den,
                       const std::vector<std::uint8_t>* grouping)
{
    Bar bar;
    // The host never tells us how an odd bar is grouped: the style's grouping
    // when it fits this bar, else the common default (5 = 2+3, 7 = 2+2+3), so
    // a 4/4 style in 7/8 -- or a 7/8 style in 4/4 -- still plays a sober valid
    // groove: never silence (AGENTS.md, v1 meter decision).
    const auto groups = groupingFor (num, grouping);
    // On playback's grid, which is exact for every meter (a 12 style in 7/8: 24).
    const auto grid = barGrid (num, den, playbackSubdivision (style, num, den), groups ? &*groups : nullptr);
    if (! grid || grid->accents.empty()) return bar; // an invalid meter only

    // The sober voices, from the style's own vocabulary: an absent hat, snare
    // or kick plays on its stand-in, never outside the style.
    const auto cap = styleCapacity (style);
    const auto kick = substitutePiece (Piece::Kick, cap);
    const auto snare = substitutePiece (Piece::Snare, cap);
    const auto hat = substitutePiece (Piece::ClosedHat, cap);

    Rng rng (seed ^ 0x6E07A17ULL);
    const float vel = 60.0f + 50.0f * std::clamp (power, 0.0f, 1.0f);
    const auto& acc = grid->accents;
    for (std::size_t i = 0; i < acc.size(); ++i)
    {
        const std::uint16_t t = acc[i];
        // Kick on the first strong tick of each group; snare on the 2nd accent.
        const bool isDownbeat = (i == 0);
        const bool isBackbeat = (i == 1 && acc.size() >= 2);
        auto push = [&] (Piece pc, float v) {
            Event e;
            e.tick = t;
            e.limb = limbDefault (pc);
            e.piece = pc;
            e.velocity = (std::uint8_t) std::clamp (v + rng.range (-4.0f, 4.0f), 1.0f, 127.0f);
            e.articulation = Articulation::Single;
            e.microTimingMs = 0.0f;
            e.priority = basePriority (pc);
            bar.groove.push_back (e);
        };
        if (hat) push (*hat, vel * 0.7f); // a light hat on every accent
        if (isDownbeat && kick) push (*kick, vel);
        if (isBackbeat && snare && snare != hat) push (*snare, vel);
    }
    // Stand-ins can share a hand (hat and snare both on toms): the same gate as
    // every composed bar -- one stroke per limb per tick.
    resolvePlayability (bar.groove);
    return bar;
}

} // namespace dp
