// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The Pulse habit: a piece added, skipped or kept alone at places the host meter defines (its
// beats, its backbeat, its third beat, the off-beats between, or everywhere), and ghost notes on
// the toms. Synthetic styles, so each rule is tested alone.

#include "dp_compose/compose.hpp"
#include "dp_model/io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace dp;

namespace
{
Lane lane (Piece p, Limb l, std::vector<float> weights)
{
    Lane x;
    x.piece = p;
    x.limb = l;
    x.weights = std::move (weights);
    x.velocity = { 100, 100 };
    return x;
}

/** A style of `ticks` cells in num/den: a kick on 0, a snare on `snareAt`, a closed hat everywhere. */
StyleDef style (std::uint8_t num, std::uint8_t den, std::uint16_t subdivision, std::size_t ticks,
                std::vector<std::size_t> snareAt, std::optional<std::vector<std::uint8_t>> grouping = std::nullopt)
{
    StyleDef s;
    s.id = "pulse";
    s.displayName = "Pulse";
    s.subdivision = subdivision;
    s.timeSignature = { num, den };
    s.beatGrouping = std::move (grouping);
    std::vector<float> kick (ticks, 0.0f), snare (ticks, 0.0f), hat (ticks, 1.0f);
    kick[0] = 1.0f;
    for (auto t : snareAt) snare[t] = 1.0f;
    s.lanes.push_back (lane (Piece::Kick, Limb::RightFoot, kick));
    s.lanes.push_back (lane (Piece::Snare, Limb::LeftHand, snare));
    s.lanes.push_back (lane (Piece::ClosedHat, Limb::RightHand, hat));
    s.reach = { Piece::OpenHat, Piece::LowTom, Piece::FloorTom };
    return s;
}
StyleDef rock() { return style (4, 4, 16, 16, { 4, 12 }); }

PersonaDef with (std::vector<PersonaElement> els)
{
    PersonaDef p;
    p.id = "pulse";
    p.displayName = "Pulse";
    for (auto& e : els)
    {
        Element w;
        w.element = std::move (e);
        p.personality.push_back (std::move (w));
    }
    return p;
}

PulseElement pulse (Piece piece, PulseElement::Mode mode, PulseElement::Where where)
{
    PulseElement p;
    p.piece = piece;
    p.mode = mode;
    p.where = where;
    return p;
}

std::set<std::uint16_t> ticksOf (const Bar& b, Piece p)
{
    std::set<std::uint16_t> t;
    for (const auto& e : b.groove)
        if (e.piece == p) t.insert (e.tick);
    return t;
}
using M = PulseElement::Mode;
using W = PulseElement::Where;
} // namespace

TEST_CASE ("a Pulse skips a piece on the backbeat, on beat 3, or keeps one piece alone", "[pulse]")
{
    const auto plain = composeBar (rock(), with ({}), 0.8f, 7);
    REQUIRE (ticksOf (plain, Piece::ClosedHat).count (4));

    const auto offBack = composeBar (rock(), with ({ pulse (Piece::ClosedHat, M::Skip, W::Backbeat) }), 0.8f, 7);
    CHECK_FALSE (ticksOf (offBack, Piece::ClosedHat).count (4));
    CHECK_FALSE (ticksOf (offBack, Piece::ClosedHat).count (12));
    CHECK (ticksOf (offBack, Piece::ClosedHat).count (2)); // only there
    CHECK (ticksOf (offBack, Piece::Snare) == ticksOf (plain, Piece::Snare));

    auto three = style (4, 4, 16, 16, { 4, 8, 12 });
    const auto noThree = composeBar (
        three, with ({ pulse (Piece::Kick, M::Skip, W::Beat3), pulse (Piece::Snare, M::Skip, W::Beat3) }), 0.8f, 7);
    CHECK_FALSE (ticksOf (noThree, Piece::Snare).count (8));
    CHECK (ticksOf (noThree, Piece::Snare).count (4));

    const auto kickOnly = composeBar (rock(), with ({ pulse (Piece::Kick, M::Keep, W::All) }), 0.8f, 7);
    REQUIRE_FALSE (kickOnly.groove.empty());
    for (const auto& e : kickOnly.groove) CHECK (e.piece == Piece::Kick);
}

