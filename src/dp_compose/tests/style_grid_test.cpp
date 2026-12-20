// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The style grid: a step grid (rows of pieces, three states per cell) that becomes a style, and a
// style that reads back as a grid.

#include "dp_compose/compose.hpp"
#include "dp_compose/style_grid.hpp"
#include "dp_model/io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <variant>

using namespace dp;

namespace
{
/** A 4/4 grid on straight sixteenths with the rows given, each cell Off but those set. */
StyleGrid grid (std::vector<GridRow> rows, std::pair<std::uint8_t, std::uint8_t> ts = { 4, 4 },
                std::uint16_t subdivision = 16)
{
    StyleGrid g;
    g.timeSignature = ts;
    g.subdivision = subdivision;
    g.rows = std::move (rows);
    return g;
}

/** A row of `steps` cells, Off but the ones in `on` (state `what`). */
GridRow row (Piece p, std::size_t steps, std::vector<std::size_t> on, Cell what = Cell::Always)
{
    GridRow r;
    r.piece = p;
    r.cells.assign (steps, Cell::Off);
    for (auto i : on) r.cells[i] = what;
    return r;
}

const Lane* laneOf (const StyleDef& s, Piece p)
{
    for (const auto& l : s.lanes)
        if (l.piece == p) return &l;
    return nullptr;
}
} // namespace

TEST_CASE ("a grid's steps follow its signature and its resolution", "[style_grid]")
{
    CHECK (gridSteps ({ 4, 4 }, 16) == 16);
    CHECK (gridSteps ({ 7, 8 }, 16) == 14);
    CHECK (gridSteps ({ 4, 4 }, 12) == 12);  // triplets
    CHECK (gridSteps ({ 12, 8 }, 12) == 18);
    CHECK (gridSteps ({ 5, 8 }, 12) == 0);   // 7.5 steps: not a grid
    CHECK (gridSteps ({ 0, 4 }, 16) == 0);   // not a signature
}

TEST_CASE ("an empty grid starts with kick, snare and the two hi-hats, every cell off", "[style_grid]")
{
    const auto g = emptyGrid ({ 7, 8 }, 16);
    REQUIRE (g.rows.size() == 4);
    CHECK (g.rows[0].piece == Piece::Kick);
    CHECK (g.rows[1].piece == Piece::Snare);
    CHECK (g.rows[2].piece == Piece::ClosedHat);
    CHECK (g.rows[3].piece == Piece::OpenHat);
    for (const auto& r : g.rows)
    {
        CHECK (r.cells.size() == 14);
        for (auto c : r.cells) CHECK (c == Cell::Off);
    }
    CHECK (g.timeSignature == std::make_pair<std::uint8_t, std::uint8_t> (7, 8));
}

TEST_CASE ("a grid writes a style: one lane per row that plays, the states as weights", "[style_grid]")
{
    const auto g = grid ({ row (Piece::Kick, 16, { 0, 8 }), row (Piece::Snare, 16, { 4, 12 }),
                           row (Piece::ClosedHat, 16, { 0, 2, 4, 6, 8, 10, 12, 14 }, Cell::Sometimes),
                           row (Piece::OpenHat, 16, {}) });
    const auto r = styleFromGrid (g, "k7m2p9x4", "My groove", { "p3rs0n1d" });
    REQUIRE (r.error == GridError::None);
    const auto& s = r.style;
    CHECK (s.id == "k7m2p9x4");
    CHECK (s.displayName == "My groove");
    CHECK (s.family == "My styles");
    CHECK (s.timeSignature == std::make_pair<std::uint8_t, std::uint8_t> (4, 4));
    REQUIRE (s.supportedTimeSignatures.size() == 1);
    CHECK (s.supportedTimeSignatures[0] == std::make_pair<std::uint8_t, std::uint8_t> (4, 4));
    CHECK (s.subdivision == 16);
    REQUIRE (s.suggestedPersonas.size() == 1);
    CHECK (s.suggestedPersonas[0] == "p3rs0n1d");

    REQUIRE (s.lanes.size() == 3); // the open hi-hat row had no cell on: no lane
    const auto* kick = laneOf (s, Piece::Kick);
    const auto* hat = laneOf (s, Piece::ClosedHat);
    REQUIRE (kick != nullptr);
    REQUIRE (hat != nullptr);
    CHECK (laneOf (s, Piece::OpenHat) == nullptr);
    REQUIRE (kick->weights.size() == 16);
    CHECK (kick->weights[0] == 1.0f);
    CHECK (kick->weights[8] == 1.0f);
    CHECK (kick->weights[4] == 0.0f);
    CHECK (hat->weights[2] == 0.5f);
    CHECK (hat->weights[1] == 0.0f);
    CHECK (kick->limb == limbDefault (Piece::Kick));
    CHECK (kick->velocity.first > 0);
    CHECK (kick->velocity.first <= kick->velocity.second);
    CHECK (s.fillRules.lengthBars == 1);
    CHECK (s.fillRules.density > 0.0f);
    CHECK_FALSE (s.fillRules.pieces.empty());
}

