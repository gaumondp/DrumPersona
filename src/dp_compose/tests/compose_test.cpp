// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "dp_compose/compose.hpp"
#include "dp_compose/fill.hpp"
#include "dp_compose/grid.hpp"
#include "dp_compose/rng.hpp"
#include "dp_model/io.hpp"
#include "dp_model/song_structure.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <numeric>
#include <set>
#include <sstream>
#include <string>

using namespace dp;

namespace
{
std::string slurp (const std::string& path)
{
    std::ifstream f (path);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
std::string dir()
{
#ifdef DP_ASSETS_XML_DIR
    return DP_ASSETS_XML_DIR;
#else
    return "assets-xml";
#endif
}
StyleDef style (const std::string& id)
{
    auto r = loadStyleXml (slurp (dir() + "/styles/" + id + ".xml"));
    return std::get<StyleDef> (r);
}
PersonaDef persona (const std::string& id)
{
    auto r = loadPersonaXml (slurp (dir() + "/personas/" + id + ".xml"));
    return std::get<PersonaDef> (r);
}
} // namespace

TEST_CASE ("Rng is deterministic for a given seed", "[compose]")
{
    Rng a (123), b (123), c (456);
    for (int i = 0; i < 100; ++i)
    {
        auto x = a.nextU32();
        REQUIRE (x == b.nextU32());
    }
    // A different seed yields a different stream (overwhelmingly likely).
    REQUIRE (a.nextU32() != c.nextU32());
    // nextFloat stays in [0,1).
    Rng f (7);
    for (int i = 0; i < 1000; ++i)
    {
        float v = f.nextFloat();
        REQUIRE (v >= 0.0f);
        REQUIRE (v < 1.0f);
    }
}

TEST_CASE ("composeBar is reproducible (same inputs -> same bar)", "[compose]")
{
    auto s = style ("basic_rock");
    auto p = persona ("bolt");
    auto b1 = composeBar (s, p, 0.7f, 42);
    auto b2 = composeBar (s, p, 0.7f, 42);
    REQUIRE (b1.groove.size() == b2.groove.size());
    for (std::size_t i = 0; i < b1.groove.size(); ++i)
    {
        REQUIRE (b1.groove[i].tick == b2.groove[i].tick);
        REQUIRE (b1.groove[i].piece == b2.groove[i].piece);
        REQUIRE (b1.groove[i].velocity == b2.groove[i].velocity);
    }
}

TEST_CASE ("the STYLE drives the groove -- note counts differ markedly", "[compose]")
{
    auto p = persona ("bolt");
    // Average note count over several seeds, to compare behaviour not one roll.
    auto avg = [&] (const StyleDef& s) {
        std::size_t total = 0;
        for (std::uint64_t seed = 1; seed <= 20; ++seed) total += composeBar (s, p, 0.7f, seed).groove.size();
        return static_cast<double> (total) / 20.0;
    };
    const double rock = avg (style ("basic_rock"));
    const double afro = avg (style ("afrobeat"));
    // The two styles have very different densities; the engine must reflect it.
    INFO ("basic_rock avg=" << rock << " afrobeat avg=" << afro);
    REQUIRE (rock > 0.0);
    REQUIRE (afro > 0.0);
    REQUIRE (std::abs (rock - afro) > 2.0); // a clear, style-driven difference
}

TEST_CASE ("a weightier power raises velocity", "[compose]")
{
    auto s = style ("basic_rock");
    auto p = persona ("bolt");
    auto lowP = composeBar (s, p, 0.1f, 5);
    auto hiP = composeBar (s, p, 0.9f, 5);
    // Same seed/structure, higher power -> louder on average.
    auto meanVel = [] (const Bar& b) {
        if (b.groove.empty()) return 0.0;
        double t = 0;
        for (auto& e : b.groove) t += e.velocity;
        return t / b.groove.size();
    };
    REQUIRE (meanVel (hiP) > meanVel (lowP));
}

TEST_CASE ("applyPercLimit drops the quietest extensive percussion first", "[compose]")
{
    std::vector<Event> ev;
    auto mk = [] (Piece p, std::uint8_t v) {
        Event e;
        e.piece = p;
        e.velocity = v;
        return e;
    };
    ev.push_back (mk (Piece::Kick, 100));       // not extensive -> never dropped
    ev.push_back (mk (Piece::CongaHigh, 30));
    ev.push_back (mk (Piece::CongaLow, 90));
    ev.push_back (mk (Piece::Bongo, 20));
    applyPercLimit (ev, 0.5f); // keep 50% of 3 perc = 2 (drop the quietest: Bongo 20)
    std::size_t kick = 0, perc = 0;
    for (auto& e : ev)
    {
        if (e.piece == Piece::Kick)
            ++kick;
        else
            ++perc;
    }
    REQUIRE (kick == 1);
    REQUIRE (perc == 2);
    // The dropped one is the quietest (Bongo).
    for (auto& e : ev) REQUIRE (e.piece != Piece::Bongo);
}

TEST_CASE ("applyEdits: an edit owns its row at its tick and plays as the user's note", "[compose][edits]")
{
    auto ev = [] (std::uint16_t tick, Limb limb, Piece p, std::uint8_t vel) {
        Event e;
        e.tick = tick;
        e.limb = limb;
        e.piece = p;
        e.velocity = vel;
        return e;
    };
    auto lockedAt = [] (const Bar& bar, std::uint16_t tick, Piece p) -> const Event* {
        for (const auto& n : bar.locked)
            if (n.tick == tick && n.piece == p) return &n;
        return nullptr;
    };

    // The snare row at tick 4: the composed snare goes, the user's plays, marked as theirs.
    Bar a;
    a.groove.push_back (ev (4, Limb::LeftHand, Piece::Snare, 60));
    a.groove.push_back (ev (4, Limb::RightHand, Piece::ClosedHat, 70)); // another row: it stays
    a.groove.push_back (ev (0, Limb::RightFoot, Piece::Kick, 100));
    applyEdits (a, { NoteEdit{ 4, Piece::Snare, 120 } });
    REQUIRE (lockedAt (a, 4, Piece::Snare) != nullptr);
    CHECK (lockedAt (a, 4, Piece::Snare)->velocity == 120);
    CHECK (lockedAt (a, 4, Piece::Snare)->limb == Limb::LeftHand);
    CHECK (lockedAt (a, 4, Piece::Snare)->origin == NoteOrigin::Edit);
    CHECK (a.groove.size() == 2);

    // The hi-hat's openings share a row: an open hat replaces the closed one.
    Bar h;
    h.groove.push_back (ev (2, Limb::RightHand, Piece::ClosedHat, 70));
    applyEdits (h, { NoteEdit{ 2, Piece::OpenHat, 90 } });
    CHECK (h.groove.empty());
    CHECK (lockedAt (h, 2, Piece::OpenHat) != nullptr);

    // Kept silent: the row's notes at the tick go, nothing is added.
    Bar c;
    c.groove.push_back (ev (4, Limb::LeftHand, Piece::Snare, 90));
    applyEdits (c, { NoteEdit{ 4, Piece::Snare, 0 } });
    CHECK (c.groove.empty());
    CHECK (c.locked.empty());

    // A tom where the right hand plays the hat: the left hand takes it, the hat stays.
    Bar t;
    t.groove.push_back (ev (6, Limb::RightHand, Piece::ClosedHat, 70));
    applyEdits (t, { NoteEdit{ 6, Piece::FloorTom, 100 } });
    REQUIRE (lockedAt (t, 6, Piece::FloorTom) != nullptr);
    CHECK (lockedAt (t, 6, Piece::FloorTom)->limb != Limb::RightHand);
    CHECK (t.groove.size() == 1);

    // Both hands busy: the composed note of the piece's own hand gives way.
    Bar both;
    both.groove.push_back (ev (6, Limb::RightHand, Piece::ClosedHat, 70));
    both.groove.push_back (ev (6, Limb::LeftHand, Piece::Snare, 90));
    applyEdits (both, { NoteEdit{ 6, Piece::Crash1, 110 } }); // the crash: a right-hand piece
    REQUIRE (lockedAt (both, 6, Piece::Crash1) != nullptr);
    const auto crashLimb = lockedAt (both, 6, Piece::Crash1)->limb;
    CHECK (both.groove.size() == 1);
    for (const auto& n : both.groove) CHECK (n.limb != crashLimb);

    // Applied again (a recomposed bar): the same result.
    Bar again = a;
    applyEdits (again, { NoteEdit{ 4, Piece::Snare, 120 } });
    CHECK (again.locked.size() == a.locked.size());
}

TEST_CASE ("a Soundless persona produces zero notes", "[compose]")
{
    auto st = style ("basic_rock");
    auto sl = persona ("soundless");
    REQUIRE (sl.soundless);
    for (std::uint64_t seed : { 1ull, 7ull, 42ull, 1000ull })
    {
        auto bar = composeBar (st, sl, 1.0f, seed); // full power, still silent
        REQUIRE (bar.groove.empty());
    }
    // Section composition is silent too.
    auto bar = composeBarInSection (st, applyMoods (sl, {}, SectionKind::Chorus), 1.0f, 5);
    REQUIRE (bar.groove.empty());
}

TEST_CASE ("styleCapacity is the lane + fill pieces", "[compose]")
{
    auto st = style ("basic_rock");
    const auto cap = styleCapacity (st);
    REQUIRE (! cap.empty());
    // Every lane piece is in the capacity.
    for (const auto& lane : st.lanes) REQUIRE (cap.count (lane.piece) == 1);
    // Every fill piece too.
    for (const auto& p : st.fillRules.pieces) REQUIRE (cap.count (p) == 1);
}

TEST_CASE ("generation never voices a piece outside what the drummer may play in the style", "[compose]")
{
    // Compose many bars across styles/personas; no event may fall outside the
    // style's capacity plus the crash and hat foot every kit has -- the
    // generation-time musical-sense gate.
    for (const char* sid : { "basic_rock", "afrobeat", "modern_metal" })
    {
        auto st = style (sid);
        auto pe = persona ("marge");
        const auto cap = gestureCapacity (st);
        for (std::uint64_t seed = 0; seed < 32; ++seed)
        {
            auto bar = composeBar (st, pe, 0.8f, seed);
            for (const auto& ev : bar.groove) REQUIRE (cap.count (ev.piece) == 1);
        }
    }
}

TEST_CASE ("styleSupportsMeter: own + declared signatures", "[compose]")
{
    auto st = style ("basic_rock"); // 4/4
    REQUIRE (styleSupportsMeter (st, 4, 4));
    REQUIRE_FALSE (styleSupportsMeter (st, 7, 8)); // not declared -> fallback territory
}

TEST_CASE ("composeNeutralBar: sober grid on the host meter, style voices only", "[compose]")
{
    auto st = style ("basic_rock");
    const auto cap = styleCapacity (st);

    // 7/8 [2,2,3]: a neutral bar with a kick on the downbeat, a snare on the
    // 2nd accent, and a light hat on each of the 3 accents. Deterministic.
    const std::vector<std::uint8_t> g{ 2, 2, 3 };
    auto a = composeNeutralBar (st, 0.7f, 5, 7, 8, &g);
    auto b = composeNeutralBar (st, 0.7f, 5, 7, 8, &g);
    REQUIRE (! a.groove.empty());
    REQUIRE (a.groove.size() == b.groove.size()); // deterministic

    // Every voice is within the style capacity (fallback never invents a voice).
    for (const auto& ev : a.groove) REQUIRE (cap.count (ev.piece) == 1);
    // A kick exists on tick 0 (downbeat).
    bool kickAt0 = false;
    for (const auto& ev : a.groove)
        if (ev.tick == 0 && ev.piece == Piece::Kick) kickAt0 = true;
    REQUIRE (kickAt0);

    // An asymmetric meter with NO grouping (the host never gives one) falls
    // back to 2+2+3 -- a sober valid 7/8, never silence (AGENTS.md).
    auto noGroup = composeNeutralBar (st, 0.7f, 5, 7, 8, nullptr);
    REQUIRE (! noGroup.groove.empty());
    std::set<std::uint16_t> hatTicks;
    for (const auto& ev : noGroup.groove)
        if (ev.piece == Piece::ClosedHat || ev.piece == Piece::Ride) hatTicks.insert (ev.tick);
    REQUIRE (hatTicks == std::set<std::uint16_t>{ 0, 4, 8 }); // 7/8 @16: groups of 2+2+3 eighths
}

TEST_CASE ("TomRedirect moves the hat onto a tom above the power threshold", "[compose][toms]")
{
    auto s = style ("basic_rock");
    PersonaDef p;
    p.id = "tr";
    p.displayName = "TR";
    TomRedirectElement tr;
    tr.from = TomRedirectElement::From::Hat;
    tr.toTom = Piece::FloorTom;
    tr.threshold = 0.5f;
    Element e;
    e.element = tr;
    p.personality.push_back (e);

    auto lowP = composeBar (s, p, 0.2f, 7);   // below threshold -> hats stay
    auto hiP = composeBar (s, p, 0.9f, 7);   // above -> hats become floor tom
    auto countFloor = [] (const Bar& b) {
        int n = 0;
        for (const auto& ev : b.groove)
            if (ev.piece == Piece::FloorTom) ++n;
        return n;
    };
    auto countHat = [] (const Bar& b) {
        int n = 0;
        for (const auto& ev : b.groove)
            if (ev.piece == Piece::ClosedHat) ++n;
        return n;
    };
    REQUIRE (countHat (lowP) > 0);
    REQUIRE (countFloor (lowP) == 0);
    REQUIRE (countFloor (hiP) > 0);
    REQUIRE (countHat (hiP) == 0);
}

TEST_CASE ("TomPattern roll weaves extra toms into the groove", "[compose][toms]")
{
    auto s = style ("basic_rock");
    PersonaDef bare;
    bare.id = "a";
    bare.displayName = "A";
    PersonaDef rolled;
    rolled.id = "b";
    rolled.displayName = "B";
    TomPatternElement tg;
    tg.priority = 5;
    tg.roll = 0.8f;
    tg.amount = 0.5f;
    Element e;
    e.element = tg;
    rolled.personality.push_back (e);

    auto isTom = [] (Piece p) {
        return p == Piece::HighTom || p == Piece::HighMidTom || p == Piece::LowMidTom || p == Piece::LowTom
            || p == Piece::FloorTom || p == Piece::LowFloorTom;
    };
    auto toms = [&] (const Bar& b) {
        int n = 0;
        for (const auto& ev : b.groove)
            if (isTom (ev.piece)) ++n;
        return n;
    };
    auto plain = composeBar (s, bare, 0.7f, 11);
    auto withRoll = composeBar (s, rolled, 0.7f, 11);
    REQUIRE (toms (withRoll) > toms (plain)); // roll added tom hits
}

TEST_CASE ("a percussionist plays its hand percussion in any style; a drummer only where the style has it",
           "[compose][percussion]")
{
    auto s = style ("bossa_nova"); // no claves, no congas in the style
    TomPatternElement tg;
    tg.priority = 4;
    tg.pattern = { { 0, Piece::Claves }, { 2, Piece::CongaHigh }, { 6, Piece::CongaLow } };
    Element e;
    e.element = tg;
    PersonaDef drummer;
    drummer.id = "d";
    drummer.displayName = "D";
    drummer.personality.push_back (e);
    PersonaDef percu = drummer;
    percu.percussionist = true;
    const auto perc = [] (const Bar& b) {
        int n = 0;
        for (const auto& ev : b.groove)
            if (isExtensivePercussion (ev.piece)) ++n;
        return n;
    };
    CHECK (perc (composeBar (s, drummer, 0.7f, 3)) == 0); // a pattern plays on the style's own voices
    const auto played = composeBar (s, percu, 0.7f, 3);
    CHECK (perc (played) == 3); // the percussionist's own
    for (const auto& ev : played.groove) CHECK (isPercussionistPiece (ev.piece)); // the drums stay the drummer's
    CHECK (playerCapacity (s, percu).count (Piece::Claves));
    CHECK_FALSE (playerCapacity (s, drummer).count (Piece::Claves));
}

namespace
{
/** A percussionist with a clave on beats 1 and 4 (certain) and maracas on every 16th (optional). */
PersonaDef lanePercussionist()
{
    PersonaDef p;
    p.id = "pl";
    p.displayName = "PL";
    p.percussionist = true;
    p.energy = 1.0f;
    Lane clave;
    clave.piece = Piece::Claves;
    clave.limb = Limb::LeftHand;
    clave.velocity = { 90, 90 };
    clave.weights.assign (16, 0.0f);
    clave.weights[0] = clave.weights[12] = 1.0f;
    Lane shaker;
    shaker.piece = Piece::Maracas;
    shaker.limb = Limb::RightHand;
    shaker.velocity = { 60, 80 };
    shaker.weights.assign (16, 0.25f);
    p.percussion.lanes = { clave, shaker };
    Lane roll;
    roll.piece = Piece::CongaHigh;
    roll.limb = Limb::RightHand;
    roll.velocity = { 70, 110 };
    roll.weights.assign (16, 1.0f);
    p.percussion.fill = { roll };
    return p;
}

int countOf (const std::vector<Event>& events, Piece piece)
{
    return (int) std::count_if (events.begin(), events.end(), [piece] (const Event& e) { return e.piece == piece; });
}
} // namespace

TEST_CASE ("Power makes a percussionist busier: its optional cells come in, its certain ones always play",
           "[compose][percussion]")
{
    const auto s = style ("bossa_nova");
    const auto p = lanePercussionist();
    const auto shakers = [&] (float power) {
        int n = 0;
        for (std::uint64_t seed = 0; seed < 64; ++seed)
            n += countOf (composeBar (s, p, power, seed).groove, Piece::Maracas);
        return n;
    };
    const int low = shakers (0.3f), mid = shakers (0.6f), full = shakers (1.0f);
    CHECK (low < mid);
    CHECK (mid < full);
    CHECK (full > 3 * mid); // energy 1: about four times the optional cells at full power
    for (const float power : { 0.1f, 0.6f, 1.0f })
        CHECK (countOf (composeBar (s, p, power, 5).groove, Piece::Claves) == 2);
}

TEST_CASE ("a lane's variant whose strokes fall between the grid's ticks is not drawn there",
           "[compose][percussion][grid]")
{
    // 12 steps a quarter: a variant in sixteenths (every 3rd step, a chaugun) and one in triplet
    // eighths (every 4th step, a tigun). Each grid holds one of them: the other is not drawn.
    auto p = lanePercussionist();
    p.percussion.stepsPerBeat = 12;
    Lane dayan;
    dayan.piece = Piece::HandDrum1Open;
    dayan.limb = Limb::Percussion;
    dayan.velocity = { 90, 90 };
    dayan.weights.assign (48, 0.0f);
    Lane::Variant sixteenths{ "Chaugun", 1.0f, std::vector<float> (48, 0.0f) },
        triplets{ "Tigun", 1.0f, std::vector<float> (48, 0.0f) };
    Lane::Variant eighths{ "Dugun", 1.0f, std::vector<float> (48, 0.0f) };
    for (std::size_t k = 0; k < 48; k += 3) sixteenths.weights[k] = 1.0f;
    for (std::size_t k = 0; k < 48; k += 4) triplets.weights[k] = 1.0f;
    for (std::size_t k = 0; k < 48; k += 6) eighths.weights[k] = 1.0f;
    dayan.variants = { sixteenths, triplets, eighths };
    p.percussion.lanes = { dayan };
    const auto strokes = [&] (const StyleDef& s) {
        std::set<int> counts;
        for (std::uint64_t seed = 0; seed < 40; ++seed)
            counts.insert (countOf (composeBar (s, p, 0.6f, seed).groove, Piece::HandDrum1Open));
        return counts;
    };
    // 16 ticks: the sixteenths and the eighths, never the triplets (they would play uneven).
    CHECK (strokes (style ("basic_rock")) == std::set<int>{ 8, 16 });
    // 12 ticks (triplet eighths): the triplets, and the eighths swung as a shuffle plays them; the
    // sixteenths would fall two on one tick.
    CHECK (strokes (style ("blues_shuffle")) == std::set<int>{ 8, 12 });
}

TEST_CASE ("a percussionist's lanes follow the host meter: a 3/4 bar takes the first three beats",
           "[compose][percussion][meter]")
{
    auto s = style ("jazz_waltz");
    REQUIRE (s.timeSignature.first == 3);
    const auto p = lanePercussionist();
    const auto b = composeBar (s, p, 1.0f, 2);
    CHECK (countOf (b.groove, Piece::Claves) == 1); // beat 1 only: beat 4 is past a 3/4 bar
    for (const auto& e : b.groove) CHECK (e.tick < barTicks (s));
}

TEST_CASE ("a percussionist plays its lanes written for the host meter when it has them",
           "[compose][percussion][meter]")
{
    auto p = lanePercussionist();
    PersonaDef::PercussionPart::MeterPart nine;
    nine.sig = { 9, 8 };
    Lane dum;
    dum.piece = Piece::HandDrum1Bass;
    dum.limb = Limb::Percussion;
    dum.velocity = { 90, 90 };
    dum.weights.assign (18, 0.0f); // 9/8 at 4 steps a quarter: two steps an eighth
    dum.weights[0] = dum.weights[4] = 1.0f;
    nine.lanes = { dum };
    p.percussion.meters = { nine };

    const auto s98 = style ("prog_9_8");
    REQUIRE (s98.timeSignature == std::make_pair<std::uint8_t, std::uint8_t> (9, 8));
    const auto b = composeBar (s98, p, 0.7f, 3);
    CHECK (countOf (b.groove, Piece::HandDrum1Bass) == 2);
    CHECK (countOf (b.groove, Piece::Claves) == 0); // the 9/8 lanes replace the default ones
    const auto ticksPerStep = barTicks (s98) / 18;
    for (const auto& e : b.groove)
        if (e.piece == Piece::HandDrum1Bass) CHECK ((e.tick == 0 || e.tick == 4 * ticksPerStep));

    // Another meter plays the default lanes.
    const auto b44 = composeBar (style ("bossa_nova"), p, 0.7f, 3);
    CHECK (countOf (b44.groove, Piece::Claves) == 2);
    CHECK (countOf (b44.groove, Piece::HandDrum1Bass) == 0);
}

TEST_CASE ("a percussionist's lanes pick the variant of the same name together, one rhythm a bar",
           "[compose][percussion]")
{
    auto p = lanePercussionist();
    Lane dum, tek;
    dum.piece = Piece::HandDrum1Bass;
    tek.piece = Piece::HandDrum1Open;
    for (auto* l : { &dum, &tek })
    {
        l->limb = Limb::Percussion;
        l->velocity = { 90, 90 };
        l->weights.assign (16, 0.0f);
    }
    const auto with = [] (std::initializer_list<int> at) {
        std::vector<float> w (16, 0.0f);
        for (int i : at) w[(std::size_t) i] = 1.0f;
        return w;
    };
    dum.variants = { { "Maqsum", 1.0f, with ({ 0, 8 }) },
                     { "Baladi", 1.0f, with ({ 0, 2, 8 }) },
                     { "Saidi", 1.0f, with ({ 0, 6, 8 }) } };
    tek.variants = { { "Maqsum", 1.0f, with ({ 2, 6, 12 }) },
                     { "Baladi", 1.0f, with ({ 6, 12 }) },
                     { "Saidi", 1.0f, with ({ 2, 12 }) } };
    p.percussion.lanes = { dum, tek };
    std::set<int> rhythms;
    for (std::uint64_t seed = 0; seed < 64; ++seed)
    {
        const auto b = composeBar (style ("bossa_nova"), p, 0.7f, seed);
        std::set<std::uint16_t> d, t;
        for (const auto& e : b.groove) (e.piece == Piece::HandDrum1Bass ? d : t).insert (e.tick);
        std::vector<std::uint16_t> both;
        std::set_intersection (d.begin(), d.end(), t.begin(), t.end(), std::back_inserter (both));
        INFO ("seed " << seed);
        CHECK (both.empty()); // a doum and a tek of two different rhythms would meet
        rhythms.insert (std::accumulate (d.begin(), d.end(), 0)); // 8 maqsum, 10 baladi, 14 saidi
    }
    CHECK (rhythms.size() == 3); // and every rhythm comes up
}

TEST_CASE ("a percussionist's sixteenth grid lands on a ternary style's nearest ticks, never dropped",
           "[compose][percussion][meter]")
{
    auto p = lanePercussionist();
    Lane eighths;
    eighths.piece = Piece::HandDrum1Open;
    eighths.limb = Limb::Percussion;
    eighths.velocity = { 80, 80 };
    eighths.weights = { 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0 }; // the off-beat eighths
    p.percussion.lanes = { eighths };
    const auto s = style ("gospel_shout");
    REQUIRE (s.subdivision == 12); // 3 ticks a beat: an eighth falls between two ticks
    const auto b = composeBar (s, p, 0.7f, 1);
    std::vector<std::uint16_t> ticks;
    for (const auto& e : b.groove) ticks.push_back (e.tick);
    std::sort (ticks.begin(), ticks.end());
    CHECK (ticks == std::vector<std::uint16_t>{ 2, 5, 8, 11 }); // the swung eighth: the last triplet of each beat
}

TEST_CASE ("a percussionist's follow lanes play where the style's groove plays", "[compose][percussion][follow]")
{
    auto p = lanePercussionist();
    Lane kickLane, offLane;
    kickLane.piece = Piece::CongaLow;
    offLane.piece = Piece::Bongo;
    for (auto* l : { &kickLane, &offLane })
    {
        l->limb = Limb::Percussion;
        l->velocity = { 90, 90 };
    }
    kickLane.follow = Lane::Follow::Kick;
    offLane.follow = Lane::Follow::Offbeat;
    p.percussion.lanes = { kickLane, offLane };

    const auto ticksOf = [] (const Bar& b, Piece piece) {
        std::set<std::uint16_t> t;
        for (const auto& e : b.groove)
            if (e.piece == piece) t.insert (e.tick);
        return t;
    };
    const auto styleKicks = [] (const StyleDef& s) {
        std::set<std::uint16_t> t;
        for (const auto& l : s.lanes)
            if (l.piece == Piece::Kick)
                for (std::size_t i = 0; i < l.weights.size(); ++i)
                    if (l.weights[i] >= 1.0f) t.insert ((std::uint16_t) i);
        return t;
    };
    // (mambo writes its own congas, which win: see the next test)
    for (const char* stem : { "basic_rock", "four_on_the_floor", "reggae" })
    {
        INFO (stem);
        const auto s = style (stem);
        const auto b = composeBar (s, p, 0.7f, 5);
        const auto congas = ticksOf (b, Piece::CongaLow);
        for (const auto t : styleKicks (s)) CHECK (congas.count (t) == 1); // every certain kick, on the conga
        for (const auto t : ticksOf (b, Piece::Bongo))
        {
            CHECK (styleKicks (s).count (t) == 0); // the off-beat lane leaves the kick alone
            CHECK (t % (barTicks (s) / s.timeSignature.first) != 0); // and the beats
        }
    }
    // Two styles with different kicks: two different conga parts.
    CHECK (ticksOf (composeBar (style ("basic_rock"), p, 0.7f, 5), Piece::CongaLow)
           != ticksOf (composeBar (style ("four_on_the_floor"), p, 0.7f, 5), Piece::CongaLow));
}

TEST_CASE ("an off-beat follow lane still plays the half-beats over a groove with no free off-beat",
           "[compose][percussion][follow]")
{
    StyleDef s = style ("basic_rock");
    s.lanes.clear();
    Lane kick;
    kick.piece = Piece::Kick;
    kick.limb = Limb::RightFoot;
    kick.weights.assign (barTicks (s), 1.0f); // a kick on every cell: no stroke is free
    s.lanes.push_back (kick);
    Lane off;
    off.piece = Piece::Bongo;
    off.limb = Limb::Percussion;
    off.follow = Lane::Follow::Offbeat;
    off.amount = 0.5f;
    const auto w = followWeights (off, s);
    const std::size_t beat = barTicks (s) / s.timeSignature.first;
    for (std::size_t i = 0; i < w.size(); ++i) CHECK (w[i] == (i % beat == beat / 2 ? 0.5f : 0.0f));
}

TEST_CASE ("a follow lane may take the drummer's accents, its rests, or another lane's strong strokes",
           "[compose][percussion][follow]")
{
    StyleDef s = style ("basic_rock");
    s.lanes.clear();
    const auto n = barTicks (s);
    Lane kick, snare;
    kick.piece = Piece::Kick;
    kick.limb = Limb::RightFoot;
    kick.weights.assign (n, 0.0f);
    kick.weights[0] = 1.0f;
    kick.weights[6] = 0.5f; // an optional kick: no accent
    snare.piece = Piece::Snare;
    snare.limb = Limb::LeftHand;
    snare.weights.assign (n, 0.0f);
    snare.weights[4] = 1.0f;
    s.lanes = { kick, snare };
    Lane f;
    f.piece = Piece::Cowbell;
    f.limb = Limb::Percussion;
    f.amount = 0.8f;
    f.follow = Lane::Follow::Accent;
    auto w = followWeights (f, s);
    for (std::size_t i = 0; i < n; ++i) CHECK (w[i] == (i == 0 || i == 4 ? 0.8f : 0.0f)); // the sure strokes only
    f.follow = Lane::Follow::Rest;
    w = followWeights (f, s);
    for (std::size_t i = 0; i < n; ++i)
        CHECK (w[i] == (i == 0 || i == 4 || i == 6 ? 0.0f : 0.8f)); // where it is silent

    // Feet on the strong palmas: a lane that follows an earlier lane of the part.
    auto p = lanePercussionist();
    Lane palmas, feet;
    palmas.piece = Piece::HandClap;
    palmas.limb = Limb::Percussion;
    palmas.weights.assign (16, 0.0f);
    palmas.weights[0] = palmas.weights[8] = 1.0f;  // the accents...
    palmas.weights[4] = palmas.weights[12] = 1.0f; // ...and the soft ones
    palmas.velProfile.assign (16, 0.4f);
    palmas.velProfile[0] = palmas.velProfile[8] = 1.0f;
    palmas.velocity = { 100, 100 };
    feet.piece = Piece::HandDrum1Bass;
    feet.limb = Limb::Percussion;
    feet.velocity = { 80, 80 };
    feet.follow = Lane::Follow::Lane;
    feet.followPiece = Piece::HandClap;
    feet.followMinVel = 80;
    p.percussion.lanes = { palmas, feet };
    const auto b = composeBar (style ("basic_rock"), p, 0.7f, 3);
    std::set<std::uint16_t> loud, stamps;
    for (const auto& e : b.groove)
    {
        if (e.piece == Piece::HandClap && e.velocity >= 80) loud.insert (e.tick);
        if (e.piece == Piece::HandDrum1Bass) stamps.insert (e.tick);
    }
    REQUIRE_FALSE (loud.empty());
    CHECK (stamps == loud); // on the strong palmas, never the soft ones
}

TEST_CASE ("a style's own percussion part wins over the percussionist's lane of the same piece",
           "[compose][percussion]")
{
    const auto mambo = style ("mambo");
    const auto p = lanePercussionist(); // claves on beats 1 and 4, maracas
    std::set<std::uint16_t> styleClave;
    for (const auto& l : mambo.lanes)
        if (l.piece == Piece::Claves)
            for (std::size_t i = 0; i < l.weights.size(); ++i)
                if (l.weights[i] >= 1.0f) styleClave.insert ((std::uint16_t) i);
    REQUIRE_FALSE (styleClave.empty());
    std::set<std::uint16_t> played;
    for (const auto& e : composeBar (mambo, p, 0.7f, 2).groove)
        if (e.piece == Piece::Claves) played.insert (e.tick);
    CHECK (played == styleClave); // the mambo's clave, not the player's own
}

TEST_CASE ("a percussionist fills with its own fill lanes, or does not fill", "[compose][percussion][fill]")
{
    const auto s = style ("bossa_nova");
    auto p = lanePercussionist();
    FillDials d{};
    const auto f = composeFill (s, p, 0.8f, 7, FillPowerProfile::Constant, d);
    REQUIRE_FALSE (f.events.empty());
    for (const auto& e : f.events)
    {
        CHECK (e.piece == Piece::CongaHigh);
        CHECK (e.tick >= f.startTick);
    }
    p.percussion.fill.clear();
    CHECK (composeFill (s, p, 0.8f, 7, FillPowerProfile::Constant, d).events.empty()); // the groove plays the whole bar
}

TEST_CASE ("endCrash=0 produces no crash anywhere in the fill", "[compose][fill][crash]")
{
    auto s = style ("basic_rock");
    PersonaDef p;
    p.id = "z";
    p.displayName = "Z"; // all fill dials default (endCrash default 1.0!)
    FillDials d{}; // start/end crash = 0, kickCymbal = 0, snareCrash = 0
    d.endCrash = 0.0f; // explicit
    bool anyCrash = false;
    for (std::uint64_t seed = 0; seed < 200; ++seed)
    {
        auto f = composeFill (s, p, 0.9f, seed, FillPowerProfile::Constant, d).events;
        for (const auto& ev : f)
            if (ev.piece == Piece::Crash1 || ev.piece == Piece::Crash2 || ev.piece == Piece::China
                || ev.piece == Piece::Splash)
                anyCrash = true;
    }
    REQUIRE_FALSE (anyCrash);
}

TEST_CASE ("Reduction keeps the full groove from 60% power up, then thins below", "[compose][power]")
{
    // Every shipped drummer that thins its groove (Reduction) must play the
    // whole groove in the upper part of the Power range: nothing is removed
    // or swapped to a cross-stick at 0.6, exactly as at 1.0 (velocities aside).
    // Below, it still thins progressively down to hats only.
    auto s = style ("basic_rock");
    auto strokes = [] (const Bar& b) {
        return std::count_if (b.groove.begin(), b.groove.end(),
                              [] (const Event& e) { return e.articulation != Articulation::Grace; });
    };
    auto sideSticks = [] (const Bar& b) {
        return std::count_if (b.groove.begin(), b.groove.end(),
                              [] (const Event& e) { return e.piece == Piece::SideStick; });
    };
    for (const char* id :
         { "simply", "bolt", "dash", "wilde", "marge", "rex", "boris", "vinnie", "jojo", "clyde", "cleo" })
    {
        PersonaDef p = persona (id);
        // Isolate the Reduction: drop the power-gated swaps that are not it,
        // and the escalation above 0.6 (energy 0), which only ever ADDS.
        p.energy = 0.0f;
        p.personality.erase (std::remove_if (p.personality.begin(), p.personality.end(),
                                             [] (const Element& e) {
                                                 return ! std::holds_alternative<ReductionElement> (e.element)
                                                     && ! std::holds_alternative<GhostLayerElement> (e.element);
                                             }),
                             p.personality.end());
        long full = 0, mid = 0, low = 0, midSticks = 0;
        for (std::uint64_t seed = 0; seed < 16; ++seed)
        {
            full += strokes (composeBar (s, p, 1.0f, seed));
            const auto m = composeBar (s, p, 0.6f, seed);
            mid += strokes (m);
            midSticks += sideSticks (m);
            low += strokes (composeBar (s, p, 0.05f, seed));
        }
        INFO (id);
        REQUIRE (mid == full); // nothing removed at 60%
        REQUIRE (midSticks == 0); // no cross-stick swap at 60%
        REQUIRE (low < full); // still thins at the bottom
    }
}

namespace
{
long strokesOver (const StyleDef& s, const PersonaDef& p, float power, int bars = 64)
{
    long n = 0;
    for (std::uint64_t seed = 0; seed < (std::uint64_t) bars; ++seed)
        for (const auto& e : composeBar (s, p, power, seed).groove)
            if (e.articulation != Articulation::Grace) ++n;
    return n;
}
PersonaDef withAccents (float energy)
{
    PersonaDef p;
    p.id = "acc";
    p.displayName = "Acc";
    p.energy = energy;
    AccentElement a;
    a.cymbals = 0.3f;
    a.openHats = 0.3f;
    a.extraKicks = 0.3f;
    a.trailingToms = 0.3f;
    a.minPower = 0.4f;
    Element e;
    e.element = a;
    p.personality.push_back (e);
    GhostLayerElement g;
    g.density = 0.25f;
    Element ge;
    ge.element = g;
    p.personality.push_back (ge);
    return p;
}
} // namespace

TEST_CASE ("Accents decorate the groove only from their power gate up", "[compose][accent]")
{
    auto s = style ("hard_rock");
    PersonaDef bare = withAccents (0.0f);
    bare.personality.erase (bare.personality.begin()); // same drummer without accents
    const PersonaDef acc = withAccents (0.0f);
    REQUIRE (strokesOver (s, acc, 0.3f) == strokesOver (s, bare, 0.3f)); // below minPower: nothing
    REQUIRE (strokesOver (s, acc, 0.7f) > strokesOver (s, bare, 0.7f)); // above: more
    // Same seed -> same accents (no rng draw, no drift of the other choices).
    for (std::uint64_t seed = 0; seed < 16; ++seed)
    {
        const auto a = composeBar (s, acc, 0.8f, seed), b = composeBar (s, acc, 0.8f, seed);
        REQUIRE (a.groove.size() == b.groove.size());
    }
}

TEST_CASE ("Energy sets how far a drummer escalates above a full-groove power", "[compose][accent][power]")
{
    auto s = style ("hard_rock");
    const PersonaDef calm = withAccents (0.0f), wild = withAccents (1.0f);
    // At a full-groove power both play the same groove.
    REQUIRE (strokesOver (s, calm, 0.6f) == strokesOver (s, wild, 0.6f));
    // Energy 0 only gets louder: no more hits from 0.6 to 1.0.
    REQUIRE (strokesOver (s, calm, 1.0f) == strokesOver (s, calm, 0.6f));
    // Energy 1 plays MORE as power rises, monotonically.
    const long w6 = strokesOver (s, wild, 0.6f), w8 = strokesOver (s, wild, 0.8f), w10 = strokesOver (s, wild, 1.0f);
    REQUIRE (w8 > w6);
    REQUIRE (w10 > w8);
    // ...and every hit is still a voice of the style, inside the bar.
    const auto cap = styleCapacity (s);
    for (std::uint64_t seed = 0; seed < 32; ++seed)
        for (const auto& e : composeBar (s, wild, 1.0f, seed).groove)
        {
            REQUIRE (cap.count (e.piece) == 1);
            REQUIRE (e.tick < barTicks (s));
        }
}

TEST_CASE ("A busier section (densityScale > 1) fills the style's optional cells", "[compose][density]")
{
    // densityScale > 1 used to be a no-op. It now raises the odds of the
    // style's optional cells (basic_rock pushed kicks on ticks 6/14, w 0.3),
    // never adds a hit on a cell the style leaves empty.
    auto s = style ("basic_rock");
    PersonaDef p;
    p.id = "d";
    p.displayName = "D";
    Mood busy;
    busy.id = "mch1";
    busy.section = SectionKind::Chorus;
    busy.densityScale = 2.0f;
    p.moods.push_back (busy);
    std::set<std::uint16_t> allowed;
    for (const auto& lane : s.lanes)
        if (lane.piece == Piece::Kick)
        {
            for (std::size_t t = 0; t < lane.weights.size(); ++t)
                if (lane.weights[t] > 0.0f) allowed.insert ((std::uint16_t) t);
            for (const auto& v : lane.variants)
                for (std::size_t t = 0; t < v.weights.size(); ++t)
                    if (v.weights[t] > 0.0f) allowed.insert ((std::uint16_t) t);
        }
    auto kicks = [] (const Bar& b) {
        return std::count_if (b.groove.begin(), b.groove.end(), [] (const Event& e) { return e.piece == Piece::Kick; });
    };
    long verse = 0, chorus = 0;
    for (std::uint64_t seed = 0; seed < 64; ++seed)
    {
        verse += kicks (composeBarInSection (s, applyMoods (p, {}, SectionKind::Verse), 0.8f, seed));
        const auto c = composeBarInSection (s, applyMoods (p, {}, SectionKind::Chorus), 0.8f, seed);
        chorus += kicks (c);
        for (const auto& e : c.groove)
            if (e.piece == Piece::Kick) REQUIRE (allowed.count (e.tick) == 1);
    }
    REQUIRE (chorus > verse);
}

TEST_CASE ("More power never silences a voice the style cannot route to", "[compose][power]")
{
    // hard_rock has no ride. A Lead hand to the ride at 0.9 used to route the
    // whole hat line to an absent ride, which the capacity gate then deleted:
    // louder meant no hats at all. The hand must lift (open hat), not vanish.
    auto s = style ("hard_rock");
    PersonaDef p;
    p.id = "h";
    p.displayName = "H";
    LeadHandElement ph;
    ph.threshold = 0.8f;
    ph.routeTo = Piece::Ride;
    Element e;
    e.element = ph;
    p.personality.push_back (e);
    auto hand = [] (const Bar& b) {
        int n = 0;
        for (const auto& ev : b.groove)
            if (ev.limb == Limb::RightHand) ++n;
        return n;
    };
    for (std::uint64_t seed = 0; seed < 32; ++seed)
    {
        const auto soft = composeBar (s, p, 0.5f, seed);
        const auto loud = composeBar (s, p, 0.9f, seed);
        REQUIRE (hand (loud) >= hand (soft));
        for (const auto& ev : loud.groove)
            REQUIRE (ev.piece != Piece::ClosedHat); // the hand did move (to the open hat)
    }
}

TEST_CASE ("Snare ghosts are soft but audible, relative to the backbeat", "[compose][ghost]")
{
    auto s = style ("basic_rock");
    PersonaDef p;
    p.id = "g";
    p.displayName = "G";
    GhostLayerElement sg;
    sg.density = 1.0f;
    Element e;
    e.element = sg;
    p.personality.push_back (e);

    std::vector<int> ghosts;
    for (std::uint64_t seed = 0; seed < 64; ++seed)
    {
        const auto b = composeBar (s, p, 0.78f, seed);
        int backbeat = 0;
        for (const auto& ev : b.groove)
            if (ev.piece == Piece::Snare && ev.tick % 4 == 0) backbeat = std::max (backbeat, (int) ev.velocity);
        for (const auto& ev : b.groove)
            if (ev.piece == Piece::Snare && ev.tick % 4 == 2)
            {
                ghosts.push_back (ev.velocity);
                if (backbeat > 0) REQUIRE (ev.velocity < backbeat); // still a ghost
            }
        // Same seed -> same bar: a replay is identical.
        const auto again = composeBar (s, p, 0.78f, seed);
        REQUIRE (again.groove.size() == b.groove.size());
        for (std::size_t i = 0; i < b.groove.size(); ++i) REQUIRE (again.groove[i].velocity == b.groove[i].velocity);
    }
    REQUIRE (! ghosts.empty());
    const double mean = std::accumulate (ghosts.begin(), ghosts.end(), 0.0) / (double) ghosts.size();
    REQUIRE (mean >= 35.0); // audible on a GM kit (the old fixed 30 -> 27-29 was not)
    REQUIRE (mean <= 60.0); // and still soft
    const auto [lo, hi] = std::minmax_element (ghosts.begin(), ghosts.end());
    REQUIRE (*hi - *lo >= 6); // varies, not one flat value every bar
}

TEST_CASE ("Flam adds a soft grace note before strong left-hand snare hits", "[compose][flam]")
{
    auto s = style ("basic_rock");
    PersonaDef bare;
    bare.id = "a";
    bare.displayName = "A";
    PersonaDef flam;
    flam.id = "b";
    flam.displayName = "B";
    FlamElement fe;
    fe.amount = 1.0f;
    fe.minVel = 1; // always, any strong-enough hit
    Element e;
    e.element = fe;
    flam.personality.push_back (e);

    auto b0 = composeBar (s, bare, 0.8f, 3);
    auto b1 = composeBar (s, flam, 0.8f, 3);
    // Flam must add events (grace notes), never remove any.
    REQUIRE (b1.groove.size() > b0.groove.size());
    // A real flam: the grace is the same piece on the SAME grid tick, quieter
    // than the main hit, and 15..40 ms ahead of it (a flam, not a 16th-note
    // double strike). It must survive the playability resolver.
    auto graceFor = [&] (const Event& main) -> const Event* {
        for (const auto& ev : b1.groove)
            if (ev.articulation == Articulation::Grace && ev.piece == main.piece && ev.tick == main.tick) return &ev;
        return nullptr;
    };
    int flams = 0;
    for (const auto& main : b1.groove)
    {
        if (main.piece != Piece::Snare || main.articulation == Articulation::Grace) continue;
        const Event* g = graceFor (main);
        if (! g) continue;
        ++flams;
        REQUIRE (g->velocity < main.velocity);
        const float lead = main.microTimingMs - g->microTimingMs;
        REQUIRE (lead >= 15.0f);
        REQUIRE (lead <= 40.0f);
    }
    REQUIRE (flams > 0);
    // No grace note lands a whole grid tick early any more.
    for (const auto& ev : b1.groove)
        if (ev.articulation == Articulation::Grace)
            REQUIRE (std::any_of (b1.groove.begin(), b1.groove.end(), [&] (const Event& m) {
                return m.articulation != Articulation::Grace && m.tick == ev.tick && m.piece == ev.piece;
            }));
}

namespace
{
// A one-lane style: a single piece firing on every cell, so a bar yields many
// hits we can measure the velocity of. ticks = cell count.
StyleDef oneLaneStyle (Piece piece, std::uint8_t vmin, std::uint8_t vmax, std::size_t ticks, float velJitter,
                       std::vector<float> velProfile)
{
    StyleDef s;
    s.id = "vs";
    s.displayName = "VS";
    s.subdivision = (std::uint16_t) ticks;
    Lane lane;
    lane.piece = piece;
    lane.limb = limbDefault (piece);
    lane.weights.assign (ticks, 1.0f); // always fire
    lane.velocity = { vmin, vmax };
    lane.velJitter = velJitter;
    lane.velProfile = std::move (velProfile);
    s.lanes.push_back (std::move (lane));
    return s;
}
double velStdev (const Bar& b)
{
    if (b.groove.size() < 2) return 0.0;
    double m = 0;
    for (const auto& e : b.groove) m += e.velocity;
    m /= (double) b.groove.size();
    double s = 0;
    for (const auto& e : b.groove)
    {
        double d = e.velocity - m;
        s += d * d;
    }
    return std::sqrt (s / (double) b.groove.size());
}
} // namespace

TEST_CASE ("velJitter widens the velocity spread beyond the min/max range", "[compose][velocity]")
{
    PersonaDef p;
    p.id = "a";
    p.displayName = "A";
    // Same (min,max) and same seed; only velJitter differs. Accumulate over
    // many bars so the standard deviation is stable.
    auto totalStdev = [&] (float spread) {
        auto st = oneLaneStyle (Piece::ClosedHat, 80, 90, 16, spread, {});
        double acc = 0;
        int n = 0;
        for (std::uint64_t seed = 0; seed < 40; ++seed)
        {
            acc += velStdev (composeBar (st, p, 0.7f, seed));
            ++n;
        }
        return acc / n;
    };

    const double tight = totalStdev (0.0f); // only the 80..90 range
    const double wide = totalStdev (0.6f); // range + human jitter
    REQUIRE (wide > tight + 2.0); // clearly wider, not noise
    // velJitter must never push velocity out of the valid MIDI range.
    auto st = oneLaneStyle (Piece::ClosedHat, 80, 90, 16, 1.0f, {});
    for (std::uint64_t seed = 0; seed < 40; ++seed)
        for (const auto& e : composeBar (st, p, 0.7f, seed).groove) REQUIRE ((e.velocity >= 1 && e.velocity <= 127));
}

TEST_CASE ("velProfile biases per-cell velocity across the bar", "[compose][velocity]")
{
    PersonaDef p;
    p.id = "a";
    p.displayName = "A";
    // 4-cell lane, flat (min==max) so the ONLY variation is the profile.
    // Profile: cell 0 loud (1.0), cell 2 soft (0.4), cells 1/3 neutral.
    std::vector<float> prof{ 1.0f, 0.7f, 0.4f, 0.7f };
    auto st = oneLaneStyle (Piece::Snare, 100, 100, 4, 0.0f, prof);

    std::map<std::uint16_t, double> sum;
    std::map<std::uint16_t, int> cnt;
    for (std::uint64_t seed = 0; seed < 50; ++seed)
        for (const auto& e : composeBar (st, p, 0.7f, seed).groove)
        {
            sum[e.tick] += e.velocity;
            ++cnt[e.tick];
        }

    auto meanAt = [&] (std::uint16_t t) {
        return sum[t] / cnt[t];
    };
    REQUIRE (meanAt (0) > meanAt (1)); // loud cell beats neutral
    REQUIRE (meanAt (1) > meanAt (2)); // neutral beats soft
}

TEST_CASE ("lane variants: a weighted motif is chosen per bar by seed", "[compose][variants]")
{
    PersonaDef p;
    p.id = "a";
    p.displayName = "A";

    // One kick lane with TWO named variants firing on distinct, disjoint cells
    // so we can tell which one played. Base weights all-zero (never fires on
    // its own), 8 cells. Variant A hits cell 0 only; variant B hits cell 4
    // only. Weights 3:1 -> A should win ~75% of bars.
    StyleDef s;
    s.id = "cl";
    s.displayName = "CL";
    s.subdivision = 8;
    Lane lane;
    lane.piece = Piece::Kick;
    lane.limb = limbDefault (Piece::Kick);
    lane.weights.assign (8, 0.0f);
    lane.velocity = { 100, 100 };
    Lane::Variant va;
    va.name = "A";
    va.weight = 3.0f;
    va.weights = { 1, 0, 0, 0, 0, 0, 0, 0 };
    Lane::Variant vb;
    vb.name = "B";
    vb.weight = 1.0f;
    vb.weights = { 0, 0, 0, 0, 1, 0, 0, 0 };
    lane.variants = { va, vb };
    s.lanes.push_back (std::move (lane));

    int playedA = 0, playedB = 0, both = 0, neither = 0;
    const int N = 400;
    for (std::uint64_t seed = 0; seed < (std::uint64_t) N; ++seed)
    {
        auto bar = composeBar (s, p, 0.7f, seed);
        bool a = false, b = false;
        for (const auto& e : bar.groove)
        {
            if (e.tick == 0) a = true;
            if (e.tick == 4) b = true;
        }
        if (a && b)
            ++both;
        else if (a)
            ++playedA;
        else if (b)
            ++playedB;
        else
            ++neither;
    }
    // Exactly one variant per bar: never both cells, never neither.
    REQUIRE (both == 0);
    REQUIRE (neither == 0);
    // Weighted 3:1 -> A clearly the majority, B clearly present (not starved).
    REQUIRE (playedA > playedB);
    REQUIRE (playedB > N / 10); // B still shows up a fair share
    REQUIRE (playedA > playedB * 3 / 2); // A dominant, roughly 3:1
}

TEST_CASE ("lane with no variants behaves exactly as before", "[compose][variants]")
{
    // Empty variants == use base weights. Same seed, a lane with [] variants
    // must match a plain lane. (Backward compatibility, no behaviour drift.)
    PersonaDef p;
    p.id = "a";
    p.displayName = "A";
    auto make = [] (bool withEmptyVariants) {
        StyleDef s;
        s.id = "x";
        s.displayName = "X";
        s.subdivision = 8;
        Lane l;
        l.piece = Piece::Snare;
        l.limb = limbDefault (Piece::Snare);
        l.weights = { 1, 0, 1, 0, 1, 0, 1, 0 };
        l.velocity = { 90, 90 };
        if (withEmptyVariants) l.variants = {}; // explicitly empty
        s.lanes.push_back (std::move (l));
        return s;
    };
    for (std::uint64_t seed = 0; seed < 50; ++seed)
    {
        auto a = composeBar (make (false), p, 0.7f, seed);
        auto b = composeBar (make (true), p, 0.7f, seed);
        REQUIRE (a.groove.size() == b.groove.size());
    }
}

TEST_CASE ("TomPattern altPatterns: the melodic tom motif switches per bar", "[compose][toms][variants]")
{
    auto s = style ("basic_rock");

    // A tom pattern with a FIXED pattern (one descending shape) vs one with
    // alternate named patterns. The alt version must produce more than one
    // distinct tom shape across many bars; the fixed one exactly one.
    auto tomShapes = [&] (const PersonaDef& p) {
        std::set<std::vector<std::pair<std::uint16_t, Piece>>> shapes;
        auto isTom = [] (Piece pc) {
            return pc == Piece::HighTom || pc == Piece::HighMidTom || pc == Piece::LowMidTom || pc == Piece::LowTom
                || pc == Piece::FloorTom || pc == Piece::LowFloorTom;
        };
        for (std::uint64_t seed = 0; seed < 100; ++seed)
        {
            std::vector<std::pair<std::uint16_t, Piece>> shape;
            for (const auto& e : composeBar (s, p, 0.7f, seed).groove)
                if (isTom (e.piece)) shape.push_back ({ e.tick, e.piece });
            std::sort (shape.begin(), shape.end());
            shapes.insert (shape);
        }
        return shapes.size();
    };

    PersonaDef fixedP;
    fixedP.id = "f";
    fixedP.displayName = "F";
    TomPatternElement tgF;
    tgF.priority = 5;
    tgF.pattern = { { 2, Piece::HighTom }, { 6, Piece::LowMidTom }, { 10, Piece::FloorTom } };
    {
        Element e;
        e.element = tgF;
        fixedP.personality.push_back (e);
    }

    PersonaDef altP;
    altP.id = "a";
    altP.displayName = "A";
    TomPatternElement tgA;
    tgA.priority = 5;
    tgA.pattern = { { 2, Piece::HighTom }, { 6, Piece::LowMidTom }, { 10, Piece::FloorTom } };
    tgA.altPatterns = {
        { "Descend", { { 0, Piece::HighTom }, { 4, Piece::LowMidTom }, { 8, Piece::FloorTom } } },
        { "Ascend", { { 0, Piece::FloorTom }, { 4, Piece::LowMidTom }, { 8, Piece::HighTom } } },
    };
    {
        Element e;
        e.element = tgA;
        altP.personality.push_back (e);
    }

    REQUIRE (tomShapes (fixedP) == 1); // fixed pattern -> always the same
    REQUIRE (tomShapes (altP) >= 3); // base + 2 alts -> at least 3 shapes
}

TEST_CASE ("a per-part override cannot force a voice the style lacks", "[compose][capacity]")
{
    using namespace dp;
    // A style whose vocabulary is ONLY Kick + ClosedHat: no Snare anywhere
    // (no snare lane, no snare in fill pieces).
    StyleDef st;
    st.id = "kh";
    st.displayName = "KH";
    st.subdivision = 8;
    {
        Lane k;
        k.piece = Piece::Kick;
        k.limb = limbDefault (Piece::Kick);
        k.weights = { 1, 0, 0, 0, 1, 0, 0, 0 };
        k.velocity = { 100, 100 };
        st.lanes.push_back (k);
    }
    {
        Lane h;
        h.piece = Piece::ClosedHat;
        h.limb = limbDefault (Piece::ClosedHat);
        h.weights = { 1, 1, 1, 1, 1, 1, 1, 1 };
        h.velocity = { 70, 70 };
        st.lanes.push_back (h);
    }
    st.fillRules.pieces = { Piece::Kick, Piece::ClosedHat };

    // A bare drummer; a PART override forces GhostLayer at max density.
    PersonaDef base;
    base.id = "b";
    base.displayName = "B";
    std::vector<Part> ps (1);
    ps[0].kind = SectionKind::Verse;
    GhostLayerElement sg;
    sg.density = 1.0f;
    sg.syncopation = 0.5f;
    ps[0].ghostLayerOverride = sg;
    SongStructure s (ps);

    auto pe = withPersonaOverrides (base, s, 0); // 1b path: override injected
    int snares = 0;
    for (std::uint64_t seed = 0; seed < 50; ++seed)
        for (const auto& e : composeBar (st, pe, 0.9f, seed).groove)
            if (e.piece == Piece::Snare) ++snares;
    // The capacity filter must drop every snare the override tried to add.
    REQUIRE (snares == 0);
}

TEST_CASE ("a voice the style lacks is substituted, not dropped", "[compose][substitute]")
{
    using P = Piece;
    // Manual: no hi-hat -> the ride; no ride either -> tom 5 (the lowest).
    CHECK (substitutePiece (P::ClosedHat, { P::Kick, P::Ride, P::HighTom }) == P::Ride);
    CHECK (substitutePiece (P::ClosedHat, { P::Kick, P::HighTom, P::FloorTom }) == P::FloorTom);
    CHECK (substitutePiece (P::Ride, { P::Kick, P::ClosedHat }) == P::ClosedHat);
    // A tom goes to the nearest tom, then to the snare.
    CHECK (substitutePiece (P::LowTom, { P::HighTom, P::FloorTom }) == P::FloorTom);
    CHECK (substitutePiece (P::HighMidTom, { P::HighTom, P::FloorTom }) == P::HighTom);
    CHECK (substitutePiece (P::LowTom, { P::Kick, P::Snare }) == P::Snare);
    // The snare goes to its own family first (cross-stick), then the highest tom.
    CHECK (substitutePiece (P::Snare, { P::SideStick, P::HighTom }) == P::SideStick);
    CHECK (substitutePiece (P::Snare, { P::Kick, P::LowTom, P::HighMidTom }) == P::HighMidTom);
    // Cymbals: crash -> the other crash / china / splash, then the ride.
    CHECK (substitutePiece (P::Crash1, { P::Crash2, P::Ride }) == P::Crash2);
    CHECK (substitutePiece (P::Crash1, { P::Ride }) == P::Ride);
    CHECK (substitutePiece (P::Kick2, { P::Kick }) == P::Kick);
    // A voice already there stays; percussion with no relative is dropped.
    CHECK (substitutePiece (P::Snare, { P::Snare }) == P::Snare);
    CHECK_FALSE (substitutePiece (P::Cowbell, { P::Kick, P::Snare }).has_value());

    // Within the family only (a tom pattern stays a tom pattern, or goes).
    CHECK (nearestInFamily (P::LowMidTom, { P::Snare, P::FloorTom }) == P::FloorTom);
    CHECK_FALSE (nearestInFamily (P::LowMidTom, { P::Snare, P::Kick }).has_value());
}

TEST_CASE ("a drummer's tom pattern lands on the style's own toms", "[compose][substitute]")
{
    // A tom pattern written on LowMidTom, on a style whose only tom is the
    // floor tom: the motif moves there instead of vanishing.
    StyleDef st;
    st.id = "kf";
    st.displayName = "KF";
    st.subdivision = 8;
    Lane k;
    k.piece = Piece::Kick;
    k.limb = limbDefault (Piece::Kick);
    k.weights = { 1, 0, 0, 0, 1, 0, 0, 0 };
    k.velocity = { 100, 100 };
    st.lanes.push_back (k);
    st.fillRules.pieces = { Piece::FloorTom };
    PersonaDef pe;
    pe.id = "t";
    pe.displayName = "T";
    TomPatternElement tg;
    tg.priority = 7;
    tg.pattern = { { 2, Piece::LowMidTom }, { 6, Piece::LowMidTom } };
    pe.personality.push_back ({ tg, true, false });
    const auto bar = composeBar (st, pe, 0.8f, 1);
    int floor = 0;
    for (const auto& e : bar.groove)
        if (e.piece == Piece::FloorTom) ++floor;
    CHECK (floor == 2);
}

TEST_CASE ("every meter gets an exact playback grid, never silence", "[compose][meter]")
{
    // A ternary style (12 cells per whole note) has no integer grid in 7/8
    // (7 x 12 / 8 = 10.5): playback takes the smallest exact multiple (24),
    // with whole ticks per beat too (6/8: 24, 3 ticks per eighth).
    StyleDef st;
    st.subdivision = 12;
    st.timeSignature = { 4, 4 };
    CHECK (playbackSubdivision (st, 4, 4) == 12);
    CHECK (playbackSubdivision (st, 6, 8) == 24);
    CHECK (playbackSubdivision (st, 7, 8) == 24);
    CHECK (playbackSubdivision (st, 9, 8) == 24);
    CHECK (playbackSubdivision (st, 3, 16) == 48);
    st.subdivision = 16;
    CHECK (playbackSubdivision (st, 7, 8) == 16);

    // The neutral fallback plays on that grid: a 7/8 bar of 21 ticks, not empty.
    auto jazz = style ("jazz_swing");
    REQUIRE (jazz.subdivision == 12);
    const auto bar = composeNeutralBar (jazz, 0.7f, 1, 7, 8, nullptr);
    REQUIRE_FALSE (bar.groove.empty());
    for (const auto& e : bar.groove) CHECK (e.tick < 21);
}

TEST_CASE ("the pocket follows the weight of each tick: beats, eighths, then the syncopated sixteenths",
           "[compose][feel][weights]")
{
    CHECK (beatStrength (0, 4) == BeatStrength::Strong);
    CHECK (beatStrength (8, 4) == BeatStrength::Strong);
    CHECK (beatStrength (2, 4) == BeatStrength::Medium);
    CHECK (beatStrength (3, 4) == BeatStrength::Weak);
    CHECK (beatStrength (3, 3) == BeatStrength::Strong); // a compound beat of three
    CHECK (beatStrength (4, 3) == BeatStrength::Weak); // an odd beat has no middle
    CHECK (beatStrength (5, 0) == BeatStrength::Strong); // no grid: nothing to weigh

    const auto st = oneLaneStyle (Piece::Snare, 100, 100, 16, 0.0f, {});
    PersonaDef p;
    p.id = "pocket";
    FeelElement f;
    f.pocketMsPerPiece[Piece::Snare] = 10.0f;
    p.personality.push_back ({ f, true, false });

    // Without weight factors the pocket is the same on every tick (as before).
    for (const auto& e : composeBar (st, p, 0.9f, 7).groove) CHECK (e.microTimingMs == Catch::Approx (10.0f));

    std::get<FeelElement> (p.personality[0].element).strengthFactors = { 1.0f, 1.5f, 2.0f };
    const auto bar = composeBar (st, p, 0.9f, 7);
    REQUIRE (bar.groove.size() == 16);
    for (const auto& e : bar.groove)
    {
        INFO ("tick " << e.tick);
        const float want = e.tick % 4 == 0 ? 10.0f : e.tick % 2 == 0 ? 15.0f : 20.0f;
        CHECK (e.microTimingMs == Catch::Approx (want));
    }
}

TEST_CASE ("when the lead hand leaves the hi-hat, the foot keeps time on it", "[compose][leadhand]")
{
    auto st = oneLaneStyle (Piece::ClosedHat, 90, 90, 16, 0.0f, {});
    st.reach.push_back (Piece::Ride);
    PersonaDef p;
    p.id = "ph";
    LeadHandElement ph;
    ph.threshold = 0.5f;
    ph.routeTo = Piece::Ride;
    ph.foot = HihatFoot::Quarter;
    p.personality.push_back ({ ph, true, false });

    auto footTicks = [] (const Bar& b) {
        std::vector<std::uint16_t> out;
        for (const auto& e : b.groove)
            if (e.piece == Piece::PedalHat)
            {
                CHECK (e.limb == Limb::LeftFoot);
                CHECK (e.velocity < 90); // a chick, under the hand
                out.push_back (e.tick);
            }
        std::sort (out.begin(), out.end());
        return out;
    };
    const auto loud = composeBar (st, p, 0.9f, 3);
    CHECK (footTicks (loud) == std::vector<std::uint16_t>{ 0, 4, 8, 12 });
    CHECK (std::none_of (loud.groove.begin(), loud.groove.end(),
                         [] (const Event& e) { return e.piece == Piece::ClosedHat; }));
    CHECK (footTicks (composeBar (st, p, 0.3f, 3)).empty()); // the hand is still on the hat

    std::get<LeadHandElement> (p.personality[0].element).foot = HihatFoot::Backbeat;
    CHECK (footTicks (composeBar (st, p, 0.9f, 3)) == std::vector<std::uint16_t>{ 4, 12 });
    std::get<LeadHandElement> (p.personality[0].element).foot = HihatFoot::Off;
    CHECK (footTicks (composeBar (st, p, 0.9f, 3)).empty());
}

TEST_CASE ("half time stretches the kick and snare of the first half over the bar; the rest stays",
           "[compose][halftime]")
{
    auto ev = [] (std::uint16_t t, Piece p, Limb l, Articulation a = Articulation::Single) {
        Event e;
        e.tick = t;
        e.piece = p;
        e.limb = l;
        e.velocity = 100;
        e.articulation = a;
        return e;
    };
    std::vector<Event> bar{ ev (0, Piece::Kick, Limb::RightFoot),
                            ev (4, Piece::Snare, Limb::LeftHand),
                            ev (4, Piece::Snare, Limb::LeftHand, Articulation::Grace), // its flam grace
                            ev (6, Piece::Kick, Limb::RightFoot),
                            ev (8, Piece::Kick, Limb::RightFoot),
                            ev (12, Piece::Snare, Limb::LeftHand),
                            ev (3, Piece::SideStick, Limb::LeftHand),
                            ev (2, Piece::ClosedHat, Limb::RightHand),
                            ev (14, Piece::ClosedHat, Limb::RightHand) };
    applyHalfTime (bar, 16);
    auto ticksOf = [&] (Piece p, Articulation a = Articulation::Single) {
        std::vector<std::uint16_t> t;
        for (const auto& e : bar)
            if (e.piece == p && e.articulation == a) t.push_back (e.tick);
        std::sort (t.begin(), t.end());
        return t;
    };
    CHECK (ticksOf (Piece::Kick) == std::vector<std::uint16_t>{ 0, 12 });
    CHECK (ticksOf (Piece::Snare) == std::vector<std::uint16_t>{ 8 });
    CHECK (ticksOf (Piece::Snare, Articulation::Grace) == std::vector<std::uint16_t>{ 8 }); // stays with its stroke
    CHECK (ticksOf (Piece::SideStick) == std::vector<std::uint16_t>{ 6 });
    CHECK (ticksOf (Piece::ClosedHat) == std::vector<std::uint16_t>{ 2, 14 }); // untouched

    std::vector<Event> none;
    applyHalfTime (none, 0); // no grid: nothing to do, no crash
    CHECK (none.empty());
}

namespace
{
/** A 4/4 16th style: a kick and a snare lane with variants "A" and "B", a hat lane with none. */
StyleDef twoPatternStyle()
{
    StyleDef s;
    s.id = "pat";
    s.displayName = "Patterns";
    s.family = "Test";
    s.subdivision = 16;
    s.timeSignature = { 4, 4 };
    const auto lane = [] (Piece p, Limb l, std::vector<float> base) {
        Lane x;
        x.piece = p;
        x.limb = l;
        x.weights = std::move (base);
        x.velocity = { 100, 100 };
        return x;
    };
    std::vector<float> none (16, 0.0f), kickA = none, kickB = none, snareA = none, snareB = none, hat (16, 0.0f);
    kickA[0] = 1.0f;
    kickB[2] = 1.0f;
    snareA[4] = 1.0f;
    snareB[6] = 1.0f;
    for (int i = 0; i < 16; i += 2) hat[(std::size_t) i] = 1.0f;
    auto kick = lane (Piece::Kick, Limb::RightFoot, kickA);
    kick.variants = { { "A", 1.0f, kickA }, { "B", 1.0f, kickB } };
    auto snare = lane (Piece::Snare, Limb::LeftHand, snareA);
    snare.variants = { { "A", 1.0f, snareA }, { "B", 1.0f, snareB } };
    s.lanes = { kick, snare, lane (Piece::ClosedHat, Limb::RightHand, hat) };
    s.patterns = { { "A", 1.0f }, { "B", 1.0f } };
    return s;
}

std::set<std::uint16_t> ticksOf (const Bar& b, Piece p)
{
    std::set<std::uint16_t> t;
    for (const auto& e : b.groove)
        if (e.piece == p) t.insert (e.tick);
    return t;
}
} // namespace

TEST_CASE ("a style's pattern plays its lanes together, and a part may name the one it plays", "[compose][patterns]")
{
    const auto s = twoPatternStyle();
    PersonaDef plain; // no habit: the lanes as written
    plain.id = "plain";
    int a = 0, b = 0;
    for (std::uint64_t seed = 0; seed < 64; ++seed)
    {
        const auto bar = composeBar (s, plain, 0.7f, seed);
        const auto kick = ticksOf (bar, Piece::Kick), snare = ticksOf (bar, Piece::Snare);
        INFO ("seed " << seed);
        // Never the kick of one pattern with the snare of the other.
        CHECK ((kick == std::set<std::uint16_t>{ 0 }) == (snare == std::set<std::uint16_t>{ 4 }));
        CHECK (ticksOf (bar, Piece::ClosedHat).size() == 8); // a lane with no variant plays its weights
        (kick.count (0) ? a : b) += 1;
    }
    CHECK (a > 10); // both patterns come up
    CHECK (b > 10);
    for (std::uint64_t seed = 0; seed < 16; ++seed)
    {
        const auto bar = composeBarInSection (s, applyMoods (plain, {}, SectionKind::Verse), 0.7f, seed, "B");
        CHECK (ticksOf (bar, Piece::Kick) == std::set<std::uint16_t>{ 2 });
        CHECK (ticksOf (bar, Piece::Snare) == std::set<std::uint16_t>{ 6 });
    }
}

TEST_CASE ("a style option moves or leaves out its piece's strokes, as much as the part asks", "[compose][options]")
{
    auto s = twoPatternStyle();
    StyleDef::Option drive;
    drive.name = "Floor-tom drive";
    drive.from = Piece::ClosedHat;
    drive.to = Piece::FloorTom;
    StyleDef::Option skip;
    skip.name = "No hat on 1 and 3";
    skip.from = Piece::ClosedHat;
    skip.cells = { 0, 8 };
    s.options = { drive, skip };
    PersonaDef plain;
    plain.id = "plain";
    const auto bar = composeBar (s, plain, 0.7f, 3);
    const auto hats = ticksOf (bar, Piece::ClosedHat);
    REQUIRE (hats.size() == 8);

    auto off = bar.groove;
    applyStyleOptions (off, s, {}, 3); // a part that turns nothing up: the style as written
    CHECK (ticksOf (Bar{ off }, Piece::ClosedHat) == hats);

    auto moved = bar.groove;
    applyStyleOptions (moved, s, { { "Floor-tom drive", 1.0f } }, 3);
    CHECK (ticksOf (Bar{ moved }, Piece::ClosedHat).empty());
    CHECK (ticksOf (Bar{ moved }, Piece::FloorTom) == hats);

    auto skipped = bar.groove;
    applyStyleOptions (skipped, s, { { "No hat on 1 and 3", 1.0f } }, 3);
    auto expect = hats;
    expect.erase (0);
    expect.erase (8);
    CHECK (ticksOf (Bar{ skipped }, Piece::ClosedHat) == expect);

    // Half the amount moves about half of the strokes, over many bars.
    int movedHalf = 0, total = 0;
    for (std::uint64_t seed = 0; seed < 64; ++seed)
    {
        auto g = composeBar (s, plain, 0.7f, seed).groove;
        applyStyleOptions (g, s, { { "Floor-tom drive", 0.5f } }, seed);
        for (const auto& e : g)
            if (e.piece == Piece::FloorTom || e.piece == Piece::ClosedHat)
            {
                ++total;
                movedHalf += e.piece == Piece::FloorTom;
            }
    }
    CHECK (movedHalf > total * 3 / 10);
    CHECK (movedHalf < total * 7 / 10);
}

namespace
{
/** 4/4 16th: kick on 1 and 3, snare on 2 and 4, a hi-hat on every sixteenth, all at velocity 100. */
StyleDef rockGrid()
{
    StyleDef s;
    s.id = "grid";
    s.displayName = "Grid";
    s.family = "Test";
    s.subdivision = 16;
    s.timeSignature = { 4, 4 };
    s.reach = { Piece::HighTom };
    const auto lane = [] (Piece p, Limb l, std::initializer_list<int> on) {
        Lane x;
        x.piece = p;
        x.limb = l;
        x.weights.assign (16, 0.0f);
        for (int t : on) x.weights[(std::size_t) t] = 1.0f;
        x.velocity = { 100, 100 };
        return x;
    };
    s.lanes = { lane (Piece::Kick, Limb::RightFoot, { 0, 8 }), lane (Piece::Snare, Limb::LeftHand, { 4, 12 }),
                lane (Piece::ClosedHat, Limb::RightHand, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 }) };
    return s;
}

PersonaDef withElement (PersonaElement e)
{
    PersonaDef p;
    p.id = "el";
    Element w;
    w.element = std::move (e);
    p.personality.push_back (w);
    return p;
}
} // namespace

