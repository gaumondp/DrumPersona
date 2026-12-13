// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_engine/bridge.hpp"

using namespace dp;

namespace
{
Event ev (std::uint16_t tick, Piece piece, std::uint8_t vel)
{
    Event e;
    e.tick = tick;
    e.limb = Limb::RightHand;
    e.piece = piece;
    e.velocity = vel;
    e.priority = 5;
    return e;
}
KitDef standardKit()
{
    KitDef k;
    k.id = "standard";
    k.displayName = "Standard";
    k.pieces = { { Piece::Kick, 36 }, { Piece::Snare, 38 }, { Piece::ClosedHat, 42 }, { Piece::OpenHat, 46 } };
    return k;
}
BridgeDef gmBridge()
{
    BridgeDef b;
    b.id = "gm";
    b.displayName = "GM";
    b.channel = 10;
    b.chokeGroups = { { Piece::OpenHat, Piece::ClosedHat, Piece::PedalHat } };
    b.chokeStrategy = { ChokeStrategy::Kind::NoteOff, 0 };
    return b;
}
} // namespace

TEST_CASE ("GM byte-exact channel and notes", "[engine]")
{
    Bar bar;
    bar.groove = { ev (0, Piece::Kick, 100), ev (4, Piece::Snare, 110), ev (0, Piece::ClosedHat, 70) };
    auto notes = renderBar (bar, standardKit(), gmBridge(), 0, 16, 1920);
    // All on channel index 9 (GM channel 10).
    for (auto& n : notes) REQUIRE (n.channel == 9);
    bool kick = false, snare = false, hat = false;
    for (auto& n : notes)
    {
        if (n.note == 36) kick = true;
        if (n.note == 38) snare = true;
        if (n.note == 42) hat = true;
    }
    REQUIRE (kick);
    REQUIRE (snare);
    REQUIRE (hat);
    REQUIRE (notes.size() == 3);
}

TEST_CASE ("choke: closed hat cuts the open hat", "[engine]")
{
    Bar bar;
    bar.groove = { ev (0, Piece::OpenHat, 90), ev (4, Piece::ClosedHat, 80) };
    auto notes = renderBar (bar, standardKit(), gmBridge(), 0, 16, 1920);
    const NoteEvent* open = nullptr;
    const NoteEvent* closed = nullptr;
    for (auto& n : notes)
    {
        if (n.note == 46) open = &n;
        if (n.note == 42) closed = &n;
    }
    REQUIRE (open != nullptr);
    REQUIRE (closed != nullptr);
    REQUIRE (open->tick + open->duration <= closed->tick);
}

TEST_CASE ("a piece not in the kit is dropped", "[engine]")
{
    Bar bar;
    bar.groove = { ev (0, Piece::Kick, 100), ev (2, Piece::Cowbell, 100) }; // kit has no cowbell
    auto notes = renderBar (bar, standardKit(), gmBridge(), 0, 16, 1920);
    REQUIRE (notes.size() == 1);
    REQUIRE (notes[0].note == 36);
}

TEST_CASE ("a hi-hat's openness on the bridge's controller: the half-open one between closed and open", "[bridge][hat]")
{
    CHECK (hatOpenness (Piece::PedalHat) == 0);
    CHECK (hatOpenness (Piece::ClosedHat) == 32);
    CHECK (hatOpenness (Piece::HalfOpenHat) == 70);
    CHECK (hatOpenness (Piece::OpenHat) == 110);
    CHECK_FALSE (hatOpenness (Piece::Ride).has_value());
}

TEST_CASE ("a brush or mallet stroke goes to the pad's own note for it, else to the pad's note",
           "[bridge][articulation]")
{
    auto kit = standardKit();
    kit.pieces[1].articulations = { { Articulation::Brush, 70, {} } }; // the snare, brushed on 70
    CHECK (kitNote (kit, Piece::Snare, Articulation::Brush) == 70);
    CHECK (kitNote (kit, Piece::Snare, Articulation::Single) == 38);
    CHECK (kitNote (kit, Piece::Snare, Articulation::Mallet) == 38); // no mallet sound: the pad's note
    CHECK_FALSE (kitNote (kit, Piece::Cowbell, Articulation::Brush).has_value());

    Bar bar;
    auto brushed = ev (4, Piece::Snare, 60);
    brushed.articulation = Articulation::Brush;
    bar.groove = { ev (0, Piece::Snare, 100), brushed };
    const auto notes = renderBar (bar, kit, gmBridge(), 0, 16, 1920);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].note == 38);
    CHECK (notes[1].note == 70);
}