TEST_CASE ("a written style survives its XML, and reads back as the grid it came from", "[style_grid]")
{
    const auto g = grid ({ row (Piece::Kick, 14, { 0, 6 }), row (Piece::Snare, 14, { 4, 10 }, Cell::Sometimes),
                           row (Piece::ClosedHat, 14, { 0, 2, 4, 6, 8, 10, 12 }) },
                         { 7, 8 });
    const auto written = styleFromGrid (g, "k7m2p9x4", "Seven", {});
    REQUIRE (written.error == GridError::None);
    const auto loaded = loadStyleXml (styleToXml (written.style));
    REQUIRE (std::holds_alternative<StyleDef> (loaded));
    const auto back = gridFromStyle (std::get<StyleDef> (loaded));
    REQUIRE (back.has_value());
    CHECK (*back == g);
}

TEST_CASE ("a grid the style cannot be written from says why", "[style_grid]")
{
    CHECK (styleFromGrid (grid ({ row (Piece::Kick, 16, {}) }), "k7m2p9x4", "Silent", {}).error == GridError::Silent);
    CHECK (styleFromGrid (grid ({}), "k7m2p9x4", "No rows", {}).error == GridError::Silent);
    CHECK (styleFromGrid (grid ({ row (Piece::Kick, 12, { 0 }) }), "k7m2p9x4", "Short", {}).error
           == GridError::WrongLength);
    CHECK (styleFromGrid (grid ({ row (Piece::Kick, 7, { 0 }) }, { 5, 8 }, 12), "k7m2p9x4", "Odd", {}).error
           == GridError::BadMeter);
    CHECK (
        styleFromGrid (grid ({ row (Piece::Kick, 16, { 0 }), row (Piece::Kick, 16, { 8 }) }), "k7m2p9x4", "Twice", {})
            .error
        == GridError::DuplicateRow);
}

TEST_CASE ("a style reads as a grid: a weight becomes always, sometimes or never", "[style_grid]")
{
    StyleDef s;
    s.id = "k7m2p9x4";
    s.timeSignature = { 4, 4 };
    s.subdivision = 16;
    Lane l;
    l.piece = Piece::Snare;
    l.limb = Limb::LeftHand;
    l.velocity = { 80, 100 };
    l.weights = { 0.9f, 0.5f, 0.3f, 0.1f, 0.0f, 0.75f, 0.25f, 1.0f, 0, 0, 0, 0, 0, 0, 0, 0 };
    s.lanes.push_back (l);
    const auto g = gridFromStyle (s);
    REQUIRE (g.has_value());
    REQUIRE (g->rows.size() == 1);
    const auto& c = g->rows[0].cells;
    CHECK (c[0] == Cell::Always);    // 0.9
    CHECK (c[1] == Cell::Sometimes); // 0.5
    CHECK (c[2] == Cell::Sometimes); // 0.3
    CHECK (c[3] == Cell::Off);       // 0.1
    CHECK (c[4] == Cell::Off);       // 0
    CHECK (c[5] == Cell::Always);    // 0.75
    CHECK (c[6] == Cell::Sometimes); // 0.25
    CHECK (c[7] == Cell::Always);    // 1
}

