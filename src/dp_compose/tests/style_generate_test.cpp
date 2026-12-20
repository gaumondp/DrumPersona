// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The grid generator: from a base grid, the unlocked cells are drawn again, by a distance, with the
// rules a groove keeps (a kick and a snare, a density near the base's, only the kit's pieces).

#include "dp_compose/compose.hpp"
#include "dp_compose/style_grid.hpp"
#include "dp_model/io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <variant>

using namespace dp;

namespace
{
GridRow row (Piece p, std::size_t steps, std::vector<std::size_t> on, Cell what = Cell::Always)
{
    GridRow r;
    r.piece = p;
    r.cells.assign (steps, Cell::Off);
    for (auto i : on) r.cells[i] = what;
    return r;
}

/** A 4/4 rock base: kick on 1 and 3, snare on 2 and 4, eighth-note hats. */
StyleGrid rockBase()
{
    StyleGrid g;
    g.rows = { row (Piece::Kick, 16, { 0, 8 }), row (Piece::Snare, 16, { 4, 12 }),
               row (Piece::ClosedHat, 16, { 0, 2, 4, 6, 8, 10, 12, 14 }), row (Piece::OpenHat, 16, {}) };
    return g;
}

const GridRow* rowOf (const StyleGrid& g, Piece p)
{
    for (const auto& r : g.rows)
        if (r.piece == p) return &r;
    return nullptr;
}

int playing (const GridRow& r)
{
    return (int) std::count_if (r.cells.begin(), r.cells.end(), [] (Cell c) { return c != Cell::Off; });
}

int playing (const StyleGrid& g)
{
    int n = 0;
    for (const auto& r : g.rows) n += playing (r);
    return n;
}

/** The rules a generated grid keeps, whatever the distance and the seed. */
void checkRules (const StyleGrid& base, const StyleGrid& g)
{
    const auto steps = gridSteps (g.timeSignature, g.subdivision);
    REQUIRE (steps > 0);
    for (const auto& r : g.rows) CHECK (r.cells.size() == steps);
    const auto* kick = rowOf (g, Piece::Kick);
    const auto* snare = rowOf (g, Piece::Snare);
    REQUIRE (kick != nullptr);
    REQUIRE (snare != nullptr);
    CHECK (playing (*kick) >= 1);
    CHECK (playing (*snare) >= 1);
    const int was = std::max (1, playing (base));
    CHECK (playing (g) >= std::max (2, (int) (0.6 * was)));
    CHECK (playing (g) <= (int) std::ceil (1.5 * was) + 1);
}
} // namespace

TEST_CASE ("at distance 0 the grid is the base, whatever the seed", "[style_generate]")
{
    const auto base = rockBase();
    for (std::uint64_t seed : { 1u, 2u, 99u }) CHECK (generateGrid (base, { 0.0f, seed, {}, {} }) == base);
}

TEST_CASE ("the same seed draws the same grid; another seed draws another", "[style_generate]")
{
    const auto base = rockBase();
    const auto a = generateGrid (base, { 1.0f, 7, {}, {} });
    CHECK (a == generateGrid (base, { 1.0f, 7, {}, {} }));
    bool differs = false;
    for (std::uint64_t seed = 8; seed < 20; ++seed)
        differs = differs || ! (generateGrid (base, { 1.0f, seed, {}, {} }) == a);
    CHECK (differs);
}

TEST_CASE ("a locked row and a locked cell never change", "[style_generate]")
{
    const auto base = rockBase();
    GenerateOptions o;
    o.distance = 1.0f;
    o.locks.rows = { Piece::Kick };
    o.locks.cells = { { Piece::Snare, 4 } };
    for (std::uint64_t seed = 1; seed <= 40; ++seed)
    {
        o.seed = seed;
        const auto g = generateGrid (base, o);
        CHECK (rowOf (g, Piece::Kick)->cells == rowOf (base, Piece::Kick)->cells);
        CHECK (rowOf (g, Piece::Snare)->cells[4] == Cell::Always);
    }
}

TEST_CASE ("the rules hold at every distance and seed: a kick, a snare, a density near the base's", "[style_generate]")
{
    const auto base = rockBase();
    for (float distance : { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f })
        for (std::uint64_t seed = 1; seed <= 50; ++seed)
        {
            INFO ("distance " << distance << " seed " << seed);
            checkRules (base, generateGrid (base, { distance, seed, {}, {} }));
        }
}

