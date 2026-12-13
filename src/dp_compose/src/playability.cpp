// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/playability.hpp"

#include "dp_compose/grid.hpp"

#include <algorithm>
#include <cstdlib>

namespace dp
{

namespace
{
bool isGrace (const Event& e) noexcept { return e.articulation == Articulation::Grace; }
bool isFoot (Limb l) noexcept { return l == Limb::LeftFoot || l == Limb::RightFoot; }
float minGapOf (Limb l) noexcept { return isFoot (l) ? kMinFootGapMs : kMinHandGapMs; }
} // namespace

void resolvePlayability (std::vector<Event>& events)
{
    // 1. One strike per limb per tick, and one strike per drum per tick (two
    //    hands on one drum are one MIDI note): keep highest priority, drop the
    //    rest. Grace notes are not strokes: they take no part in the clash here.
    std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        return a.priority > b.priority;
    });
    std::vector<Event> kept;
    kept.reserve (events.size());
    for (const auto& ev : events)
    {
        if (isGrace (ev))
        {
            kept.push_back (ev);
            continue;
        }
        const bool clash = std::any_of (kept.begin(), kept.end(), [&] (const Event& k) {
            return ! isGrace (k) && k.tick == ev.tick && (sameLimb (k, ev) || k.piece == ev.piece);
        });
        if (! clash) kept.push_back (ev);
    }

    // 2. Co-tick strokes on different limbs: spread micro-timing >= 1ms apart.
    std::stable_sort (kept.begin(), kept.end(), [] (const Event& a, const Event& b) { return a.tick < b.tick; });
    std::size_t i = 0;
    while (i < kept.size())
    {
        const std::uint16_t tick = kept[i].tick;
        std::size_t j = i;
        float offset = 0.0f;
        while (j < kept.size() && kept[j].tick == tick)
        {
            if (! isGrace (kept[j]))
            {
                kept[j].microTimingMs += offset;
                offset += kMinSeparationMs;
            }
            ++j;
        }
        i = j;
    }

    events = std::move (kept);
    anchorGraceNotes (events); // follow the main stroke's (possibly shifted) timing
}

void anchorGraceNotes (std::vector<Event>& events)
{
    auto mainOf = [&events] (const Event& g) -> const Event* {
        for (const auto& m : events)
            if (! isGrace (m) && m.tick == g.tick && m.piece == g.piece && m.limb == g.limb) return &m;
        return nullptr;
    };
    // Mark first, then erase: mainOf scans `events`, so it must not run while
    // remove_if is moving elements.
    std::vector<bool> orphan (events.size(), false);
    for (std::size_t k = 0; k < events.size(); ++k)
        if (isGrace (events[k]))
        {
            if (const Event* m = mainOf (events[k]))
            {
                events[k].microTimingMs = m->microTimingMs - kFlamLeadMs;
                // Velocity jitter must not make the grace as loud as its stroke.
                if (events[k].velocity >= m->velocity)
                    events[k].velocity = (std::uint8_t) std::max (1, (int) m->velocity - 1);
            }
            else
                orphan[k] = true;
        }
    std::size_t w = 0;
    for (std::size_t k = 0; k < events.size(); ++k)
        if (! orphan[k]) events[w++] = events[k];
    events.resize (w);
}

void limitToTempo (std::vector<Event>& events, float msPerTick, std::uint16_t ticksPerBeat,
                   const std::vector<Event>* nextBar, std::uint16_t ticksPerBar)
{
    if (msPerTick <= 0.0f) return;
    const auto single = [] (const Event& e) {
        return e.articulation == Articulation::Single || e.articulation == Articulation::Brush
            || e.articulation == Articulation::Flam;
    };
    struct Kept
    {
        int tick; // the next bar's downbeat sits at ticksPerBar
        const Event* e;
    };
    std::vector<Kept> kept;
    // The next bar's downbeat outranks this bar's last strokes: it is kept first.
    if (nextBar != nullptr && ticksPerBar > 0)
        for (const auto& e : *nextBar)
            if (e.tick == 0 && single (e)) kept.push_back ({ (int) ticksPerBar, &e });
    // Single strokes, most important first: the tick's weight, then priority, then velocity.
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < events.size(); ++i)
        if (single (events[i])) order.push_back (i);
    std::stable_sort (order.begin(), order.end(), [&] (std::size_t a, std::size_t b) {
        const auto& x = events[a];
        const auto& y = events[b];
        const auto wx = beatStrength (x.tick, ticksPerBeat), wy = beatStrength (y.tick, ticksPerBeat);
        if (wx != wy) return wx < wy;
        if (x.priority != y.priority) return x.priority > y.priority;
        return x.velocity > y.velocity;
    });
    std::vector<bool> drop (events.size(), false);
    for (const auto i : order)
    {
        const auto& e = events[i];
        const float need = isFoot (e.limb) ? kSustainFootMs : kSustainHandMs;
        const bool tooClose = std::any_of (kept.begin(), kept.end(), [&] (const Kept& k) {
            return sameLimb (*k.e, e) && (float) std::abs (k.tick - (int) e.tick) * msPerTick < need;
        });
        if (tooClose)
            drop[i] = true;
        else
            kept.push_back ({ (int) e.tick, &e });
    }
    std::size_t w = 0;
    for (std::size_t i = 0; i < events.size(); ++i)
        if (! drop[i]) events[w++] = events[i];
    events.resize (w);
    anchorGraceNotes (events); // a dropped flam takes its grace with it
}