TEST_CASE ("a Pulse adds a piece on every beat or between them, never twice on one tick", "[pulse]")
{
    const auto disco = composeBar (
        rock(), with ({ pulse (Piece::Kick, M::Add, W::Beats), pulse (Piece::OpenHat, M::Add, W::Offbeats) }), 0.8f, 7);
    CHECK (ticksOf (disco, Piece::Kick) == std::set<std::uint16_t>{ 0, 4, 8, 12 });
    CHECK (ticksOf (disco, Piece::OpenHat) == std::set<std::uint16_t>{ 2, 6, 10, 14 });
    std::size_t kicksOnZero = 0;
    for (const auto& e : disco.groove) kicksOnZero += e.piece == Piece::Kick && e.tick == 0 ? 1 : 0;
    CHECK (kicksOnZero == 1);
    // The hand opens the hat where it adds it: no closed hat on the same tick.
    CHECK_FALSE (ticksOf (disco, Piece::ClosedHat).count (2));
}

TEST_CASE ("a Pulse follows the host meter: 7/8 by its groups, a shuffle on its triplets", "[pulse]")
{
    // 7/8 at 16ths (14 cells) grouped 2+2+3: the beats are the group heads, the off-beats the
    // other eighths.
    const auto seven = style (7, 8, 16, 14, { 4 }, std::vector<std::uint8_t>{ 2, 2, 3 });
    const auto s = composeBar (
        seven, with ({ pulse (Piece::Kick, M::Add, W::Beats), pulse (Piece::OpenHat, M::Add, W::Offbeats) }), 0.8f, 7);
    CHECK (ticksOf (s, Piece::Kick) == std::set<std::uint16_t>{ 0, 4, 8 });
    CHECK (ticksOf (s, Piece::OpenHat) == std::set<std::uint16_t>{ 2, 6, 10, 12 });
    const auto back = composeBar (seven, with ({ pulse (Piece::ClosedHat, M::Skip, W::Backbeat) }), 0.8f, 7);
    CHECK_FALSE (ticksOf (back, Piece::ClosedHat).count (4));
    CHECK (ticksOf (back, Piece::ClosedHat).count (8));

    // A 12-cell shuffle bar: the off-beat is the last triplet of each beat.
    const auto shuffle = style (4, 4, 12, 12, { 3, 9 });
    const auto sh = composeBar (shuffle, with ({ pulse (Piece::OpenHat, M::Add, W::Offbeats) }), 0.8f, 7);
    CHECK (ticksOf (sh, Piece::OpenHat) == std::set<std::uint16_t>{ 2, 5, 8, 11 });
}

TEST_CASE ("a Pulse has the last word: an accent never puts back what it skipped", "[pulse]")
{
    AccentElement a;
    a.openHats = 1.0f;
    a.minPower = 0.0f;
    const auto opened = composeBar (rock(), with ({ a }), 0.9f, 3);
    REQUIRE_FALSE (ticksOf (opened, Piece::OpenHat).empty());
    const auto closed = composeBar (rock(), with ({ a, pulse (Piece::OpenHat, M::Skip, W::All) }), 0.9f, 3);
    CHECK (ticksOf (closed, Piece::OpenHat).empty());
}

TEST_CASE ("a leading hat opens the hi-hat on the stroke just before the backbeat", "[pulse][accent]")
{
    AccentElement a;
    a.leadingHats = 1.0f;
    a.minPower = 0.0f;
    const auto bar = composeBar (rock(), with ({ a }), 0.8f, 3);
    CHECK (ticksOf (bar, Piece::OpenHat) == std::set<std::uint16_t>{ 3, 11 }); // the cell before 4 and 12
    a.leadingHats = 0.0f;
    CHECK (ticksOf (composeBar (rock(), with ({ a }), 0.8f, 3), Piece::OpenHat).empty());
    // Written back by the drummer's file.
    auto p = with ({ AccentElement{} });
    std::get<AccentElement> (p.personality[0].element).leadingHats = 0.4f;
    const auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (std::get<AccentElement> (std::get<PersonaDef> (back).personality[0].element).leadingHats == 0.4f);
}