TEST_CASE ("an accenting drummer's hand marks the beat: the eighths between softer, the sixteenths softer still",
           "[compose][accentuation]")
{
    FeelElement f;
    f.accentuation = 1.0f;
    const auto bar = composeBar (rockGrid(), withElement (f), 1.0f, 1);
    std::map<std::uint16_t, int> vel;
    for (const auto& e : bar.groove)
        if (e.piece == Piece::ClosedHat) vel[e.tick] = e.velocity;
    REQUIRE (vel.size() == 16);
    CHECK (vel[2] == Catch::Approx (0.7 * vel[0]).margin (2));
    CHECK (vel[1] == Catch::Approx (0.5 * vel[0]).margin (2));
    CHECK (vel[4] == vel[0]);
    const auto flat = composeBar (rockGrid(), withElement (FeelElement{}), 1.0f, 1);
    for (const auto& e : flat.groove)
        if (e.piece == Piece::ClosedHat) CHECK (e.velocity == vel[0]); // 0: as written
}

TEST_CASE ("a galloping drummer kicks right before a backbeat; throw-ins fill the end of a beat", "[compose][accents]")
{
    AccentElement g;
    g.minPower = 0.0f;
    g.gallop = 1.0f;
    int gallops = 0;
    for (std::uint64_t seed = 0; seed < 32; ++seed)
        for (const auto& e : composeBar (rockGrid(), withElement (g), 0.7f, seed).groove)
            if (e.piece == Piece::Kick)
            {
                CHECK ((e.tick == 0 || e.tick == 8 || e.tick == 3 || e.tick == 11)); // only before a backbeat
                gallops += e.tick == 3 || e.tick == 11;
            }
    CHECK (gallops > 16);

    AccentElement t;
    t.minPower = 0.0f;
    t.throwIns = 1.0f;
    int pairs = 0;
    for (std::uint64_t seed = 0; seed < 32; ++seed)
    {
        const auto bar = composeBar (rockGrid(), withElement (t), 0.7f, seed);
        std::set<std::uint16_t> toms, snares;
        for (const auto& e : bar.groove)
        {
            if (e.piece == Piece::HighTom) toms.insert (e.tick);
            if (e.piece == Piece::Snare) snares.insert (e.tick);
        }
        CHECK (toms.size() <= 1); // one a bar at most
        for (const auto tick : toms)
        {
            ++pairs;
            CHECK (tick % 4 == 3); // the last sixteenth of a beat
            CHECK (snares.count (tick - 1)); // the snare right before it
        }
    }
    CHECK (pairs > 8);
}

TEST_CASE ("a note says where it comes from: the drummer's accents are marked, the groove is not", "[compose][origin]")
{
    AccentElement g;
    g.minPower = 0.0f;
    g.gallop = 1.0f;
    int gallops = 0;
    for (std::uint64_t seed = 0; seed < 32; ++seed)
        for (const auto& e : composeBar (rockGrid(), withElement (g), 0.7f, seed).groove)
            if (e.piece == Piece::Kick)
            {
                const bool gallop = e.tick == 3 || e.tick == 11;
                CHECK (e.origin == (gallop ? NoteOrigin::Accent : NoteOrigin::Groove));
                gallops += gallop;
            }
    CHECK (gallops > 16);
}
