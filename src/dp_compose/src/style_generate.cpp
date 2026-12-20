// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/style_grid.hpp"

#include "dp_compose/grid.hpp"
#include "dp_compose/rng.hpp"

#include <algorithm>
#include <cmath>

namespace dp
{
namespace
{
enum class Role
{
    Kick,
    Snare,
    Hat,
    OpenHat,
    Ride,
    Other
};

Role roleOf (Piece p) noexcept
{
    switch (p)
    {
        case Piece::Kick:
        case Piece::Kick2:        return Role::Kick;
        case Piece::Snare:
        case Piece::SnareRimshot:
        case Piece::SideStick:    return Role::Snare;
        case Piece::ClosedHat:
        case Piece::PedalHat:     return Role::Hat;
        case Piece::OpenHat:      return Role::OpenHat;
        case Piece::Ride:
        case Piece::RideBell:     return Role::Ride;
        default:                  return Role::Other;
    }
}

/** Where the beats are in a bar, and what a step is for. */
struct Meter
{
    std::uint16_t steps{ 0 };
    std::vector<bool> beat;     // a beat (or a group of an odd meter) starts here
    std::vector<bool> medium;   // the middle of a beat
    std::vector<bool> backbeat; // where the snare belongs
};

Meter meterOf (const StyleGrid& g)
{
    Meter m;
    m.steps = gridSteps (g.timeSignature, g.subdivision);
    m.beat.assign (m.steps, false);
    m.medium.assign (m.steps, false);
    m.backbeat.assign (m.steps, false);
    if (m.steps == 0) return m;
    const auto num = g.timeSignature.first, den = g.timeSignature.second;
    // The groups of beats: the odd meters' own, threes of a compound meter, else one beat each.
    std::vector<std::uint8_t> groups;
    if (const auto odd = groupingFor (num, nullptr))
        groups = *odd;
    else if (den == 8 && num > 3 && num % 3 == 0)
        groups.assign (num / 3, 3);
    else
        groups.assign (num, 1);
    std::vector<std::uint16_t> starts;
    unsigned before = 0;
    for (const auto n : groups)
    {
        starts.push_back ((std::uint16_t) std::lround ((double) before * m.steps / num));
        before += n;
    }
    for (const auto s : starts) m.beat[s] = true;
    for (std::size_t i = 0; i < starts.size(); ++i)
    {
        const unsigned next = i + 1 < starts.size() ? starts[i + 1] : m.steps;
        if ((starts[i] + next) % 2 == 0 && ! m.beat[(starts[i] + next) / 2]) m.medium[(starts[i] + next) / 2] = true;
    }
    // Triplets: every step between beats is an eighth of the feel.
    if (g.subdivision == 12)
        for (std::size_t s = 0; s < m.steps; ++s) m.medium[s] = ! m.beat[s];
    const bool even = groups.size() % 2 == 0
        && std::all_of (groups.begin(), groups.end(), [&] (std::uint8_t n) { return n == groups.front(); });
    for (std::size_t i = 1; i < starts.size(); ++i)
        if (! even || i % 2 == 1) m.backbeat[starts[i]] = true;
    return m;
}

struct Odds
{
    float always, sometimes;
    float score() const noexcept { return always + 0.5f * sometimes; }
};

// shortcut: odds by hand from how a rock, pop or funk bar is built; a corpus of the shipped
// styles would give them per family. They are the groove's prior, the user's locks and the
// drummer do the rest.
Odds oddsOf (Role role, const Meter& m, std::size_t step) noexcept
{
    const bool down = step == 0, backbeat = m.backbeat[step], beat = m.beat[step], medium = m.medium[step];
    switch (role)
    {
        case Role::Kick:
            if (down) return { 0.80f, 0.15f };
            if (backbeat) return { 0.05f, 0.10f };
            if (beat) return { 0.35f, 0.25f };
            if (medium) return { 0.15f, 0.25f };
            return { 0.05f, 0.15f };
        case Role::Snare:
            if (backbeat) return { 0.85f, 0.10f };
            if (down) return { 0.0f, 0.02f };
            if (beat) return { 0.03f, 0.07f };
            if (medium) return { 0.05f, 0.10f };
            return { 0.02f, 0.20f }; // a ghost note
        case Role::Hat:
            if (beat || medium) return { 0.70f, 0.15f };
            return { 0.25f, 0.30f };
        case Role::OpenHat:
            if (beat) return { 0.03f, 0.05f };
            if (medium) return { 0.08f, 0.12f };
            return { 0.03f, 0.07f };
        case Role::Ride:
            if (beat || medium) return { 0.65f, 0.15f };
            return { 0.15f, 0.25f };
        case Role::Other: break;
    }
    if (beat) return { 0.30f, 0.10f };
    if (medium) return { 0.20f, 0.15f };
    return { 0.06f, 0.12f };
}

int playingCount (const GridRow& r)
{
    return (int) std::count_if (r.cells.begin(), r.cells.end(), [] (Cell c) { return c != Cell::Off; });
}

int playingCount (const StyleGrid& g)
{
    int n = 0;
    for (const auto& r : g.rows) n += playingCount (r);
    return n;
}

bool kitHas (const std::vector<Piece>& kit, Piece p)
{ return kit.empty() || std::find (kit.begin(), kit.end(), p) != kit.end(); }

struct CellRef
{
    std::size_t row;
    std::size_t step;
};
} // namespace

bool GridLocks::locked (Piece piece, std::uint16_t step) const noexcept
{
    if (std::find (rows.begin(), rows.end(), piece) != rows.end()) return true;
    return std::find (cells.begin(), cells.end(), std::make_pair (piece, step)) != cells.end();
}

StyleGrid generateGrid (const StyleGrid& base, const GenerateOptions& options)
{
    StyleGrid g = base;
    const auto m = meterOf (g);
    if (options.distance <= 0.0f || m.steps == 0) return g;

    // A groove needs a kick and a snare: a row for each, if the kit plays it and the user left it free.
    for (const auto p : { Piece::Kick, Piece::Snare })
        if (kitHas (options.kit, p)
            && std::none_of (g.rows.begin(), g.rows.end(), [p] (const GridRow& r) { return r.piece == p; }))
            g.rows.push_back (GridRow{ p, std::vector<Cell> (m.steps, Cell::Off) });

    const auto isFree = [&] (const CellRef& c) {
        const auto piece = g.rows[c.row].piece;
        return kitHas (options.kit, piece) && ! options.locks.locked (piece, (std::uint16_t) c.step);
    };
    std::vector<CellRef> candidates;
    for (std::size_t r = 0; r < g.rows.size(); ++r)
        for (std::size_t s = 0; s < m.steps; ++s)
            if (isFree ({ r, s })) candidates.push_back ({ r, s });

    // Draw again a share of the free cells: a partial shuffle picks which, the odds say what.
    Rng rng (options.seed);
    const std::size_t n = std::min (
        candidates.size(),
        (std::size_t) std::max (1L, std::lround (std::min (1.0f, options.distance) * (float) candidates.size())));
    for (std::size_t i = 0; i < n && i + 1 < candidates.size(); ++i)
        std::swap (candidates[i], candidates[i + (rng.nextU32() % (std::uint32_t) (candidates.size() - i))]);
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto& c = candidates[i];
        const auto odds = oddsOf (roleOf (g.rows[c.row].piece), m, c.step);
        const float u = rng.nextFloat();
        g.rows[c.row].cells[c.step] = u < odds.always ? Cell::Always
            : u < odds.always + odds.sometimes        ? Cell::Sometimes
                                                      : Cell::Off;
    }

