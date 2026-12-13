// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The editable kit: pad states (active / automatic stand-in / muted /
// redirected), the edit operations that keep them consistent, the XML
// round-trip, and the "modified" comparison. Pure model, no JUCE.

#include "dp_model/io.hpp"
#include "dp_model/kit_edit.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace dp;

namespace
{
KitDef smallKit()
{
    KitDef k;
    k.id = "k1";
    k.displayName = "Small";
    k.pieces = { KitPiece (Piece::Kick, 36), KitPiece (Piece::Snare, 38), KitPiece (Piece::HighMidTom, 48),
                 KitPiece (Piece::FloorTom, 43) };
    return k;
}
} // namespace

TEST_CASE ("a pad is active, or absent (automatic stand-in), muted or redirected", "[kit]")
{
    auto k = smallKit();
    CHECK (padState (k, Piece::Kick) == PadState::Active);
    CHECK (padState (k, Piece::Kick2) == PadState::Auto); // absent = the engine finds a stand-in

    mutePad (k, Piece::HighMidTom);
    CHECK (padState (k, Piece::HighMidTom) == PadState::Muted);
    CHECK_FALSE (kitActivePieces (k).count (Piece::HighMidTom));

    std::vector<Piece> reset;
    REQUIRE (redirectPad (k, Piece::Kick2, Piece::Kick, reset));
    CHECK (padState (k, Piece::Kick2) == PadState::Redirect);
    CHECK (padRedirectTarget (k, Piece::Kick2) == Piece::Kick);
}

TEST_CASE ("a redirect needs an active target, never the pad itself", "[kit]")
{
    auto k = smallKit();
    std::vector<Piece> reset;
    CHECK_FALSE (redirectPad (k, Piece::Kick2, Piece::Ride, reset)); // Ride is not in the kit
    CHECK_FALSE (redirectPad (k, Piece::Kick, Piece::Kick, reset));  // itself
    CHECK (padState (k, Piece::Kick2) == PadState::Auto);            // nothing changed
    CHECK (padState (k, Piece::Kick) == PadState::Active);
}

TEST_CASE ("removing or muting a target frees the pads that pointed at it", "[kit]")
{
    auto k = smallKit();
    std::vector<Piece> reset;
    REQUIRE (redirectPad (k, Piece::Kick2, Piece::Kick, reset));
    REQUIRE (redirectPad (k, Piece::LowTom, Piece::FloorTom, reset));

    const auto freed = removePad (k, Piece::Kick);
    CHECK (freed == std::vector<Piece>{ Piece::Kick2 });
    CHECK (padState (k, Piece::Kick2) == PadState::Auto);
    CHECK (padState (k, Piece::LowTom) == PadState::Redirect); // its target is still there

    const auto freed2 = mutePad (k, Piece::FloorTom);
    CHECK (freed2 == std::vector<Piece>{ Piece::LowTom });
    CHECK (padState (k, Piece::LowTom) == PadState::Auto);
}

TEST_CASE ("activating a pad gives it its General MIDI note and clears its route", "[kit]")
{
    auto k = smallKit();
    mutePad (k, Piece::Ride);
    activatePad (k, Piece::Ride);
    CHECK (padState (k, Piece::Ride) == PadState::Active);
    const auto* p = findKitPiece (k, Piece::Ride);
    REQUIRE (p != nullptr);
    CHECK (p->gmNote == gmNote (Piece::Ride));
    CHECK (k.routes.empty());
    activatePad (k, Piece::Ride); // twice: still one pad
    CHECK (std::count_if (k.pieces.begin(), k.pieces.end(), [] (const KitPiece& x) { return x.piece == Piece::Ride; })
           == 1);
}

TEST_CASE ("a pad's note and label can be set, within MIDI range and a sane length", "[kit]")
{
    auto k = smallKit();
    setPadNote (k, Piece::FloorTom, 90);
    setPadLabel (k, Piece::FloorTom, "Taiko");
    const auto* p = findKitPiece (k, Piece::FloorTom);
    REQUIRE (p != nullptr);
    CHECK (p->gmNote == 90);
    CHECK (p->label == "Taiko");
    setPadNote (k, Piece::FloorTom, 200); // out of MIDI range
    CHECK (findKitPiece (k, Piece::FloorTom)->gmNote == 127);
    setPadLabel (k, Piece::FloorTom, std::string (200, 'x'));
    CHECK (findKitPiece (k, Piece::FloorTom)->label.size() == 40);
    setPadNote (k, Piece::Ride, 51); // not in the kit: ignored
    CHECK (findKitPiece (k, Piece::Ride) == nullptr);
}

