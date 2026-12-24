// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "dp_model/catalog.hpp"
#include "dp_model/output_layout.hpp"

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

using namespace dp;

namespace
{
const char* kStudio = R"(<OutputLayoutDef schemaVersion="1" id="t9wq4b6n" displayName="Studio" layer="Drums">
  <ForKit catalogId="4qkz8w2d"/>
  <Output number="1" name="Kick" compressor="0.5" volumeDb="-1"/>
  <Output number="2" name="Snare" compressor="0.4" reverbType="Plate" reverbSize="0.35" reverbLevel="0.25" midiChannel="3"/>
  <Output number="3" name="Toms" room="0.5"/>
  <Output number="6" name="Room"/>
  <SharedReverb type="Hall" size="0.6" output="6"/>
  <Route family="Kick" output="1" shared="0.1"/>
  <Route family="Snare" output="2" shared="0.25"/>
  <Route family="Toms" output="3" shared="0.3"/>
  <Pad piece="SideStick" output="3" shared="0.15"/>
</OutputLayoutDef>)";

std::string slurp (const std::filesystem::path& p)
{
    std::ifstream in (p);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}
} // namespace

TEST_CASE ("pieces fall in families: the slots with the hand drums and the percussions", "[layout]")
{
    CHECK (pieceFamilyOf (Piece::Kick2) == PieceFamily::Kick);
    CHECK (pieceFamilyOf (Piece::SnareRimshot) == PieceFamily::Snare);
    CHECK (pieceFamilyOf (Piece::BrushSweep) == PieceFamily::Snare);
    CHECK (pieceFamilyOf (Piece::Rototom3) == PieceFamily::Toms);
    CHECK (pieceFamilyOf (Piece::HalfOpenHat) == PieceFamily::HiHat);
    CHECK (pieceFamilyOf (Piece::Ride2) == PieceFamily::Cymbals);
    CHECK (pieceFamilyOf (Piece::HandDrum3Slap) == PieceFamily::HandDrums);
    CHECK (pieceFamilyOf (Piece::CongaLow) == PieceFamily::HandDrums);
    CHECK (pieceFamilyOf (Piece::Perc6Alt) == PieceFamily::Percussion);
    CHECK (pieceFamilyOf (Piece::Tambourine) == PieceFamily::Percussion);
}

TEST_CASE ("a layout routes a pad: its own line, else its family, else Other, else output 1; shifted by the layer",
           "[layout]")
{
    const auto r = loadOutputLayoutXml (kStudio);
    REQUIRE (std::holds_alternative<OutputLayoutDef> (r));
    const auto& l = std::get<OutputLayoutDef> (r);
    CHECK (l.forKits == std::vector<std::string>{ "4qkz8w2d" });
    REQUIRE (l.shared);
    CHECK (l.shared->type == LayoutReverb::Hall);

    auto kick = routeOf (l, Piece::Kick, 1);
    CHECK (kick.output == 0); // 0-based
    CHECK (kick.shared == Catch::Approx (0.1f));
    CHECK (routeOf (l, Piece::SideStick, 1).output == 2); // its own line wins over the Snare family
    CHECK (routeOf (l, Piece::SideStick, 1).shared == Catch::Approx (0.15f * 0.5f)); // x its output's room
    CHECK (routeOf (l, Piece::Ride, 1).output == 0);      // no family line, no Other: output 1
    CHECK (routeOf (l, Piece::Snare, 1).midiChannel == 3);
    CHECK (routeOf (l, Piece::Kick, 1).midiChannel == 0); // the layer's
    CHECK (routeOf (l, Piece::Snare, 9).output == 9);     // starting at 9: its output 2 is 10
    CHECK (routeOf (l, Piece::FloorTom, 15).output == 15); // its output 3 from 15 is past 16: 16

    // What it writes reads back as it was.
    const auto back = loadOutputLayoutXml (outputLayoutToXml (l));
    REQUIRE (std::holds_alternative<OutputLayoutDef> (back));
    CHECK (outputLayoutToXml (std::get<OutputLayoutDef> (back)) == outputLayoutToXml (l));

    // Moving a pad: its own line, the rest unchanged.
    auto moved = l;
    setPadOutput (moved, Piece::Kick2, 5);
    CHECK (routeOf (moved, Piece::Kick2, 1).output == 4);
    CHECK (routeOf (moved, Piece::Kick, 1).output == 0);

    // A pad's shared send: its own line, on the output it played on.
    auto sent = l;
    const auto before = routeOf (sent, Piece::Snare, 1).output;
    setPadShared (sent, Piece::Snare, 0.75f);
    CHECK (routeOf (sent, Piece::Snare, 1).output == before);
    const auto* own = layoutOutput (sent, before + 1);
    CHECK (routeOf (sent, Piece::Snare, 1).shared == Catch::Approx (0.75f * (own != nullptr ? own->room : 1.0f)));
    CHECK (padShared (sent, Piece::Snare) == Catch::Approx (0.75f));

    CHECK (std::holds_alternative<LoadError> (loadOutputLayoutXml ("<OutputLayoutDef schemaVersion=\"9\" id=\"x\"/>")));
}

TEST_CASE ("every shipped layout loads, and every kit of the shipped catalogue has one made for it", "[layout][assets]")
{
    const std::filesystem::path assets = DP_ASSETS_XML_DIR;
    std::set<std::string> ids, forKits;
    for (const auto& f : std::filesystem::directory_iterator (assets / "layouts"))
    {
        INFO (f.path().string());
        const auto r = loadOutputLayoutXml (slurp (f.path()));
        REQUIRE (std::holds_alternative<OutputLayoutDef> (r));
        const auto& l = std::get<OutputLayoutDef> (r);
        CHECK (ids.insert (l.id).second); // unique
        for (const auto& k : l.forKits) forKits.insert (k);
    }
    CHECK (ids.size() >= 5);
    for (const auto& f : std::filesystem::directory_iterator (assets / "catalog"))
    {
        const auto cat = readCatalog (slurp (f.path()));
        REQUIRE (cat.catalog);
        for (const auto& kit : cat.catalog->kits)
        {
            INFO ("catalogue kit " << kit.name << " (" << kit.id << ")");
            CHECK (forKits.count (kit.id) == 1);
        }
    }
}

TEST_CASE ("the gated reverb is a reverb an output and the shared room can have, and it is saved by name", "[layout]")
{
    auto r = loadOutputLayoutXml (kStudio);
    REQUIRE (std::holds_alternative<OutputLayoutDef> (r));
    auto l = std::get<OutputLayoutDef> (r);
    l.shared->type = LayoutReverb::Gated;
    l.outputs[1].reverbType = LayoutReverb::Gated;
    const auto xml = outputLayoutToXml (l);
    CHECK (xml.find ("\"Gated\"") != std::string::npos);
    const auto again = loadOutputLayoutXml (xml);
    REQUIRE (std::holds_alternative<OutputLayoutDef> (again));
    const auto& b = std::get<OutputLayoutDef> (again);
    CHECK (b.shared->type == LayoutReverb::Gated);
    CHECK (b.outputs[1].reverbType == LayoutReverb::Gated);
}
