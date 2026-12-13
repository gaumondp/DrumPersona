// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A style's reach (what its genre tolerates beyond its lanes) and the accents
// that use it: the double kick, the ride bell, the tambourine, the choice of
// cymbal. Synthetic styles, so each rule is tested alone.

#include "dp_compose/compose.hpp"
#include "dp_compose/fill.hpp"
#include "dp_model/io.hpp"
#include "dp_model/song_structure.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

using namespace dp;

namespace
{
Lane lane (Piece p, Limb l, std::vector<float> weights, std::uint8_t vel = 100)
{
    Lane x;
    x.piece = p;
    x.limb = l;
    x.weights = std::move (weights);
    x.velocity = { vel, vel };
    return x;
}

std::vector<float> every (int n) { return std::vector<float> (16, n == 1 ? 1.0f : 0.0f); }

/** A 4/4 16th style: a kick on every tick, a backbeat snare, a quarter-note ride. */
StyleDef synth (std::vector<Piece> reach, std::vector<Piece> fill = { Piece::Crash1 })
{
    StyleDef s;
    s.id = "synth";
    s.displayName = "Synth";
    s.subdivision = 16;
    s.timeSignature = { 4, 4 };
    s.lanes.push_back (lane (Piece::Kick, Limb::RightFoot, every (1)));
    std::vector<float> backbeat (16, 0.0f);
    backbeat[4] = backbeat[12] = 1.0f;
    s.lanes.push_back (lane (Piece::Snare, Limb::LeftHand, backbeat));
    std::vector<float> quarters (16, 0.0f);
    quarters[0] = quarters[4] = quarters[8] = quarters[12] = 1.0f;
    s.lanes.push_back (lane (Piece::Ride, Limb::RightHand, quarters));
    s.fillRules.pieces = std::move (fill);
    s.reach = std::move (reach);
    return s;
}

PersonaDef accentPersona (AccentElement a)
{
    PersonaDef p;
    p.id = "acc";
    p.displayName = "Acc";
    a.minPower = 0.0f;
    Element e;
    e.element = a;
    p.personality.push_back (e);
    return p;
}

AccentElement only (float AccentElement::* field, float v = 1.0f)
{
    AccentElement a;
    a.*field = v;
    return a;
}

std::vector<Event> playedOver (const StyleDef& s, const PersonaDef& p, float power, int bars = 64)
{
    std::vector<Event> all;
    for (std::uint64_t seed = 0; seed < (std::uint64_t) bars; ++seed)
        for (const auto& e : composeBar (s, p, power, seed).groove) all.push_back (e);
    return all;
}

int countOf (const std::vector<Event>& ev, Piece p)
{
    return (int) std::count_if (ev.begin(), ev.end(), [&] (const Event& e) { return e.piece == p; });
}
} // namespace

TEST_CASE ("the reach widens the style's vocabulary", "[reach]")
{
    CHECK_FALSE (styleCapacity (synth ({})).count (Piece::Kick2));
    CHECK (styleCapacity (synth ({ Piece::Kick2, Piece::China })).count (Piece::Kick2));
    CHECK (styleCapacity (synth ({ Piece::Kick2, Piece::China })).count (Piece::China));
}