TEST_CASE ("sanitizing drops what cannot work", "[kit]")
{
    auto k = smallKit();
    k.pieces.push_back (KitPiece (Piece::Kick, 40));                                  // duplicate pad
    k.routes.push_back ({ Piece::Snare, PadRouteMode::Muted, Piece::Snare });          // route on an active pad
    k.routes.push_back ({ Piece::Kick2, PadRouteMode::Redirect, Piece::Ride });        // target not in the kit
    k.routes.push_back ({ Piece::LowTom, PadRouteMode::Redirect, Piece::FloorTom });   // fine
    k.routes.push_back ({ Piece::LowTom, PadRouteMode::Muted, Piece::LowTom });        // duplicate route
    const auto dropped = sanitizeKit (k);
    CHECK (k.pieces.size() == 4);
    CHECK (findKitPiece (k, Piece::Kick)->gmNote == 36); // the first one wins
    REQUIRE (k.routes.size() == 1);
    CHECK (k.routes[0].piece == Piece::LowTom);
    CHECK (! dropped.empty());
}

TEST_CASE ("a kit with labels, notes and routes round-trips through XML", "[kit][io]")
{
    auto k = smallKit();
    setPadNote (k, Piece::FloorTom, 90);
    setPadLabel (k, Piece::FloorTom, "Taiko \"big\" <&> drum");
    mutePad (k, Piece::Kick2);
    std::vector<Piece> reset;
    REQUIRE (redirectPad (k, Piece::LowTom, Piece::FloorTom, reset));

    const auto xml = kitToXml (k);
    auto r = loadKitXml (xml);
    REQUIRE (std::holds_alternative<KitDef> (r));
    const auto& back = std::get<KitDef> (r);
    CHECK (back.id == k.id);
    CHECK (back.displayName == k.displayName);
    CHECK (sameKitContent (back, k));
    CHECK (findKitPiece (back, Piece::FloorTom)->label == "Taiko \"big\" <&> drum");
    CHECK (padState (back, Piece::Kick2) == PadState::Muted);
    CHECK (padRedirectTarget (back, Piece::LowTom) == Piece::FloorTom);
}

TEST_CASE ("a kit file with a bad route enum or a redirect without a target is refused", "[kit][io]")
{
    const std::string head =
        "<KitDef schemaVersion=\"1\" id=\"a\" displayName=\"A\"><KitPiece piece=\"Kick\" gmNote=\"36\"/>";
    auto bad = loadKitXml (head + "<PadRoute piece=\"Kick2\" mode=\"Teleport\"/></KitDef>");
    REQUIRE (std::holds_alternative<LoadError> (bad));
    CHECK (std::get<LoadError> (bad).kind == LoadError::Kind::BadEnum);

    auto noTo = loadKitXml (head + "<PadRoute piece=\"Kick2\" mode=\"Redirect\"/></KitDef>");
    REQUIRE (std::holds_alternative<LoadError> (noTo));
    CHECK (std::get<LoadError> (noTo).kind == LoadError::Kind::MissingField);

    auto unknown = loadKitXml (head + "<PadRoute piece=\"Banjo\" mode=\"Muted\"/></KitDef>");
    REQUIRE (std::holds_alternative<LoadError> (unknown));
    CHECK (std::get<LoadError> (unknown).kind == LoadError::Kind::BadEnum);

    // A redirect to a pad the kit lacks loads, with that route dropped.
    auto dangling = loadKitXml (head + "<PadRoute piece=\"Kick2\" mode=\"Redirect\" to=\"Ride\"/></KitDef>");
    REQUIRE (std::holds_alternative<KitDef> (dangling));
    CHECK (std::get<KitDef> (dangling).routes.empty());
}

TEST_CASE ("two kits have the same content whatever their id, name and pad order", "[kit]")
{
    auto a = smallKit();
    auto b = smallKit();
    b.id = "other";
    b.displayName = "Other";
    std::reverse (b.pieces.begin(), b.pieces.end());
    CHECK (sameKitContent (a, b));

    setPadNote (b, Piece::Kick, 35);
    CHECK_FALSE (sameKitContent (a, b));
    b = smallKit();
    setPadLabel (b, Piece::Kick, "Bass");
    CHECK_FALSE (sameKitContent (a, b));
    b = smallKit();
    mutePad (b, Piece::Kick2);
    CHECK_FALSE (sameKitContent (a, b));
    b = smallKit();
    b.pieces.front().voicePatch = "a1b2c3d4"; // another sound on a pad: another kit
    CHECK_FALSE (sameKitContent (a, b));
}

