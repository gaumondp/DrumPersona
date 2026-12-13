// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The Cross habit: the time hand plays even strokes against the host meter's beats (a
// polyrhythm) while the kick and the snare keep the meter. Synthetic styles, so the rule is
// tested alone.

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

/** A 4/4 style of `ticks` cells: a kick on 0, a snare on the backbeat, a closed hat everywhere. */
StyleDef style (std::uint16_t subdivision, std::uint16_t ticks)
{
    StyleDef s;
    s.id = "cross";
    s.displayName = "Cross";
    s.subdivision = subdivision;
    s.timeSignature = { 4, 4 };
    std::vector<float> kick (ticks, 0.0f), snare (ticks, 0.0f), hat (ticks, 1.0f);
    kick[0] = 1.0f;
    snare[ticks / 4] = snare[3 * ticks / 4] = 1.0f;
    s.lanes.push_back (lane (Piece::Kick, Limb::RightFoot, kick));
    s.lanes.push_back (lane (Piece::Snare, Limb::LeftHand, snare));
    s.lanes.push_back (lane (Piece::ClosedHat, Limb::RightHand, hat));
    return s;
}

PersonaDef crossing (std::uint8_t strokes)
{
    PersonaDef p;
    p.id = "cross";
    p.displayName = "Cross";
    CrossElement c;
    c.strokes = strokes;
    Element w;
    w.element = c;
    p.personality.push_back (w);
    return p;
}

std::set<std::uint16_t> ticksOf (const Bar& b, Piece p)
{
    std::set<std::uint16_t> t;
    for (const auto& e : b.groove)
        if (e.piece == p) t.insert (e.tick);
    return t;
}
} // namespace

TEST_CASE ("a Cross puts the time hand on even strokes against the beat; kick and snare keep the meter", "[cross]")
{
    // A triplet grid (12 cells in 4/4): six strokes are quarter-note triplets, three against two.
    const auto triplets = style (12, 12);
    const auto plain = composeBar (triplets, PersonaDef{}, 0.8f, 7);
    const auto six = composeBar (triplets, crossing (6), 0.8f, 7);
    CHECK (ticksOf (six, Piece::ClosedHat) == std::set<std::uint16_t>{ 0, 2, 4, 6, 8, 10 });
    CHECK (ticksOf (six, Piece::Kick) == ticksOf (plain, Piece::Kick));
    CHECK (ticksOf (six, Piece::Snare) == ticksOf (plain, Piece::Snare));
    // Three strokes: half-note triplets, three against four.
    CHECK (ticksOf (composeBar (triplets, crossing (3), 0.8f, 7), Piece::ClosedHat)
           == std::set<std::uint16_t>{ 0, 4, 8 });
    // The first stroke of the cycle is the accent.
    int first = 0, loudestOther = 0;
    for (const auto& e : six.groove)
        if (e.piece == Piece::ClosedHat)
        {
            if (e.tick == 0)
                first = e.velocity;
            else
                loudestOther = std::max (loudestOther, (int) e.velocity);
        }
    CHECK (first > loudestOther);
}

TEST_CASE ("on a grid the bar does not divide, a Cross plays a three-cell figure from each bar line", "[cross]")
{
    // 16 sixteenths do not split in six: dotted eighths from the downbeat, again on the next bar.
    const auto six = composeBar (style (16, 16), crossing (6), 0.8f, 7);
    CHECK (ticksOf (six, Piece::ClosedHat) == std::set<std::uint16_t>{ 0, 3, 6, 9, 12, 15 });
}

TEST_CASE ("a Cross reads and writes as an element", "[cross]")
{
    auto r = loadPersonaXml (R"(<PersonaDef schemaVersion="1" id="c" displayName="C" category="Generic">
      <Element kind="Cross" enabled="true" frozen="false" strokes="6"/>
    </PersonaDef>)");
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    const auto& p = std::get<PersonaDef> (r);
    REQUIRE (p.personality.size() == 1);
    CHECK (std::get<CrossElement> (p.personality[0].element).strokes == 6);
    const auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (personaToXml (std::get<PersonaDef> (back)) == personaToXml (p));
    // Fewer than two strokes is no cross.
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (R"(<PersonaDef schemaVersion="1" id="c"
      displayName="C" category="Generic"><Element kind="Cross" strokes="1"/></PersonaDef>)")));
}