TEST_CASE ("two lanes of one piece read as one row, the stronger weight winning", "[style_grid]")
{
    StyleDef s;
    s.timeSignature = { 4, 4 };
    s.subdivision = 16;
    for (auto w : { std::vector<float>{ 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                    std::vector<float>{ 0, 0, 0, 0, 0.5f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } })
    {
        Lane l;
        l.piece = Piece::Kick;
        l.limb = Limb::RightFoot;
        l.velocity = { 90, 100 };
        l.weights = w;
        s.lanes.push_back (l);
    }
    const auto g = gridFromStyle (s);
    REQUIRE (g.has_value());
    REQUIRE (g->rows.size() == 1);
    CHECK (g->rows[0].cells[0] == Cell::Always);
    CHECK (g->rows[0].cells[4] == Cell::Sometimes);
}

TEST_CASE ("a style whose lane does not fit its grid has no grid", "[style_grid]")
{
    StyleDef s;
    s.timeSignature = { 4, 4 };
    s.subdivision = 16;
    Lane l;
    l.piece = Piece::Kick;
    l.limb = Limb::RightFoot;
    l.velocity = { 90, 100 };
    l.weights = { 1, 0, 0 }; // three cells in a bar of sixteen
    s.lanes.push_back (l);
    CHECK_FALSE (gridFromStyle (s).has_value());
}

TEST_CASE ("every shipped style reads as a grid, writes back a style, and reads back the same grid",
           "[style_grid][library]")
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
        const auto& style = std::get<StyleDef> (loaded);
        INFO (entry.path().filename().string());
        const auto g = gridFromStyle (style);
        REQUIRE (g.has_value());
        const auto written = styleFromGrid (*g, "k7m2p9x4", "Base", {});
        REQUIRE (written.error == GridError::None);
        // A row that reads all Off (a lane of ghost notes only) is shown in the grid but not written.
        auto played = *g;
        played.rows.erase (std::remove_if (played.rows.begin(), played.rows.end(),
                                           [] (const GridRow& r) {
                                               return std::all_of (r.cells.begin(), r.cells.end(),
                                                                   [] (Cell c) { return c == Cell::Off; });
                                           }),
                           played.rows.end());
        CHECK (gridFromStyle (written.style) == played);
        ++styles;
    }
    CHECK (styles >= 80); // the library's styles (89 today)
}

TEST_CASE ("a shipped style reads as a grid with its kick and snare, and writes back a style", "[style_grid]")
{
    std::ifstream in (std::string (DP_ASSETS_XML_DIR) + "/styles/basic_rock.xml");
    REQUIRE (in.good());
    std::stringstream buf;
    buf << in.rdbuf();
    const auto loaded = loadStyleXml (buf.str());
    REQUIRE (std::holds_alternative<StyleDef> (loaded));
    const auto g = gridFromStyle (std::get<StyleDef> (loaded));
    REQUIRE (g.has_value());
    bool kick = false, snare = false;
    for (const auto& r : g->rows)
    {
        const bool anyAlways = std::any_of (r.cells.begin(), r.cells.end(), [] (Cell c) { return c == Cell::Always; });
        kick = kick || (r.piece == Piece::Kick && anyAlways);
        snare = snare || (r.piece == Piece::Snare && anyAlways);
    }
    CHECK (kick);
    CHECK (snare);
    const auto again = styleFromGrid (*g, "k7m2p9x4", "Basic base", {});
    CHECK (again.error == GridError::None);
    CHECK (again.style.timeSignature == std::get<StyleDef> (loaded).timeSignature);
}
