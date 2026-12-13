// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A drummer's signature, as its description promises it, shows in what it
// plays: Stew's chatty hi-hat, the linear players' hands that never strike
// with the feet. Synthetic styles test each rule alone; the shipped drummers
// are measured against a plain one (Marge) on the same style.

#include "dp_compose/compose.hpp"
#include "dp_model/io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

using namespace dp;

namespace
{
/**
 * A 4/4 16th rock beat: kick on 1 and 3, snare on 2 and 4, eighth hats.
 * @return the style.
 */
StyleDef rock()
{
    StyleDef s;
    s.id = "rk";
    s.timeSignature = { 4, 4 };
    s.subdivision = 16;
    const auto lane = [] (Piece p, const std::vector<int>& on) {
        Lane l;
        l.piece = p;
        l.limb = limbDefault (p);
        l.weights.assign (16, 0.0f);
        for (int t : on) l.weights[(std::size_t) t] = 1.0f;
        l.velocity = { 80, 90 };
        return l;
    };
    s.lanes = { lane (Piece::Kick, { 0, 8 }), lane (Piece::Snare, { 4, 12 }),
                lane (Piece::ClosedHat, { 0, 2, 4, 6, 8, 10, 12, 14 }) };
    return s;
}

/**
 * A drummer made of one element.
 * @param e the element.
 * @return the drummer.
 */
PersonaDef with (PersonaElement e)
{
    PersonaDef p;
    Element el;
    el.element = std::move (e);
    p.personality.push_back (el);
    return p;
}

/**
 * Every event of `bars` bars.
 * @param s the style.
 * @param p the drummer.
 * @param bars how many seeds.
 * @return the events.
 */
std::vector<Event> played (const StyleDef& s, const PersonaDef& p, int bars = 64, float power = 0.8f)
{
    std::vector<Event> all;
    for (std::uint64_t seed = 0; seed < (std::uint64_t) bars; ++seed)
        for (const auto& e : composeBar (s, p, power, seed).groove) all.push_back (e);
    return all;
}

int count (const std::vector<Event>& ev, std::initializer_list<Piece> ps)
{
    return (int) std::count_if (ev.begin(), ev.end(),
                                [&] (const Event& e) { return std::find (ps.begin(), ps.end(), e.piece) != ps.end(); });
}

/**
 * Of the bar's kick and snare strokes, the share that a hi-hat or ride stroke
 * doubles on the same tick (0 = fully linear).
 * @param s the style.
 * @param p the drummer.
 * @return the share.
 */
float overlap (const StyleDef& s, const PersonaDef& p)
{
    int hits = 0, doubled = 0;
    for (std::uint64_t seed = 0; seed < 64; ++seed)
    {
        const auto g = composeBar (s, p, 0.8f, seed).groove;
        std::set<int> cymbal;
        for (const auto& e : g)
            if (e.piece == Piece::ClosedHat || e.piece == Piece::OpenHat || e.piece == Piece::Ride)
                cymbal.insert (e.tick);
        for (const auto& e : g)
            if (e.piece == Piece::Kick || e.piece == Piece::Snare)
            {
                ++hits;
                doubled += cymbal.count (e.tick) ? 1 : 0;
            }
    }
    return hits ? (float) doubled / (float) hits : 0.0f;
}

std::string assetText (const std::string& rel)
{
    std::ifstream f (std::string (DP_ASSETS_XML_DIR) + "/" + rel);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
StyleDef shippedStyle (const std::string& stem)
{ return std::get<StyleDef> (loadStyleXml (assetText ("styles/" + stem + ".xml"))); }
PersonaDef shippedDrummer (const std::string& stem)
{ return std::get<PersonaDef> (loadPersonaXml (assetText ("personas/" + stem + ".xml"))); }
} // namespace

TEST_CASE ("a chatty hi-hat slips sixteenths between its eighths, and opens some", "[signature][chatter]")
{
    AccentElement a;
    a.minPower = 0.0f;
    a.hatChatter = 1.0f;
    const auto plain = played (rock(), PersonaDef{});
    const auto chatty = played (rock(), with (a));
    CHECK (count (chatty, { Piece::ClosedHat, Piece::HalfOpenHat }) > count (plain, { Piece::ClosedHat }) * 5 / 4);
    for (const auto& e : chatty)
        if ((e.piece == Piece::ClosedHat || e.piece == Piece::HalfOpenHat) && e.tick % 2 == 1)
        {
            CHECK (e.limb == Limb::RightHand);
            CHECK (e.velocity < 90); // a slip, softer than the time
        }
    // The slips it opens open half way (a kit without a half-open hat plays them open).
    CHECK (count (chatty, { Piece::HalfOpenHat }) > 0);
    CHECK (count (chatty, { Piece::OpenHat }) == count (plain, { Piece::OpenHat }));
    // No dose: nothing added.
    CHECK (count (played (rock(), with (AccentElement{})), { Piece::ClosedHat })
           == count (plain, { Piece::ClosedHat }));
}

TEST_CASE ("a linear drummer's hands leave the ticks its kick and snare strike", "[signature][linear]")
{
    LinearElement full;
    full.amount = 1.0f;
    CHECK (overlap (rock(), PersonaDef{}) == 1.0f); // every kick and snare under a hat
    CHECK (overlap (rock(), with (full)) == 0.0f);
    LinearElement half;
    half.amount = 0.5f;
    const float h = overlap (rock(), with (half));
    CHECK (h > 0.2f);
    CHECK (h < 0.8f);
    // The kick and the snare themselves are never touched.
    CHECK (count (played (rock(), with (full)), { Piece::Kick, Piece::Snare })
           == count (played (rock(), PersonaDef{}), { Piece::Kick, Piece::Snare }));
}

TEST_CASE ("the drummer file round-trips the chatter and the linear habit", "[signature][io]")
{
    AccentElement a;
    a.hatChatter = 0.6f;
    PersonaDef p = with (a);
    LinearElement l;
    l.amount = 0.7f;
    Element el;
    el.element = l;
    p.personality.push_back (el);
    const auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    const auto& q = std::get<PersonaDef> (back);
    REQUIRE (q.personality.size() == 2);
    CHECK (std::get<AccentElement> (q.personality[0].element).hatChatter == 0.6f);
    CHECK (std::get<LinearElement> (q.personality[1].element).amount == 0.7f);
}

TEST_CASE ("shipped library: the chatty hi-hats (Stew, Cleo) talk more than a plain drummer's", "[signature][assets]")
{
    for (const char* s : { "basic_rock", "reggae", "eighth_rock" })
        for (const char* d : { "stew", "cleo" })
        {
            INFO (s << " x " << d);
            const auto st = shippedStyle (s);
            const int chatty = count (played (st, shippedDrummer (d)), { Piece::ClosedHat, Piece::OpenHat });
            const int marge = count (played (st, shippedDrummer ("marge")), { Piece::ClosedHat, Piece::OpenHat });
            CHECK (chatty > marge * 6 / 5);
        }
}

TEST_CASE ("shipped library: Kai plays a sparse hi-hat", "[signature][assets]")
{
    const auto st = shippedStyle ("basic_rock");
    const int kai = count (played (st, shippedDrummer ("kai")), { Piece::ClosedHat, Piece::OpenHat });
    const int marge = count (played (st, shippedDrummer ("marge")), { Piece::ClosedHat, Piece::OpenHat });
    CHECK (kai * 3 < marge * 2); // a sparse hat: well under a plain drummer's
}

TEST_CASE ("shipped library: the linear drummers play hands and feet apart", "[signature][assets]")
{
    for (const char* s : { "modern_funk", "basic_rock" })
        for (const char* d : { "clyde", "nyx", "sess" })
        {
            INFO (s << " x " << d);
            const auto st = shippedStyle (s);
            CHECK (overlap (st, shippedDrummer (d)) < overlap (st, shippedDrummer ("marge")) * 0.6f);
        }
}