TEST_CASE ("a kit installed from the catalogue keeps where it came from", "[kit][io]")
{
    auto k = smallKit();
    CHECK (kitToXml (k).find ("catalogId") == std::string::npos); // absent when not from the catalogue
    k.origin.catalogId = "nemfgz5n";
    k.origin.author = "Glen \"MacArthur\"";
    k.origin.licence = "CC-BY-SA-3.0";
    k.origin.source = "https://www.bandshed.net/avldrumkits/";
    k.origin.sha256 = std::string (64, 'a');
    k.origin.map = "Key HalfOpenHat=44 cc64=60;Key Perc1Main=60 label=Darbouka & co";
    auto r = loadKitXml (kitToXml (k));
    REQUIRE (std::holds_alternative<KitDef> (r));
    const auto& again = std::get<KitDef> (r).origin;
    CHECK (again.map == k.origin.map); // the map it was installed with
    CHECK (again.catalogId == "nemfgz5n");
    CHECK (again.author == "Glen \"MacArthur\"");
    CHECK (again.licence == "CC-BY-SA-3.0");
    CHECK (again.source == "https://www.bandshed.net/avldrumkits/");
    CHECK (again.sha256 == std::string (64, 'a'));
}

TEST_CASE ("a kit's choke groups survive its XML", "[kit][io][choke]")
{
    auto k = smallKit();
    CHECK (kitToXml (k).find ("ChokeGroup") == std::string::npos); // none: nothing written
    KitChokeGroup palm;
    palm.pieces = { Piece::HandDrum2Bass, Piece::HandDrum2Open, Piece::HandDrum2Slap };
    palm.fadeMs = 40.0f;
    KitChokeGroup own;
    own.pieces = { Piece::Perc1Main };
    own.cutsItself = true;
    k.chokeGroups = { palm, own };

    auto r = loadKitXml (kitToXml (k));
    REQUIRE (std::holds_alternative<KitDef> (r));
    const auto& again = std::get<KitDef> (r).chokeGroups;
    REQUIRE (again.size() == 2);
    CHECK (again[0].pieces == palm.pieces);
    CHECK_FALSE (again[0].cutsItself);
    CHECK (again[0].fadeMs == 40.0f);
    CHECK (again[1].pieces == own.pieces);
    CHECK (again[1].cutsItself);
    CHECK (again[1].fadeMs == kDefaultChokeFadeMs); // absent in the XML: the default
}

TEST_CASE ("an empty choke group is dropped; a piece is named once; the fade stays in range", "[kit][choke]")
{
    auto k = smallKit();
    KitChokeGroup empty;
    KitChokeGroup twice; // the same piece twice: once
    twice.pieces = { Piece::Snare, Piece::Snare, Piece::Kick };
    twice.fadeMs = 100000.0f;
    KitChokeGroup quick;
    quick.pieces = { Piece::OpenHat, Piece::ClosedHat };
    quick.fadeMs = 0.0f;
    k.chokeGroups = { empty, twice, quick };
    sanitizeKit (k);
    REQUIRE (k.chokeGroups.size() == 2);
    CHECK (k.chokeGroups[0].pieces == std::vector<Piece>{ Piece::Snare, Piece::Kick });
    CHECK (k.chokeGroups[0].fadeMs == kMaxChokeFadeMs);
    CHECK (k.chokeGroups[1].fadeMs == kMinChokeFadeMs);

    k.chokeGroups.assign (kMaxKitChokeGroups + 8, quick); // more than the audio thread holds
    sanitizeKit (k);
    CHECK (k.chokeGroups.size() == kMaxKitChokeGroups);
}

TEST_CASE ("a bad choke group in a kit file is an error, not a guess", "[kit][io][choke]")
{
    const auto withGroup = [] (const std::string& group) {
        return "<KitDef schemaVersion=\"1\" id=\"k\" displayName=\"K\"><KitPiece piece=\"Kick\" gmNote=\"36\"/>" + group
            + "</KitDef>";
    };
    CHECK (std::holds_alternative<LoadError> (
        loadKitXml (withGroup ("<ChokeGroup><Piece name=\"Nope\"/><Piece name=\"Kick\"/></ChokeGroup>"))));
    CHECK (std::holds_alternative<LoadError> (loadKitXml (
        withGroup ("<ChokeGroup fadeMs=\"soon\"><Piece name=\"Kick\"/><Piece name=\"Snare\"/></ChokeGroup>"))));
    CHECK (std::holds_alternative<LoadError> (
        loadKitXml (withGroup ("<ChokeGroup cutsItself=\"maybe\"><Piece name=\"Kick\"/></ChokeGroup>"))));
}