TEST_CASE ("a double kick alternates a run of kicks onto the other foot and adds no note", "[reach][doublekick]")
{
    const auto drummer = accentPersona (only (&AccentElement::doubleKick));
    const auto plain = playedOver (synth ({}), drummer, 1.0f);
    const auto doubled = playedOver (synth ({ Piece::Kick2 }), drummer, 1.0f);

    const int kicksBefore = countOf (plain, Piece::Kick) + countOf (plain, Piece::Kick2);
    const int kicksAfter = countOf (doubled, Piece::Kick) + countOf (doubled, Piece::Kick2);
    CHECK (countOf (plain, Piece::Kick2) == 0); // the style does not allow it
    CHECK (kicksAfter == kicksBefore);          // the same rhythm
    CHECK (countOf (doubled, Piece::Kick2) > 0);

    // The second kick drum is the left foot; and in a bar the feet alternate.
    for (std::uint64_t seed = 0; seed < 16; ++seed)
    {
        const auto bar = composeBar (synth ({ Piece::Kick2 }), drummer, 1.0f, seed).groove;
        std::map<int, Piece> kickAt;
        for (const auto& e : bar)
        {
            if (e.piece == Piece::Kick2) CHECK (e.limb == Limb::LeftFoot);
            if (e.piece == Piece::Kick || e.piece == Piece::Kick2) kickAt[e.tick] = e.piece;
        }
        for (const auto& [tick, piece] : kickAt)
            if (auto next = kickAt.find (tick + 1); next != kickAt.end())
                CHECK (next->second != piece); // never the same drum twice running
    }
}

TEST_CASE ("with no dose, or below the power gate, the 2nd kick stays silent", "[reach][doublekick]")
{
    CHECK (countOf (playedOver (synth ({ Piece::Kick2 }), accentPersona (AccentElement{}), 1.0f), Piece::Kick2) == 0);
    auto gated = only (&AccentElement::doubleKick);
    PersonaDef p;
    p.personality.push_back (Element{});
    gated.minPower = 0.8f;
    Element e;
    e.element = gated;
    p.personality.back() = e;
    CHECK (countOf (playedOver (synth ({ Piece::Kick2 }), p, 0.5f), Piece::Kick2) == 0);
    CHECK (countOf (playedOver (synth ({ Piece::Kick2 }), p, 1.0f), Piece::Kick2) > 0);
}

TEST_CASE ("the ride bell replaces a ride hit on a beat, wherever the style rides the ride", "[reach][ridebell]")
{
    const auto drummer = accentPersona (only (&AccentElement::rideBell));
    const auto plain = playedOver (synth ({}), accentPersona (AccentElement{}), 1.0f);
    const auto belled = playedOver (synth ({}), drummer, 1.0f); // the bell is part of the ride
    CHECK (countOf (plain, Piece::RideBell) == 0);
    CHECK (countOf (belled, Piece::RideBell) > 0);
    CHECK (countOf (belled, Piece::Ride) + countOf (belled, Piece::RideBell) == countOf (plain, Piece::Ride));
    for (const auto& e : belled)
        if (e.piece == Piece::RideBell) CHECK (e.tick % 4 == 0); // on a beat
}

TEST_CASE ("the tambourine fills only the off-beats the left hand leaves free", "[reach][layers]")
{
    const auto drummer = accentPersona (only (&AccentElement::layers));
    CHECK (countOf (playedOver (synth ({}), drummer, 1.0f), Piece::Tambourine) == 0);
    const auto layered = playedOver (synth ({ Piece::Tambourine }), drummer, 1.0f);
    CHECK (countOf (layered, Piece::Tambourine) > 0);
    for (const auto& e : layered)
        if (e.piece == Piece::Tambourine)
        {
            CHECK (e.tick % 4 != 0);                        // never on a beat
            CHECK (e.tick != 4);                            // nor on the snare (ticks 4 and 12)
            CHECK (e.tick != 12);
        }
}

