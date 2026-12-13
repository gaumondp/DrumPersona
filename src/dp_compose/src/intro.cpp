// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/intro.hpp"
#include "dp_compose/compose.hpp" // basePriority
#include "dp_compose/grid.hpp"
#include "dp_compose/meter_fit.hpp" // meterGrouping
#include "dp_compose/playability.hpp" // kFlamLeadMs

#include <algorithm>
#include <cmath>

namespace dp
{

std::optional<CountInPulses> countInPulses (std::uint8_t num, std::uint8_t den, std::uint16_t subdivision,
                                            const std::vector<std::uint8_t>* grouping)
{
    const auto groups = groupingFor (num, grouping); // the style's, if it fits this bar
    const auto grid = barGrid (num, den, subdivision, groups ? &*groups : nullptr);
    if (! grid || grid->ticksPerBeat == 0) return std::nullopt;

    CountInPulses p;
    p.ticksPerBar = grid->ticksPerBar;
    if (den >= 8)
    {
        // One click per group the drummer plays (6/8 = "1 . . 2 . .", 7/8 = 2+2+3).
        std::uint16_t t = 0;
        for (const auto g : meterGrouping (num, den, grouping))
        {
            p.ticks.push_back (t);
            t = (std::uint16_t) (t + g * grid->ticksPerBeat);
        }
    }
    else
        for (std::uint16_t t = 0; t < grid->ticksPerBar; t += grid->ticksPerBeat) p.ticks.push_back (t);
    return p;
}

std::vector<Event> countInEvents (const CountInPulses& pulses, CountIn kind, float power)
{
    std::vector<Event> out;
    if (kind == CountIn::None) return out;
    const Piece piece = kind == CountIn::Sticks ? Piece::Sticks : Piece::ClosedHat;
    // A steady count: the same level on every pulse.
    const auto vel = (std::uint8_t) std::clamp (70.0f + 25.0f * std::clamp (power, 0.0f, 1.0f), 1.0f, 127.0f);
    for (const auto t : pulses.ticks)
    {
        Event e;
        e.tick = t;
        e.limb = Limb::RightHand;
        e.piece = piece;
        e.velocity = vel;
        e.articulation = Articulation::Single;
        e.microTimingMs = 0.0f;
        e.priority = basePriority (piece);
        out.push_back (e);
    }
    return out;
}

void addRollPickup (std::vector<Event>& events, std::uint16_t fromTick, std::uint16_t toTick, Piece piece, float power)
{
    if (toTick <= fromTick) return;
    // The hands are busy rolling: their strokes in the window go (feet stay).
    events.erase (std::remove_if (events.begin(), events.end(),
                                  [&] (const Event& e) {
                                      return e.tick >= fromTick && e.tick < toTick
                                          && (e.limb == Limb::LeftHand || e.limb == Limb::RightHand);
                                  }),
                  events.end());
    const int n = toTick - fromTick;
    const float peak = 70.0f + 50.0f * std::clamp (power, 0.0f, 1.0f);
    for (int i = 0; i < n; ++i)
    {
        const float k = n > 1 ? (float) i / (float) (n - 1) : 1.0f;
        Event e;
        e.tick = (std::uint16_t) (fromTick + i);
        e.limb = (i % 2 == 0) ? Limb::RightHand : Limb::LeftHand;
        e.piece = piece;
        e.velocity = (std::uint8_t) std::clamp (45.0f + (peak - 45.0f) * k, 1.0f, 127.0f);
        e.articulation = Articulation::Roll;
        e.microTimingMs = 0.0f;
        e.priority = 8; // like a snare stroke: the roll wins a clash
        events.push_back (e);
    }
    std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.tick < b.tick; });
}

IntroPickup introPickupFor (IntroPickup chosen, float simplify, float fillDensity) noexcept
{
    const auto rankOf = [] (IntroPickup p) {
        switch (p)
        {
            case IntroPickup::Roll:
            case IntroPickup::Toms:    return 3;
            case IntroPickup::Flam:
            case IntroPickup::OpenHat: return 2;
            case IntroPickup::Hit:     return 1;
            case IntroPickup::None:    return 0;
        }
        return 0;
    };
    const int bySimplify = simplify < 0.25f ? 3 : simplify < 0.5f ? 2 : simplify < 0.85f ? 1 : 0;
    const int byFills = (int) std::floor (3.0f * std::clamp (fillDensity / 0.6f, 0.0f, 1.0f) + 0.001f);
    const int allowed = std::min (bySimplify, byFills);
    while (rankOf (chosen) > allowed)
        chosen = chosen == IntroPickup::Roll ? IntroPickup::Flam
            : chosen == IntroPickup::Toms    ? IntroPickup::OpenHat
            : rankOf (chosen) == 2           ? IntroPickup::Hit
                                             : IntroPickup::None;
    return chosen;
}

