// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/simplify.hpp"

#include <algorithm>

namespace dp
{
namespace
{
constexpr int kEssential = 0; // never taken away

/**
 * Where a tick sits: 0 on a pulse, 1 on another eighth, 2 elsewhere.
 * @param tick the tick.
 * @param pulses the bar's pulses (ascending ticks).
 * @param eighth ticks of an eighth (0: none of the ticks off a pulse is an eighth).
 * @return the level.
 */
int placeOf (std::uint16_t tick, const std::vector<std::uint16_t>& pulses, std::uint16_t eighth) noexcept
{
    if (std::binary_search (pulses.begin(), pulses.end(), tick) || (pulses.empty() && tick == 0)) return 0;
    if (eighth > 0 && tick % eighth == 0) return 1;
    return 2;
}

bool isSnare (Piece p) noexcept
{ return p == Piece::Snare || p == Piece::Snare2 || p == Piece::SnareRimshot || p == Piece::SideStick; }

bool isTimekeeper (Piece p) noexcept
{ return p == Piece::ClosedHat || p == Piece::HalfOpenHat || p == Piece::Ride || p == Piece::Ride2; }

/**
 * How dispensable a note is: 0 essential, then 1 (goes last) .. 3 (goes first).
 * @param e the note.
 * @param place its place in the bar (placeOf).
 * @param ghostBelow a snare softer than this is a ghost.
 * @param percussionist a percussion bar.
 * @return the band.
 */
int bandOf (const Event& e, int place, int ghostBelow, bool percussionist) noexcept
{
    if (percussionist) return place == 0 ? kEssential : place; // its pieces are the pulse
    if (e.piece == Piece::Kick || e.piece == Piece::Kick2)
        return e.tick == 0 && e.piece == Piece::Kick ? kEssential : place == 0 ? 1 : 2;
    if (isSnare (e.piece))
    {
        if (e.velocity < ghostBelow) return 3;
        return place == 0 ? kEssential : 2;
    }
    // The hand that keeps the time, on whatever it plays (a hi-hat sent to the floor tom, a ride).
    if (isTimekeeper (e.piece) || (e.limb == Limb::RightHand && e.piece != Piece::OpenHat && place < 2))
        return place == 0 ? kEssential : place == 1 ? 1 : 2;
    if (e.piece == Piece::OpenHat || e.piece == Piece::PedalHat) return 2;
    if ((e.piece == Piece::Crash1 || e.piece == Piece::Crash2) && e.tick == 0) return kEssential;
    return 3; // ghosts, toms, percussions, other cymbals, ornaments
}

/** @return a number in [0, 1) from the bar's seed and the note's place: its spot in its band. */
float spread (std::uint64_t seed, const Event& e) noexcept
{
    std::uint64_t x = seed ^ (0x9E3779B97F4A7C15ull * (1u + e.tick)) ^ ((std::uint64_t) e.piece << 40)
        ^ ((std::uint64_t) e.limb << 56);
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ull;
    x ^= x >> 33;
    return (float) (x >> 40) / (float) (1ull << 24);
}
} // namespace

void simplifyBar (std::vector<Event>& events, const std::vector<std::uint16_t>& pulses, std::uint16_t eighth,
                  float simplify, std::uint64_t seed, bool percussionist)
{
    if (simplify <= 0.0f) return;
    // A ghost: a snare well under the bar's loudest snare (the bar's own scale, whatever the Power).
    int loudest = 0;
    for (const auto& e : events)
        if (isSnare (e.piece)) loudest = std::max<int> (loudest, e.velocity);
    const int ghostBelow = loudest * 6 / 10;
    // Band 3 leaves over [0, 0.25), band 2 over [0.25, 0.5), band 1 over [0.5, 1).
    events.erase (std::remove_if (events.begin(), events.end(),
                                  [&] (const Event& e) {
                                      const int band =
                                          bandOf (e, placeOf (e.tick, pulses, eighth), ghostBelow, percussionist);
                                      if (band == kEssential) return false;
                                      const float h = spread (seed, e);
                                      const float threshold = band == 3 ? 0.25f * h
                                          : band == 2                   ? 0.25f + 0.25f * h
                                                                        : 0.5f + 0.5f * h;
                                      return simplify > threshold;
                                  }),
                  events.end());
}

} // namespace dp