TEST_CASE ("the crash is chosen among the cymbals the style has", "[reach][cymbals]")
{
    auto a = only (&AccentElement::cymbals);
    const auto drummer = accentPersona (a);
    const auto cymbals = [&] (const StyleDef& s, float power) {
        std::set<Piece> used;
        for (const auto& e : playedOver (s, drummer, power, 200))
            if (e.piece == Piece::Crash1 || e.piece == Piece::Crash2 || e.piece == Piece::China
                || e.piece == Piece::Splash)
                used.insert (e.piece);
        return used;
    };
    // One cymbal available: that one, as before.
    CHECK (cymbals (synth ({}), 1.0f) == std::set<Piece>{ Piece::Crash1 });
    // Several: a variety, the aggressive ones only when the style lists them.
    const auto wide = cymbals (synth ({ Piece::Crash2, Piece::China }), 1.0f);
    CHECK (wide.count (Piece::Crash1));
    CHECK (wide.count (Piece::Crash2));
    CHECK (wide.count (Piece::China));
    CHECK_FALSE (wide.count (Piece::Splash));
    // The china is a rarity at low power.
    auto lowCount = 0, highCount = 0;
    for (const auto& e : playedOver (synth ({ Piece::China }), drummer, 0.3f, 200)) lowCount += e.piece == Piece::China;
    for (const auto& e : playedOver (synth ({ Piece::China }), drummer, 1.0f, 200))
        highCount += e.piece == Piece::China;
    CHECK (highCount > lowCount);
}

TEST_CASE ("the chosen cymbal wins over a crash lane on its tick", "[reach][cymbals]")
{
    // Metal styles ride the crash on every beat: the accent's china must take
    // that stroke, not lose to it.
    auto s = synth ({ Piece::China });
    std::vector<float> quarters (16, 0.0f);
    quarters[0] = quarters[4] = quarters[8] = quarters[12] = 1.0f;
    s.lanes.back() = lane (Piece::Crash1, Limb::RightHand, quarters);
    const auto played = playedOver (s, accentPersona (only (&AccentElement::cymbals)), 1.0f, 200);
    CHECK (countOf (played, Piece::China) > 0);
}

TEST_CASE ("a style file with a reach round-trips, and an unknown piece refuses the file", "[reach][io]")
{
    auto s = synth ({ Piece::Kick2, Piece::China });
    const auto back = loadStyleXml (styleToXml (s));
    REQUIRE (std::holds_alternative<StyleDef> (back));
    CHECK (std::get<StyleDef> (back).reach == std::vector<Piece>{ Piece::Kick2, Piece::China });
    s.avoid = { Piece::Crash1 };
    const auto avoided = loadStyleXml (styleToXml (s));
    REQUIRE (std::holds_alternative<StyleDef> (avoided));
    CHECK (std::get<StyleDef> (avoided).avoid == std::vector<Piece>{ Piece::Crash1 });

    const auto xml = styleToXml (s);
    std::string broken = xml;
    broken.replace (broken.find ("Kick2"), 5, "Banjo");
    CHECK (std::holds_alternative<LoadError> (loadStyleXml (broken)));

    // A style with no reach writes none and loads with none.
    const auto plain = loadStyleXml (styleToXml (synth ({})));
    REQUIRE (std::holds_alternative<StyleDef> (plain));
    CHECK (std::get<StyleDef> (plain).reach.empty());
}

TEST_CASE ("the accents slider scales the new doses too, and the drummer file round-trips them", "[reach][io]")
{
    AccentElement a;
    a.doubleKick = 0.4f;
    a.rideBell = 0.3f;
    a.layers = 0.2f;
    auto p = accentPersona (a);
    scaleAccents (p, 2.0f);
    const auto& scaled = std::get<AccentElement> (p.personality[0].element);
    CHECK (scaled.doubleKick == 0.8f);
    CHECK (scaled.rideBell == 0.6f);
    CHECK (scaled.layers == 0.4f);

    const auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    const auto& re = std::get<AccentElement> (std::get<PersonaDef> (back).personality[0].element);
    CHECK (re.doubleKick == 0.8f);
    CHECK (re.rideBell == 0.6f);
    CHECK (re.layers == 0.4f);
}