TEST_CASE ("choke groups are part of what a kit sounds like", "[kit][choke]")
{
    auto a = smallKit();
    auto b = smallKit();
    KitChokeGroup g;
    g.pieces = { Piece::Kick, Piece::Snare };
    b.chokeGroups = { g };
    CHECK_FALSE (sameKitContent (a, b));
    a.chokeGroups = { g };
    CHECK (sameKitContent (a, b));
    std::reverse (a.chokeGroups.front().pieces.begin(), a.chokeGroups.front().pieces.end());
    CHECK (sameKitContent (a, b)); // the order inside a group does not matter
    a.chokeGroups.front().fadeMs = 60.0f;
    CHECK_FALSE (sameKitContent (a, b));
    a.chokeGroups.front().fadeMs = b.chokeGroups.front().fadeMs;
    a.chokeGroups.front().cutsItself = true;
    CHECK_FALSE (sameKitContent (a, b));
}

TEST_CASE ("editing choke groups: a new group, members in and out, its fade and self-cut", "[kit][choke]")
{
    auto k = smallKit();
    const auto g = addChokeGroup (k, Piece::Kick);
    REQUIRE (g.has_value());
    CHECK (k.chokeGroups[*g].pieces == std::vector<Piece>{ Piece::Kick }); // kept while it is being built
    sanitizeKit (k);
    REQUIRE (k.chokeGroups.size() == 1);

    setChokeMember (k, *g, Piece::Snare, true);
    setChokeMember (k, *g, Piece::Snare, true); // twice: once
    CHECK (k.chokeGroups[*g].pieces == std::vector<Piece>{ Piece::Kick, Piece::Snare });
    CHECK (chokeGroupsOf (k, Piece::Snare) == std::vector<std::size_t>{ *g });
    CHECK (chokeGroupsOf (k, Piece::FloorTom).empty());

    setChokeFade (k, *g, 9999.0f);
    CHECK (k.chokeGroups[*g].fadeMs == kMaxChokeFadeMs);
    setChokeCutsItself (k, *g, true);
    CHECK (k.chokeGroups[*g].cutsItself);

    setChokeMember (k, *g, Piece::Kick, false);
    CHECK (k.chokeGroups[*g].pieces == std::vector<Piece>{ Piece::Snare });
    setChokeMember (k, 7, Piece::Kick, true); // no such group: nothing
    CHECK (k.chokeGroups.size() == 1);

    removeChokeGroup (k, *g);
    CHECK (k.chokeGroups.empty());

    k.chokeGroups.assign (kMaxKitChokeGroups, KitChokeGroup{ { Piece::Kick }, false, 5.0f });
    CHECK_FALSE (addChokeGroup (k, Piece::Snare).has_value()); // the table is full
}

TEST_CASE ("a choke group may be cut by other pads only (an SFZ off_by), and says so in its XML", "[kit][io][choke]")
{
    auto k = smallKit();
    KitChokeGroup open; // the open hat is cut by the closed and the pedal hat; it cuts neither
    open.pieces = { Piece::OpenHat };
    open.cutBy = { Piece::ClosedHat, Piece::PedalHat, Piece::ClosedHat };
    k.chokeGroups = { open };
    sanitizeKit (k);
    REQUIRE (k.chokeGroups.size() == 1);
    CHECK (k.chokeGroups[0].cutBy == std::vector<Piece>{ Piece::ClosedHat, Piece::PedalHat }); // once each

    auto r = loadKitXml (kitToXml (k));
    REQUIRE (std::holds_alternative<KitDef> (r));
    CHECK (std::get<KitDef> (r).chokeGroups[0].cutBy == k.chokeGroups[0].cutBy);
    CHECK (std::get<KitDef> (r).chokeGroups[0].pieces == k.chokeGroups[0].pieces);

    auto other = k;
    other.chokeGroups[0].cutBy = { Piece::PedalHat };
    CHECK_FALSE (sameKitContent (k, other));

    setChokeCutter (k, 0, Piece::PedalHat, false);
    CHECK (k.chokeGroups[0].cutBy == std::vector<Piece>{ Piece::ClosedHat });
    setChokeCutter (k, 0, Piece::Snare, true);
    CHECK (k.chokeGroups[0].cutBy == std::vector<Piece>{ Piece::ClosedHat, Piece::Snare });
}