TEST_CASE ("the gallop and the leading hat find a backbeat played as a rimshot or a cross-stick", "[pulse][accent]")
{
    for (const Piece back : { Piece::SnareRimshot, Piece::SideStick })
    {
        INFO ((int) back);
        auto s = rock();
        s.lanes[1].piece = back;
        AccentElement a;
        a.gallop = 1.0f;
        a.leadingHats = 1.0f;
        a.minPower = 0.0f;
        const auto bar = composeBar (s, with ({ a }), 0.8f, 3);
        CHECK (ticksOf (bar, Piece::Kick).count (3));
        CHECK (ticksOf (bar, Piece::OpenHat) == std::set<std::uint16_t>{ 3, 11 });
    }
}

TEST_CASE ("ghost notes may fall on the toms too", "[pulse][ghost]")
{
    GhostLayerElement g;
    g.density = 1.0f;
    const auto snareOnly = composeBar (rock(), with ({ g }), 0.8f, 5);
    for (const auto& e : snareOnly.groove) CHECK_FALSE ((e.piece == Piece::LowTom || e.piece == Piece::FloorTom));
    g.toms = 1.0f;
    const auto both = composeBar (rock(), with ({ g }), 0.8f, 5);
    int tomGhosts = 0, maxSnare = 0;
    for (const auto& e : both.groove)
        if (e.piece == Piece::Snare) maxSnare = std::max (maxSnare, (int) e.velocity);
    for (const auto& e : both.groove)
        if (e.piece == Piece::LowTom || e.piece == Piece::FloorTom)
        {
            ++tomGhosts;
            CHECK ((int) e.velocity < maxSnare / 2 + 10); // a ghost: well under the backbeat
        }
    CHECK (tomGhosts >= 3); // one a beat at full density
}

TEST_CASE ("Pulse and tom ghosts are read and written by the drummer's file", "[pulse][io]")
{
    const char* xml = R"(<PersonaDef schemaVersion="1" id="p" displayName="P" category="Generic">
      <Element kind="Pulse" enabled="true" frozen="false" piece="Kick" mode="add" where="beats" velocity="0.9"/>
      <Element kind="Pulse" enabled="true" frozen="false" piece="ClosedHat" mode="skip" where="backbeat"/>
      <Element kind="GhostLayer" enabled="true" frozen="false" density="0.4" syncopation="0.2" toms="0.5"/>
    </PersonaDef>)";
    auto r = loadPersonaXml (xml);
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    const auto& p = std::get<PersonaDef> (r);
    REQUIRE (p.personality.size() == 3);
    const auto* k = std::get_if<PulseElement> (&p.personality[0].element);
    REQUIRE (k != nullptr);
    CHECK (k->piece == Piece::Kick);
    CHECK (k->mode == M::Add);
    CHECK (k->where == W::Beats);
    CHECK (k->velocity == 0.9f);
    CHECK (std::get<GhostLayerElement> (p.personality[2].element).toms == 0.5f);
    const auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (personaToXml (std::get<PersonaDef> (back)) == personaToXml (p));

    // A stroke added everywhere, an unknown place or mode: refused.
    for (const char* bad :
         { R"(mode="add" where="all")", R"(mode="skip" where="somewhere")", R"(mode="twice" where="beats")" })
    {
        const std::string x =
            std::string (R"(<PersonaDef schemaVersion="1" id="p" displayName="P" category="Generic">)")
            + R"(<Element kind="Pulse" enabled="true" frozen="false" piece="Kick" )" + bad + "/></PersonaDef>";
        INFO (bad);
        CHECK (std::holds_alternative<LoadError> (loadPersonaXml (x)));
    }
}