void addPickup (std::vector<Event>& events, IntroPickup pickup, std::uint16_t fromTick, std::uint16_t toTick,
                const std::set<Piece>& capacity, float power)
{
    if (pickup == IntroPickup::None || toTick <= fromTick) return;
    const auto snare = substitutePiece (Piece::Snare, capacity);
    std::vector<Piece> toms;
    for (const Piece t :
         { Piece::HighTom, Piece::HighMidTom, Piece::LowMidTom, Piece::LowTom, Piece::FloorTom, Piece::LowFloorTom })
        if (capacity.count (t)) toms.push_back (t);
    if (pickup == IntroPickup::Toms && toms.empty()) pickup = IntroPickup::Roll;
    if (pickup == IntroPickup::OpenHat && ! capacity.count (Piece::OpenHat)) pickup = IntroPickup::Hit;
    if (! snare && (pickup == IntroPickup::Roll || pickup == IntroPickup::Hit || pickup == IntroPickup::Flam)) return;
    if (pickup == IntroPickup::Roll)
    {
        addRollPickup (events, fromTick, toTick, *snare, power);
        return;
    }
    // The hands leave the groove for the gesture (the feet stay); a hi-hat opening only takes the
    // last eighth's stroke.
    const std::uint16_t eighth = (std::uint16_t) std::max (1, (toTick - fromTick) / 2);
    const std::uint16_t clearFrom = pickup == IntroPickup::OpenHat ? (std::uint16_t) (toTick - eighth) : fromTick;
    events.erase (std::remove_if (events.begin(), events.end(),
                                  [&] (const Event& e) {
                                      return e.tick >= clearFrom && e.tick < toTick
                                          && (e.limb == Limb::LeftHand || e.limb == Limb::RightHand);
                                  }),
                  events.end());
    const auto vel = (std::uint8_t) std::clamp (70.0f + 50.0f * std::clamp (power, 0.0f, 1.0f), 1.0f, 127.0f);
    const auto stroke = [&] (std::uint16_t tick, Piece piece, Limb limb, std::uint8_t v, Articulation a) {
        Event e;
        e.tick = tick;
        e.limb = limb;
        e.piece = piece;
        e.velocity = v;
        e.articulation = a;
        e.priority = 8;
        if (a == Articulation::Grace) e.microTimingMs = -kFlamLeadMs;
        events.push_back (e);
    };
    switch (pickup)
    {
        case IntroPickup::Hit: stroke (fromTick, *snare, Limb::LeftHand, vel, Articulation::Single); break;
        case IntroPickup::Flam:
            stroke (fromTick, *snare, Limb::LeftHand, vel, Articulation::Single);
            stroke (fromTick, *snare, Limb::RightHand, (std::uint8_t) std::max (1, vel - 35), Articulation::Grace);
            break;
        case IntroPickup::Toms: {
            // One stroke a tick, hand to hand, high to low, louder as it goes.
            const int n = toTick - fromTick;
            for (int i = 0; i < n; ++i)
            {
                const auto tom = toms[(std::size_t) (i * (int) toms.size() / n)];
                const auto v =
                    (std::uint8_t) std::clamp ((float) vel - 15.0f * (float) (n - 1 - i) / (float) n, 1.0f, 127.0f);
                stroke ((std::uint16_t) (fromTick + i), tom, i % 2 == 0 ? Limb::RightHand : Limb::LeftHand, v,
                        Articulation::Single);
            }
            break;
        }
        case IntroPickup::OpenHat:
            stroke ((std::uint16_t) (toTick - eighth), Piece::OpenHat, Limb::RightHand, vel, Articulation::Single);
            break;
        case IntroPickup::None:
        case IntroPickup::Roll: break;
    }
    std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.tick < b.tick; });
}

Ending endingFor (Ending chosen, float simplify, float fillDensity) noexcept
{
    if (chosen == Ending::Fade) return chosen;
    if (simplify >= 0.9f) return Ending::Hit;
    if (chosen == Ending::Big && (simplify >= 0.5f || fillDensity < 0.6f)) return Ending::Crash;
    return chosen;
}

void applyRideBody (std::vector<Event>& events, const std::set<Piece>& capacity)
{
    const bool hasRide = capacity.count (Piece::Ride) != 0;
    events.erase (std::remove_if (events.begin(), events.end(),
                                  [] (const Event& e) {
                                      return e.piece == Piece::Snare || e.piece == Piece::SnareRimshot
                                          || e.piece == Piece::SideStick;
                                  }),
                  events.end());
    if (! hasRide) return;
    for (auto& e : events)
        if (e.piece == Piece::ClosedHat || e.piece == Piece::HalfOpenHat || e.piece == Piece::OpenHat)
            e.piece = Piece::Ride;
}

} // namespace dp