namespace
{
std::string assetText (const std::string& rel)
{
#ifdef DP_ASSETS_XML_DIR
    const std::string root = DP_ASSETS_XML_DIR;
#else
    const std::string root = "assets-xml";
#endif
    std::ifstream f (root + "/" + rel);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
StyleDef shippedStyle (const std::string& stem)
{ return std::get<StyleDef> (loadStyleXml (assetText ("styles/" + stem + ".xml"))); }
PersonaDef shippedDrummer (const std::string& stem)
{ return std::get<PersonaDef> (loadPersonaXml (assetText ("personas/" + stem + ".xml"))); }
} // namespace

TEST_CASE ("shipped library: the metal drummer double-kicks in metal, never in rock or jazz", "[reach][assets]")
{
    const auto rex = shippedDrummer ("rex");
    const auto share = [&] (const std::string& style, float power) {
        const auto ev = playedOver (shippedStyle (style), rex, power, 64);
        const int k2 = countOf (ev, Piece::Kick2);
        return (float) k2 / (float) std::max (1, k2 + countOf (ev, Piece::Kick));
    };
    CHECK (share ("modern_metal", 1.0f) >= 0.2f);
    CHECK (share ("modern_metal", 1.0f) > share ("modern_metal", 0.7f)); // scaled by power
    for (const char* s : { "basic_rock", "jazz_swing", "blues_rock", "hard_rock" })
    {
        INFO (s);
        CHECK (share (s, 1.0f) == 0.0f);
    }
}

TEST_CASE ("shipped library: no style keeps time on a crash; the drummer's lead hand moves there", "[reach][assets]")
{
    // The style keeps time on the hi-hat, and the drummer's
    // lead hand moves it to the crash in a section of heightened power (a chorus). A crash
    // written as the time-keeper plays a wall of crashes in every part.
    const auto crash = [] (Piece p) {
        return p == Piece::Crash1 || p == Piece::Crash2 || p == Piece::China || p == Piece::Splash;
    };
#ifdef DP_ASSETS_XML_DIR
    const std::filesystem::path dir = std::filesystem::path (DP_ASSETS_XML_DIR) / "styles";
#else
    const std::filesystem::path dir = "assets-xml/styles";
#endif
    int styles = 0;
    for (const auto& f : std::filesystem::directory_iterator (dir))
    {
        if (f.path().extension() != ".xml") continue;
        const auto s = shippedStyle (f.path().stem().string());
        ++styles;
        const std::size_t beats = std::max<std::size_t> (1, s.timeSignature.first);
        for (const auto& l : s.lanes)
        {
            if (! crash (l.piece)) continue;
            const auto certain = std::count_if (l.weights.begin(), l.weights.end(), [] (float w) { return w >= 1.0f; });
            INFO (f.path().stem().string() << " " << toString (l.piece));
            CHECK ((std::size_t) certain * 2 < beats); // an accent, never the beat
        }
    }
    CHECK (styles > 0);

    // The metal drummer: hats in a verse, crashes in a chorus, at the same song power.
    const auto rex = shippedDrummer ("rex");
    for (const char* stem : { "metal_blast_beat", "modern_metal" })
    {
        INFO (stem);
        const auto s = shippedStyle (stem);
        int verseHat = 0, verseCrash = 0, chorusHat = 0, chorusCrash = 0;
        const auto tally = [] (const Bar& b, int& hat, int& crash1) {
            for (const auto& e : b.groove)
            {
                hat += e.piece == Piece::ClosedHat;
                crash1 += e.piece == Piece::Crash1;
            }
        };
        for (std::uint64_t seed = 0; seed < 32; ++seed)
        {
            tally (composeBarInSection (s, applyMoods (rex, {}, SectionKind::Verse), 0.8f, seed), verseHat, verseCrash);
            tally (composeBarInSection (s, applyMoods (rex, {}, SectionKind::Chorus), 0.8f, seed), chorusHat,
                   chorusCrash);
        }
        CHECK (verseHat > 4 * verseCrash);
        CHECK (chorusCrash > 4 * chorusHat);
    }
}

TEST_CASE ("shipped library: basic rock and jazz stay sober at full power", "[reach][assets]")
{
    for (const char* s : { "basic_rock", "jazz_swing", "bebop" })
        for (const char* d : { "rex", "wilde", "jerry" })
        {
            INFO (s << " x " << d);
            const auto ev = playedOver (shippedStyle (s), shippedDrummer (d), 1.0f, 64);
            CHECK (countOf (ev, Piece::Kick2) == 0);
            CHECK (countOf (ev, Piece::China) == 0);
        }
}

// --- The drummer's own gestures ----------------
// The style decides the groove; the gestures every drummer has on every kit --
// the crash that marks a section, the hi-hat foot -- come from the kit (the
// kit pass maps them to what it has). Genre flavours (2nd kick, china,
// tambourine) stay the style's reach; a style may refuse a gesture (avoid).

namespace
{
/** A ride-led 4/4 groove with no hat and no cymbal at all: kick, snare, 8th ride. */
StyleDef rideOnly()
{
    auto s = synth ({}, { Piece::Snare, Piece::HighTom });
    std::vector<float> eighths (16, 0.0f);
    for (int t = 0; t < 16; t += 2) eighths[(std::size_t) t] = 1.0f;
    s.lanes.back() = lane (Piece::Ride, Limb::RightHand, eighths);
    s.fillRules.density = 0.5f;
    return s;
}
} // namespace

TEST_CASE ("every style lets the drummer crash and chick the hat foot; flavours stay in the reach", "[reach][gesture]")
{
    const auto cap = gestureCapacity (rideOnly());
    CHECK (cap.count (Piece::Crash1));
    CHECK (cap.count (Piece::PedalHat));
    CHECK (cap.count (Piece::RideBell)); // the bell is part of the ride
    for (Piece p : { Piece::Kick2, Piece::China, Piece::Tambourine, Piece::ClosedHat, Piece::OpenHat })
        CHECK_FALSE (cap.count (p));
    // A style may refuse a gesture.
    auto brush = rideOnly();
    brush.avoid = { Piece::Crash1 };
    CHECK_FALSE (gestureCapacity (brush).count (Piece::Crash1));
}

TEST_CASE ("a fill crashes on the next downbeat even when the style lists no cymbal", "[reach][gesture][fill]")
{
    FillDials d;
    d.endCrash = 1.0f;
    int crashes = 0;
    for (std::uint64_t seed = 0; seed < 16; ++seed)
    {
        const auto f = composeFill (rideOnly(), PersonaDef{}, 0.8f, seed, FillPowerProfile::Constant, d);
        crashes += f.landing && f.landing->piece == Piece::Crash1;
    }
    CHECK (crashes == 16);
    auto brush = rideOnly();
    brush.avoid = { Piece::Crash1 };
    const auto f = composeFill (brush, PersonaDef{}, 0.8f, 1, FillPowerProfile::Constant, d);
    for (const auto& e : f.events) CHECK (e.piece != Piece::Crash1);
    CHECK_FALSE ((f.landing && f.landing->piece == Piece::Crash1));
}

TEST_CASE ("cymbal accents play in a style that lists no cymbal", "[reach][gesture][cymbals]")
{
    const auto played = playedOver (rideOnly(), accentPersona (only (&AccentElement::cymbals)), 1.0f, 64);
    CHECK (countOf (played, Piece::Crash1) > 0);
}

TEST_CASE ("with no hi-hat in the style, an opening rings the ride bell and the foot keeps time", "[reach][gesture]")
{
    // The open-hat habit: the hand rides the ride, so the bell speaks instead.
    const auto opened = playedOver (rideOnly(), accentPersona (only (&AccentElement::openHats)), 1.0f, 64);
    CHECK (countOf (opened, Piece::OpenHat) == 0);
    CHECK (countOf (opened, Piece::RideBell) > 0);
    for (const auto& e : opened)
        if (e.piece == Piece::RideBell) CHECK (e.tick % 4 != 0); // an off-beat, like the opening

    // The lead hand's foot: the hand is already off the hat, so the left foot chicks.
    PersonaDef p;
    LeadHandElement ph;
    ph.threshold = 0.5f;
    ph.routeTo = Piece::Ride;
    ph.foot = HihatFoot::Quarter;
    Element e;
    e.element = ph;
    p.personality.push_back (e);
    CHECK (countOf (playedOver (rideOnly(), p, 0.8f, 8), Piece::PedalHat) > 0);
    CHECK (countOf (playedOver (rideOnly(), p, 0.3f, 8), Piece::PedalHat) == 0); // below its power
}

TEST_CASE ("shipped library: every style lets a fill end on a crash, unless the genre refuses it",
           "[reach][gesture][assets]")
{
    namespace fs = std::filesystem;
    FillDials d;
    d.endCrash = 1.0f;
    int styles = 0;
    for (const auto& f : fs::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/styles"))
    {
        const auto st = shippedStyle (f.path().stem().string());
        INFO (f.path().stem().string());
        const bool refuses = std::find (st.avoid.begin(), st.avoid.end(), Piece::Crash1) != st.avoid.end();
        const auto fill = composeFill (st, shippedDrummer ("wilde"), 0.8f, 3, FillPowerProfile::Constant, d);
        const bool crashed =
            fill.landing && (fill.landing->piece == Piece::Crash1 || fill.landing->piece == Piece::Crash2);
        CHECK (crashed == ! refuses);
        ++styles;
    }
    CHECK (styles >= 50);
}

TEST_CASE ("shipped library: the Post-Punk styles suggest Boris, and his Power changes how much he plays in it",
           "[assets][power]")
{
    const auto boris = shippedDrummer ("boris");
    for (const char* s :
         { "post_punk", "tribal_toms", "wash_ballad", "jangle_drive", "open_hat_rush", "snare_bounce", "gloom_waltz" })
    {
        INFO (s);
        const auto st = shippedStyle (s);
        CHECK ((st.family == "Rock 80s & New Wave" || st.family == "Rock 90s-today"));
        CHECK (std::find (st.suggestedPersonas.begin(), st.suggestedPersonas.end(), boris.id)
               != st.suggestedPersonas.end());
        // Low power thins, full power escalates: the style's optional cells and busier variants
        // must give him room both ways (a flat style plays the same bar at every Power).
        CHECK (playedOver (st, boris, 1.0f).size() > playedOver (st, boris, 0.3f).size());
        CHECK (playedOver (st, boris, 1.0f).size() > playedOver (st, boris, 0.7f).size());
    }
}

TEST_CASE ("shipped library: every percussionist plays between the beats in every style, binary or ternary",
           "[assets][percussion]")
{
    namespace fs = std::filesystem;
    for (const char* who : { "percu", "bia", "nour" })
    {
        // The percussionist on the percussion style it plays when none is chosen: the first, by
        // name, of those that star it (as the plug-in picks it).
        auto p = shippedDrummer (who);
        std::optional<PercussionStyleDef> home;
        for (const auto& f : fs::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/percussion"))
        {
            std::ifstream in (f.path());
            std::stringstream text;
            text << in.rdbuf();
            const auto s = std::get<PercussionStyleDef> (loadPercussionStyleXml (text.str()));
            if (std::find (s.suggestedPersonas.begin(), s.suggestedPersonas.end(), p.id) != s.suggestedPersonas.end()
                && (! home || s.displayName < home->displayName))
                home = s;
        }
        REQUIRE (home.has_value());
        p = withPercussionStyle (p, *home);
        for (const auto& f : fs::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/styles"))
        {
            const auto st = shippedStyle (f.path().stem().string());
            INFO (who << " in " << f.path().stem().string());
            const auto beat =
                (std::uint16_t) std::max (1, barTicks (st) * st.timeSignature.second / 4 / st.timeSignature.first);
            int off = 0, all = 0;
            for (const auto& e : playedOver (st, p, 0.7f, 16))
            {
                ++all;
                if (e.tick % beat != 0) ++off;
            }
            CHECK (all >= 16 * 4);       // a part, not a few strokes
            CHECK (off * 4 >= all);      // at least a quarter of it between the beats
        }
    }
}