void keepHumanGaps (std::vector<Event>& events, float msPerTick, std::uint16_t ticksPerBeat,
                    const std::vector<Event>* nextBar, std::uint16_t ticksPerBar)
{
    if (msPerTick <= 0.0f) return;
    const auto single = [] (const Event& e) {
        return e.articulation == Articulation::Single || e.articulation == Articulation::Brush
            || e.articulation == Articulation::Flam;
    };
    const auto at = [msPerTick] (const Event& e) {
        return (float) e.tick * msPerTick + e.microTimingMs;
    };
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < events.size(); ++i)
        if (single (events[i])) order.push_back (i);
    // Most important first: the tick's weight, then priority, then velocity (as limitToTempo).
    std::stable_sort (order.begin(), order.end(), [&] (std::size_t a, std::size_t b) {
        const auto& x = events[a];
        const auto& y = events[b];
        const auto wx = beatStrength (x.tick, ticksPerBeat), wy = beatStrength (y.tick, ticksPerBeat);
        if (wx != wy) return wx < wy;
        if (x.priority != y.priority) return x.priority > y.priority;
        return x.velocity > y.velocity;
    });
    std::vector<std::size_t> kept;
    std::vector<bool> drop (events.size(), false);
    for (const auto i : order)
    {
        const auto& e = events[i];
        const bool tooClose = std::any_of (kept.begin(), kept.end(), [&] (std::size_t k) {
            return sameLimb (events[k], e)
                && std::abs (at (events[k]) - at (e)) < minGapOf (e.limb) + 1.0f; // a margin: the check rounds
        });
        // Across the bar line: the next bar's strokes are already played (they win).
        const bool beforeNext = nextBar != nullptr && ticksPerBar > 0
            && std::any_of (nextBar->begin(), nextBar->end(), [&] (const Event& n) {
                                    return single (n) && sameLimb (n, e)
                                        && (float) ticksPerBar * msPerTick + at (n) - at (e) < minGapOf (e.limb) + 1.0f;
                                });
        if (tooClose || beforeNext)
            drop[i] = true;
        else
            kept.push_back (i);
    }
    std::size_t w = 0;
    for (std::size_t i = 0; i < events.size(); ++i)
        if (! drop[i]) events[w++] = events[i];
    events.resize (w);
    anchorGraceNotes (events);
}

void limitLimbJitter (std::vector<Event>& events, const std::vector<Event>* previousBar,
                      std::uint16_t previousTicksPerBar, float msPerTick)
{
    struct Stroke
    {
        int tick; // the previous bar's strokes sit at negative ticks
        float micro;
        Event ev;   // its limb and piece (sameLimb)
        Event* own; // nullptr = a previous-bar stroke: a reference, never moved
    };
    std::vector<Stroke> strokes;
    strokes.reserve (events.size() + (previousBar ? previousBar->size() : 0));
    if (previousBar != nullptr && previousTicksPerBar > 0)
        for (const auto& e : *previousBar)
            if (! isGrace (e))
                strokes.push_back ({ (int) e.tick - (int) previousTicksPerBar, e.microTimingMs, e, nullptr });
    for (auto& e : events)
        if (! isGrace (e)) strokes.push_back ({ (int) e.tick, e.microTimingMs, e, &e });
    std::stable_sort (strokes.begin(), strokes.end(),
                      [] (const Stroke& a, const Stroke& b) { return a.tick < b.tick; });
    for (std::size_t j = 0; j < strokes.size(); ++j)
    {
        if (strokes[j].own == nullptr) continue;
        for (std::size_t i = j; i-- > 0;)
            if (sameLimb (strokes[i].ev, strokes[j].ev) && strokes[i].tick < strokes[j].tick)
            {
                const auto dt = static_cast<float> (strokes[j].tick - strokes[i].tick);
                float squeeze = kMaxLimbSqueezeMsPerTick * dt;
                if (msPerTick > 0.0f) // the tempo is known: never under human speed either
                    // (0.5 ms of margin: the limit holds after float rounding too)
                    squeeze =
                        std::min (squeeze, std::max (0.0f, dt * msPerTick - minGapOf (strokes[j].ev.limb) - 0.5f));
                const float floor = strokes[i].micro - squeeze;
                strokes[j].micro = std::max (strokes[j].micro, floor);
                strokes[j].own->microTimingMs = strokes[j].micro;
                break; // the limb's previous stroke only
            }
    }
    anchorGraceNotes (events);
}

std::size_t maxSimultaneous (const std::vector<Event>& events)
{
    std::vector<const Event*> sorted;
    sorted.reserve (events.size());
    for (const auto& e : events)
        if (! isGrace (e)) sorted.push_back (&e); // a grace is part of its stroke
    std::sort (sorted.begin(), sorted.end(), [] (const Event* a, const Event* b) { return a->tick < b->tick; });
    std::size_t max = 0, i = 0;
    while (i < sorted.size())
    {
        const std::uint16_t tick = sorted[i]->tick;
        std::size_t j = i;
        while (j < sorted.size() && sorted[j]->tick == tick) ++j;
        max = std::max (max, j - i);
        i = j;
    }
    return max;
}

} // namespace dp