    // The rules: the base's density, then a kick and a snare.
    const int was = std::max (1, playingCount (base));
    const int lo = std::max (2, (int) (0.6 * was));
    const int hi = (int) std::ceil (1.5 * was);
    const auto best = [&] (bool wantOn) -> std::optional<CellRef> {
        std::optional<CellRef> pick;
        float pickScore = 0.0f;
        for (std::size_t r = 0; r < g.rows.size(); ++r)
            for (std::size_t s = 0; s < m.steps; ++s)
            {
                const CellRef c{ r, s };
                if (! isFree (c) || (g.rows[r].cells[s] != Cell::Off) == wantOn) continue;
                const auto role = roleOf (g.rows[r].piece);
                // The last cell of a kick row or of a snare row is kept: the groove needs it.
                if (! wantOn && (role == Role::Kick || role == Role::Snare) && playingCount (g.rows[r]) <= 1) continue;
                const float score = oddsOf (role, m, s).score();
                // To add: the likeliest cell. To remove: the least likely one.
                if (! pick || (wantOn ? score > pickScore : score < pickScore))
                {
                    pick = c;
                    pickScore = score;
                }
            }
        return pick;
    };
    while (playingCount (g) > hi)
    {
        const auto c = best (false);
        if (! c) break;
        g.rows[c->row].cells[c->step] = Cell::Off;
    }
    while (playingCount (g) < lo)
    {
        const auto c = best (true);
        if (! c) break;
        g.rows[c->row].cells[c->step] =
            oddsOf (roleOf (g.rows[c->row].piece), m, c->step).always >= 0.5f ? Cell::Always : Cell::Sometimes;
    }
    for (const auto role : { Role::Kick, Role::Snare })
    {
        for (auto& row : g.rows)
        {
            if (roleOf (row.piece) != role || playingCount (row) > 0) continue;
            // A row empty because the user locked it stays empty; else it gets its likeliest cell.
            std::optional<std::size_t> pick;
            float pickScore = -1.0f;
            for (std::size_t s = 0; s < m.steps; ++s)
                if (kitHas (options.kit, row.piece) && ! options.locks.locked (row.piece, (std::uint16_t) s)
                    && oddsOf (role, m, s).score() > pickScore)
                {
                    pick = s;
                    pickScore = oddsOf (role, m, s).score();
                }
            if (pick)
            {
                row.cells[*pick] = Cell::Always;
                break; // one row of this role is enough
            }
        }
    }
    return g;
}

} // namespace dp