TEST_CASE ("a base with no snare gets one; a base with a locked empty kick row keeps it empty", "[style_generate]")
{
    StyleGrid base;
    base.rows = { row (Piece::Kick, 16, { 0 }), row (Piece::ClosedHat, 16, { 0, 4, 8, 12 }) };
    const auto g = generateGrid (base, { 0.5f, 3, {}, {} });
    REQUIRE (rowOf (g, Piece::Snare) != nullptr);
    CHECK (playing (*rowOf (g, Piece::Snare)) >= 1);

    GenerateOptions o;
    o.distance = 1.0f;
    o.locks.rows = { Piece::Kick };
    base.rows[0] = row (Piece::Kick, 16, {});
    const auto kept = generateGrid (base, o);
    CHECK (playing (*rowOf (kept, Piece::Kick)) == 0); // the user asked for no kick
}

TEST_CASE ("rows of pieces the kit does not play are left as they were", "[style_generate]")
{
    auto base = rockBase();
    base.rows.push_back (row (Piece::Cowbell, 16, { 2, 10 }));
    GenerateOptions o;
    o.distance = 1.0f;
    o.kit = { Piece::Kick, Piece::Snare, Piece::ClosedHat };
    for (std::uint64_t seed = 1; seed <= 20; ++seed)
    {
        o.seed = seed;
        const auto g = generateGrid (base, o);
        CHECK (rowOf (g, Piece::Cowbell)->cells == rowOf (base, Piece::Cowbell)->cells);
    }
}

TEST_CASE ("a generated groove keeps a backbeat and a downbeat kick", "[style_generate]")
{
    const auto base = rockBase();
    int snareOnBackbeat = 0, kickOnOne = 0;
    for (std::uint64_t seed = 1; seed <= 50; ++seed)
    {
        const auto g = generateGrid (base, { 1.0f, seed, {}, {} });
        const auto& snare = rowOf (g, Piece::Snare)->cells;
        const auto& kick = rowOf (g, Piece::Kick)->cells;
        if (snare[4] == Cell::Always || snare[12] == Cell::Always) ++snareOnBackbeat;
        if (kick[0] == Cell::Always) ++kickOnOne;
    }
    CHECK (snareOnBackbeat >= 45);
    CHECK (kickOnOne >= 35);
}

TEST_CASE ("the rules hold on odd meters and triplets", "[style_generate]")
{
    for (const auto& [sig, sub] : { std::make_pair (std::make_pair<std::uint8_t, std::uint8_t> (7, 8), 16),
                                    std::make_pair (std::make_pair<std::uint8_t, std::uint8_t> (5, 4), 16),
                                    std::make_pair (std::make_pair<std::uint8_t, std::uint8_t> (12, 8), 12),
                                    std::make_pair (std::make_pair<std::uint8_t, std::uint8_t> (4, 4), 12) })
    {
        auto base = emptyGrid (sig, (std::uint16_t) sub);
        base.rows[0].cells[0] = Cell::Always;                                  // a kick on the downbeat
        base.rows[1].cells[base.rows[1].cells.size() / 2] = Cell::Always;      // a snare
        for (std::size_t i = 0; i < base.rows[2].cells.size(); i += 2) base.rows[2].cells[i] = Cell::Always;
        for (std::uint64_t seed = 1; seed <= 20; ++seed)
        {
            INFO ((int) sig.first << "/" << (int) sig.second << " seed " << seed);
            checkRules (base, generateGrid (base, { 1.0f, seed, {}, {} }));
        }
    }
}

TEST_CASE ("every shipped style, drawn again at three distances, keeps the rules", "[style_generate][library]")
{
    int styles = 0;
    for (const auto& entry : std::filesystem::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/styles"))
    {
        if (entry.path().extension() != ".xml") continue;
        std::ifstream in (entry.path());
        std::stringstream buf;
        buf << in.rdbuf();
        const auto loaded = loadStyleXml (buf.str());
        REQUIRE (std::holds_alternative<StyleDef> (loaded));
        const auto base = gridFromStyle (std::get<StyleDef> (loaded));
        REQUIRE (base.has_value());
        for (float distance : { 0.25f, 0.5f, 1.0f })
            for (std::uint64_t seed = 1; seed <= 3; ++seed)
            {
                INFO (entry.path().filename().string() << " distance " << distance << " seed " << seed);
                const auto g = generateGrid (*base, { distance, seed, {}, {} });
                checkRules (*base, g);
                CHECK (styleFromGrid (g, "k7m2p9x4", "Generated", {}).error == GridError::None);
            }
        ++styles;
    }
    CHECK (styles >= 80);
}
