// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include <catch2/catch_approx.hpp>

#include "dp_rt/bar_cache.hpp"
#include "dp_model/io.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>
#include <set>
#include <tuple>
#include <map>
#include <thread>

using namespace dp;

namespace
{
std::string slurp (const std::string& p)
{
    std::ifstream f (p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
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
{ return std::get<StyleDef> (loadStyleXml (slurp (dir() + "/styles/" + id + ".xml"))); }
PersonaDef persona (const std::string& id)
{ return std::get<PersonaDef> (loadPersonaXml (slurp (dir() + "/personas/" + id + ".xml"))); }

// Spin until a predicate holds or a timeout elapses (worker is async).
template <typename F> bool waitFor (F pred, int ms = 1000)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (ms);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (pred()) return true;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    return pred();
}
} // namespace

TEST_CASE ("the song's mood and each part's own reach playback and the exports alike", "[rt][mood]")
{
    // A drummer with a song mood that keeps the bass drum alone (the hands off).
    PersonaDef pe = persona ("marge");
    Mood feet;
    feet.id = "f33tf33t";
    feet.name = "Feet only";
    feet.powerBias = -1.0f; // the quietest it plays
    Tree off;
    off.type = "Element";
    off.props = { { "kind", "Accent" }, { "enabled", "false" } };
    feet.elements.push_back (off);
    pe.moods.push_back (feet);
    std::vector<Part> parts (2);
    parts[0].kind = SectionKind::Verse;
    parts[0].bars = 4;
    parts[1].kind = SectionKind::Verse;
    parts[1].bars = 4;
    parts[1].moodOverride = kNoMood; // this part: the drummer as written
    ComposeWorker w (style ("basic_rock"), pe, SongStructure (parts), 8);
    const ComposeParams params{ 0.8f, 1.0f, 0.0f };
    const auto notes = [] (const BarCache& c, std::size_t from, std::size_t to) {
        std::size_t n = 0;
        for (std::size_t b = from; b < to; ++b) n += c.bars[b].groove.size();
        return n;
    };
    const auto plain = w.composeBars (0, 8, params);
    w.setSongMood ("f33tf33t");
    const auto moody = w.composeBars (0, 8, params);
    CHECK (notes (*moody, 0, 3) < notes (*plain, 0, 3)); // part 1 plays the mood: quieter, sparser
    CHECK (notes (*moody, 4, 7) == notes (*plain, 4, 7)); // part 2 plays the drummer as written
    // A mood in half time plays what the part's own Half time plays.
    {
        PersonaDef half = persona ("marge");
        Mood slow;
        slow.id = "s10ws10w";
        slow.section = SectionKind::Bridge;
        slow.halfTime = true;
        half.moods.push_back (slow);
        std::vector<Part> one (1);
        one[0].kind = SectionKind::Bridge;
        one[0].bars = 4;
        std::vector<Part> flagged = one;
        flagged[0].halfTime = true;
        ComposeWorker byMood (style ("basic_rock"), half, SongStructure (one), 8);
        ComposeWorker byFlag (style ("basic_rock"), persona ("marge"), SongStructure (flagged), 8);
        const auto a = byMood.composeBars (0, 3, params);
        const auto b = byFlag.composeBars (0, 3, params);
        for (std::size_t k = 0; k < 3; ++k)
        {
            REQUIRE (a->bars[k].groove.size() == b->bars[k].groove.size());
            for (std::size_t e = 0; e < a->bars[k].groove.size(); ++e)
            {
                CHECK (a->bars[k].groove[e].tick == b->bars[k].groove[e].tick);
                CHECK (a->bars[k].groove[e].piece == b->bars[k].groove[e].piece);
            }
        }
    }
    // The worker's own window (what the audio thread plays) is the same as the export.
    w.request (0, params);
    REQUIRE (waitFor ([&] {
        const auto c = w.currentCache();
        return c && c->baseBar == 0 && c->bars.size() >= 8 && c->bars[0].groove.size() == moody->bars[0].groove.size();
    }));
}

TEST_CASE ("bar cache publishes an initial window at bar 0", "[rt]")
{
    ComposeWorker w (style ("basic_rock"), persona ("marge"), 8);
    auto c = w.currentCache();
    REQUIRE (c != nullptr);                 // available immediately, before any request
    REQUIRE (c->baseBar == 0);
    REQUIRE (c->bars.size() == 8);
    REQUIRE (c->bar (0) != nullptr);
    REQUIRE (c->bar (7) != nullptr);
    REQUIRE (c->bar (8) == nullptr);        // outside the window
}

TEST_CASE ("cached bar matches a direct composeBar (same seed)", "[rt]")
{
    auto st = style ("basic_rock");
    auto pe = persona ("marge");
    ComposeWorker w (st, pe, 4);
    auto c = w.currentCache();
    const std::uint64_t seed = ComposeWorker::barSeed (2);
    auto direct = composeBar (st, pe, 0.7f, seed);
    const Bar* cached = c->bar (2);
    REQUIRE (cached != nullptr);
    REQUIRE (cached->groove.size() == direct.groove.size()); // identical composition
}

TEST_CASE ("requesting new params recomposes the window", "[rt]")
{
    ComposeWorker w (style ("afrobeat"), persona ("marge"), 8);
    // Move the window forward and change power; the worker recomposes async.
    w.request (20, ComposeParams{ 0.2f, 1.0f });
    const bool moved = waitFor ([&] {
        auto c = w.currentCache();
        return c && c->params.power == 0.2f && c->bar (20) != nullptr;
    });
    REQUIRE (moved);
}

TEST_CASE ("a per-part style override changes that part's bars", "[rt]")
{
    // One-part arrangement. Baseline: global style basic_rock everywhere.
    SongStructure base (std::vector<Part>{ Part{ SectionKind::Verse, 4, 1 } });
    ComposeWorker w (style ("basic_rock"), persona ("marge"), base, 4);
    // Snapshot the baseline groove at bar 0.
    auto baseline = w.currentCache();
    REQUIRE (baseline != nullptr);
    const std::size_t baseNotes = baseline->bar (0)->groove.size();

    // Now the part overrides the style to afrobeat (markedly different lanes).
    SongStructure ov (
        std::vector<Part>{ Part{ SectionKind::Verse, 4, 1, /*styleOverride*/ "afrobeat", /*personaOverride*/ "" } });
    w.reconfigureStructure (ov);
    w.setOverrides ({ { "afrobeat", style ("afrobeat") } }, {});

    const bool changed = waitFor ([&] {
        auto c = w.currentCache();
        return c && c->bar (0) != nullptr && c->bar (0)->groove.size() != baseNotes;
    });
    REQUIRE (changed); // the override style drives this part, not the global one
}

TEST_CASE ("global Timing param shifts every hit off the beat", "[rt][timing]")
{
    auto st = style ("basic_rock");
    auto pe = persona ("marge");
    ComposeWorker w (st, pe, 4);

    // Baseline (timing 0): capture each hit's micro-timing at bar 0.
    auto base = w.currentCache();
    REQUIRE (base != nullptr);
    std::vector<float> baseMt;
    for (const auto& e : base->bar (0)->groove) baseMt.push_back (e.microTimingMs);
    REQUIRE (! baseMt.empty());

    // Lay back (+1 -> +20 ms on every event).
    w.request (0, ComposeParams{ 0.7f, 1.0f, 1.0f });
    const bool shifted = waitFor ([&] {
        auto c = w.currentCache();
        return c && c->params.timing == 1.0f && c->bar (0) != nullptr;
    });
    REQUIRE (shifted);

    auto c = w.currentCache();
    const auto& g = c->bar (0)->groove;
    REQUIRE (g.size() == baseMt.size());               // same notes, only shifted
    for (std::size_t i = 0; i < g.size(); ++i) REQUIRE (g[i].microTimingMs == Catch::Approx (baseMt[i] + 20.0f));
}

TEST_CASE ("composeBars gives exactly the bars playback plays (exports share it)", "[rt][export]")
{
    // A song with fills (a part boundary) and a flam drummer: every off-line
    // view (.mid, report, JSON) must see the same events as the audio cache.
    SongStructure song ({ { SectionKind::Verse, 2, 2 }, { SectionKind::Chorus, 2, 1 } });
    ComposeWorker w (style ("basic_rock"), persona ("terry"), song, 8);
    const ComposeParams params{ 0.78f, 0.9f, -0.3f };
    w.request (1, params);
    REQUIRE (waitFor ([&] {
        auto c = w.currentCache();
        return c && c->params == params;
    }));
    const auto played = w.currentCache();
    const auto offline = w.composeBars (played->baseBar, played->bars.size(), params);

    REQUIRE (offline->bars.size() == played->bars.size());
    bool anyFill = false;
    for (std::size_t i = 0; i < played->bars.size(); ++i)
    {
        const Bar& a = played->bars[i];
        const Bar& b = offline->bars[i];
        anyFill = anyFill || a.isFill;
        REQUIRE (a.isFill == b.isFill);
        REQUIRE (a.groove.size() == b.groove.size());
        for (std::size_t k = 0; k < a.groove.size(); ++k)
        {
            REQUIRE (a.groove[k].tick == b.groove[k].tick);
            REQUIRE (a.groove[k].piece == b.groove[k].piece);
            REQUIRE (a.groove[k].velocity == b.groove[k].velocity);
            REQUIRE (a.groove[k].microTimingMs == b.groove[k].microTimingMs);
            REQUIRE (a.groove[k].articulation == b.groove[k].articulation);
            REQUIRE (a.groove[k].origin == b.groove[k].origin);
        }
    }
    REQUIRE (anyFill); // the window really covers a fill bar
}

TEST_CASE ("the user's notes play on their bars and stay through a recompose and a Power change", "[rt][edits]")
{
    SongStructure song ({ { SectionKind::Verse, 2, 2 }, { SectionKind::Chorus, 2, 1 } });
    ComposeWorker w (style ("basic_rock"), persona ("terry"), song, 8);
    BarEdits edits;
    setNoteEdit (edits, *editKey (song, 1, EditScope::Bar), NoteEdit{ 2, Piece::Snare, 111 });
    setNoteEdit (edits, *editKey (song, 0, EditScope::Repeats), NoteEdit{ 0, Piece::Kick, 0 }); // silent
    w.setBarEdits (edits);
    const auto mine = [] (const Bar& bar) {
        return std::count_if (bar.locked.begin(), bar.locked.end(), [] (const Event& e) {
            return e.tick == 2 && e.piece == Piece::Snare && e.velocity == 111 && e.origin == NoteOrigin::Edit;
        });
    };
    const auto kickOnOne = [] (const Bar& bar) {
        return std::any_of (bar.groove.begin(), bar.groove.end(),
                            [] (const Event& e) { return e.tick == 0 && e.piece == Piece::Kick; });
    };
    for (const float power : { 0.4f, 0.9f })
    {
        const auto bars = w.composeBars (0, 4, ComposeParams{ power, 0.9f, 0.0f });
        CHECK (mine (bars->bars[1]) == 1);
        CHECK (mine (bars->bars[3]) == 0); // the repeat of bar 1 is another bar
        CHECK_FALSE (kickOnOne (bars->bars[0]));
        CHECK_FALSE (kickOnOne (bars->bars[2])); // the repeat: the edit is on every repeat
        CHECK (kickOnOne (bars->bars[1]));
    }
    // A part inserted before: the edit follows its part.
    std::vector<Part> parts = song.parts();
    parts.insert (parts.begin(), Part{ SectionKind::Intro, 1, 1 });
    w.reconfigureStructure (SongStructure (parts));
    const auto moved = w.composeBars (0, 5, ComposeParams{ 0.7f, 0.9f, 0.0f });
    CHECK (mine (moved->bars[1]) == 0);
    CHECK (mine (moved->bars[2]) == 1);
}

TEST_CASE ("a fill bar's fill notes are marked as the fill, the groove before it is not", "[rt][origin]")
{
    SongStructure song ({ { SectionKind::Verse, 2, 2 }, { SectionKind::Chorus, 2, 1 } });
    ComposeWorker w (style ("basic_rock"), persona ("terry"), song, 8);
    const ComposeParams params{ 0.78f, 0.9f, 0.0f };
    const auto bars = w.composeBars (0, 6, params);
    int fills = 0;
    bool landed = false; // the bar before had a landing crash
    for (const auto& bar : bars->bars)
    {
        if (landed)
            CHECK (std::any_of (bar.groove.begin(), bar.groove.end(),
                                [] (const Event& e) { return e.origin == NoteOrigin::Fill && e.tick == 0; }));
        landed = bar.landing.has_value();
        // Only a fill bar has fill notes past its downbeat, and every fill bar has some (the
        // downbeat of the bar after a fill holds its landing crash, a fill note too).
        const bool anyFillNote = std::any_of (bar.groove.begin(), bar.groove.end(), [] (const Event& e) {
            return e.origin == NoteOrigin::Fill && e.tick > 0;
        });
        CHECK (anyFillNote == bar.isFill);
        if (! bar.isFill) continue;
        ++fills;
        // The fill takes over from its first note: before it, only the groove (and its accents).
        std::uint16_t from = 0xFFFF;
        for (const auto& e : bar.groove)
            if (e.origin == NoteOrigin::Fill) from = std::min (from, e.tick);
        for (const auto& e : bar.groove)
            if (e.tick < from) CHECK (e.origin != NoteOrigin::Fill);
        if (bar.landing) CHECK (bar.landing->origin == NoteOrigin::Fill);
    }
    CHECK (fills > 0);
}

TEST_CASE ("a style played with brushes brushes the whole bar, its fills too", "[rt][sticks]")
{
    SongStructure song ({ { SectionKind::Verse, 2, 2 }, { SectionKind::Chorus, 2, 1 } });
    auto brushed = style ("basic_rock");
    brushed.sticks = Articulation::Brush;
    ComposeWorker w (brushed, persona ("terry"), song, 8);
    const ComposeParams params{ 0.78f, 0.9f, -0.3f };
    w.request (1, params);
    REQUIRE (waitFor ([&] {
        auto c = w.currentCache();
        return c && c->params == params;
    }));
    const auto cache = w.currentCache();
    int snares = 0, brushedSnares = 0, fillStrokes = 0;
    for (const auto& bar : cache->bars)
        for (const auto& e : bar.groove)
        {
            if (e.piece == Piece::Snare && e.articulation != Articulation::Grace)
            {
                ++snares;
                brushedSnares += e.articulation == Articulation::Brush ? 1 : 0;
            }
            if (bar.isFill && e.articulation == Articulation::Brush) ++fillStrokes;
            if (e.piece == Piece::Kick) CHECK (e.articulation != Articulation::Brush); // a foot
        }
    CHECK (snares > 0);
    CHECK (brushedSnares == snares);
    CHECK (fillStrokes > 0);
    // The song's final hit (the bar after the last): the crash brushed too.
    const auto ending = w.composeBars (song.totalBars(), 1, params);
    bool crash = false;
    for (const auto& e : ending->bars[0].groove)
        if (e.piece == Piece::Crash1)
        {
            crash = true;
            CHECK (e.articulation == Articulation::Brush);
        }
    CHECK (crash);
}

TEST_CASE ("a part's fill Power mode reaches the played fill", "[rt][fill]")
{
    // The worker used to compose every fill with the Constant profile; the
    // part's (or drummer's) Power mode must now shape the played fill.
    auto meanFirstHalf = [] (FillPowerProfile pp) {
        FillDials d;
        d.endCrash = 0.0f;
        d.powerProfile = pp;
        std::vector<Part> parts (2);
        parts[0].kind = SectionKind::Verse;
        parts[0].bars = 4;
        parts[0].fillOverride = d;
        parts[1].kind = SectionKind::Chorus;
        ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure (parts), 8);
        const auto bars = w.composeBars (0, 5, ComposeParams{ 0.7f, 1.0f, 0.0f });
        const Bar& fill = bars->bars[3]; // last bar of the verse: its transition fill
        REQUIRE (fill.isFill);
        double sum = 0;
        int n = 0;
        for (const auto& e : fill.groove)
            if (e.tick < 8)
            {
                sum += e.velocity;
                ++n;
            }
        REQUIRE (n > 0);
        return sum / n;
    };
    REQUIRE (meanFirstHalf (FillPowerProfile::RampUp) < meanFirstHalf (FillPowerProfile::Constant));
}

TEST_CASE ("Accents: the global setting scales a drummer's accents, a part's own wins", "[rt][accent]")
{
    // Kai (high energy, many accents) on hard rock, at a power where his
    // escalated doses are not yet capped at 1 (at full power they saturate).
    auto count = [] (const std::shared_ptr<const BarCache>& c, std::size_t from, std::size_t to) {
        long n = 0;
        for (std::size_t b = from; b < to; ++b) n += (long) c->bars[b].groove.size();
        return n;
    };
    std::vector<Part> parts (2);
    parts[0].kind = SectionKind::Verse;
    parts[0].bars = 8;
    parts[0].transitionFill = 2; // no fills: compare grooves only
    parts[1].kind = SectionKind::Verse;
    parts[1].bars = 8;
    parts[1].transitionFill = 2;
    parts[1].accents = 0.0f; // this part: no accents, whatever the global
    ComposeWorker w (style ("hard_rock"), persona ("kai"), SongStructure (parts), 8);
    auto at = [&w] (float accents) {
        return w.composeBars (0, 16, ComposeParams{ 0.65f, 1.0f, 0.0f, 4, 4, accents });
    };
    const auto none = at (0.0f), own = at (1.0f), twice = at (2.0f);
    REQUIRE (count (none, 0, 8) < count (own, 0, 8));
    REQUIRE (count (own, 0, 8) < count (twice, 0, 8));
    // Part 2 overrides to 0: identical whatever the global setting.
    REQUIRE (count (none, 8, 16) == count (twice, 8, 16));
}

TEST_CASE ("a burst of requests ends on the last one, never a torn mix", "[rt][request]")
{
    ComposeWorker w (style ("basic_rock"), persona ("marge"), 4);
    std::atomic<bool> stop{ false };
    // A UI thread reconfiguring meanwhile (forced recomposes, lock traffic).
    std::thread ui ([&] {
        while (! stop.load()) w.setBarEdits ({});
    });
    // The "audio thread": every field of a request carries the same value, so a
    // request read half-old / half-new shows up as mismatched fields.
    ComposeParams last{};
    for (int i = 1; i <= 2000; ++i)
    {
        const float v = (float) (i % 100) / 100.0f;
        last = ComposeParams{ v, v, v, 4, 4, v };
        w.request ((std::uint64_t) (i % 50), last);
    }
    stop = true;
    ui.join();

    REQUIRE (waitFor ([&] {
        auto c = w.currentCache();
        return c && c->params == last;
    }));
    const auto p = w.currentCache()->params;
    CHECK (p.power == p.percLimit);
    CHECK (p.power == p.timing);
    CHECK (p.power == p.accents);
}

namespace
{
/**
 * The transition-fill bar of a 2-part song (Verse 2 bars, Chorus 2 bars):
 * bar 1 ends the Verse, so it is the fill bar.
 * @param p the drummer (its fillDefaults shape the fill).
 * @return the composed fill bar.
 */
Bar transitionFillBar (const PersonaDef& p, float power = ComposeParams{}.power)
{
    SongStructure song ({ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 2, 1 } });
    ComposeWorker w (style ("basic_rock"), p, song, 4);
    ComposeParams params;
    params.power = power;
    const auto bars = w.composeBars (0, 4, params);
    REQUIRE (bars->bars.size() == 4);
    REQUIRE (bars->bars[1].isFill);
    return bars->bars[1];
}

bool isHatPiece (Piece p)
{ return p == Piece::ClosedHat || p == Piece::HalfOpenHat || p == Piece::OpenHat || p == Piece::PedalHat; }
} // namespace

TEST_CASE ("a short fill lets the groove play the beats before it", "[rt][fill]")
{
    auto p = persona ("marge");
    p.fillDefaults.lengthBeats = 1; // a one-beat fill at the end of a 4/4 bar
    p.fillDefaults.lengthVary = 0.0f;
    p.fillDefaults.densityScale = 4.0f; // dense enough that the beat is never left empty
    const Bar bar = transitionFillBar (p);
    // The first three beats are the groove (kick on the downbeat, hats), not silence.
    bool downbeatKick = false, earlyHat = false;
    for (const auto& e : bar.groove)
    {
        downbeatKick = downbeatKick || (e.tick == 0 && e.piece == Piece::Kick);
        earlyHat = earlyHat || (e.tick < 12 && isHatPiece (e.piece));
    }
    CHECK (downbeatKick);
    CHECK (earlyHat);
}

TEST_CASE ("a Groove fill keeps a chatty hat's half-open slips with the rest of its hi-hat", "[rt][fill]")
{
    auto p = persona ("stew"); // the chatty hi-hat: half-open sixteenth slips
    p.fillDefaults.fillType = FillType::Groove;
    p.fillDefaults.lengthBeats = 0;
    // Its groove alone opens some slips half way; the Groove fill bar must keep them.
    int half = 0;
    for (std::uint64_t seed = 0; seed < 16 && half == 0; ++seed)
        for (const auto& e : composeBar (style ("basic_rock"), p, 0.9f, seed).groove)
            half += e.piece == Piece::HalfOpenHat ? 1 : 0;
    REQUIRE (half > 0);
    // Sixteen two-bar parts: every second bar is a transition fill, so the slips have room to show.
    const SongStructure song ({ { SectionKind::Verse, 2, 1 },
                                { SectionKind::Chorus, 2, 1 },
                                { SectionKind::Verse, 2, 1 },
                                { SectionKind::Chorus, 2, 1 },
                                { SectionKind::Verse, 2, 1 },
                                { SectionKind::Chorus, 2, 1 },
                                { SectionKind::Verse, 2, 1 },
                                { SectionKind::Chorus, 2, 1 },
                                { SectionKind::Verse, 2, 1 },
                                { SectionKind::Chorus, 2, 1 },
                                { SectionKind::Verse, 2, 1 },
                                { SectionKind::Chorus, 2, 1 },
                                { SectionKind::Verse, 2, 1 },
                                { SectionKind::Chorus, 2, 1 },
                                { SectionKind::Verse, 2, 1 },
                                { SectionKind::Chorus, 2, 1 } });
    ComposeWorker w (style ("basic_rock"), p, song, 4);
    ComposeParams params;
    params.power = 0.9f;
    int fills = 0, kept = 0;
    const auto composed = w.composeBars (0, 32, params); // held: a temporary's bars would dangle
    for (const auto& bar : composed->bars)
        if (bar.isFill)
        {
            ++fills;
            for (const auto& e : bar.groove) kept += e.piece == Piece::HalfOpenHat ? 1 : 0;
        }
    REQUIRE (fills > 8);
    CHECK (kept > 0);
}

TEST_CASE ("a Groove fill keeps the groove's hi-hat through the fill", "[rt][fill]")
{
    auto p = persona ("marge");
    p.fillDefaults.fillType = FillType::Groove;
    p.fillDefaults.lengthBeats = 0; // the whole bar is fill
    const Bar bar = transitionFillBar (p);
    std::set<std::uint16_t> hatTicks;
    for (const auto& e : bar.groove)
        if (isHatPiece (e.piece)) hatTicks.insert (e.tick);
    CHECK (hatTicks.size() >= 4); // the hat keeps time across the bar
    CHECK (*hatTicks.rbegin() >= 8); // ... into the second half too
    // And one limb never strikes twice on a tick (playability still holds).
    std::map<std::pair<std::uint16_t, Limb>, int> strokes;
    for (const auto& e : bar.groove)
        if (e.articulation != Articulation::Grace) CHECK (++strokes[{ e.tick, e.limb }] == 1);
}

namespace
{
/**
 * Compose the first bars of "Intro (introBars) + Verse 2".
 * @param introBars Intro length.
 * @param sig host meter (num, den); the style must support it.
 * @param styleId the style.
 * @param introOverride an optional per-part intro override.
 * @param drummer the drummer (file stem).
 * @param base first bar of the window; count bars from there (0 = the song).
 * @return the composed window.
 */
std::shared_ptr<const BarCache> introSong (std::uint16_t introBars, std::pair<std::uint8_t, std::uint8_t> sig,
                                           const std::string& styleId,
                                           std::optional<IntroDials> introOverride = IntroDials{},
                                           const std::string& drummer = "marge", std::uint64_t base = 0)
{
    Part intro;
    intro.kind = SectionKind::Intro;
    intro.bars = introBars;
    intro.introOverride = introOverride;
    Part verse;
    verse.kind = SectionKind::Verse;
    verse.bars = 2;
    ComposeWorker w (style (styleId), persona (drummer), SongStructure ({ intro, verse }), 4);
    ComposeParams params;
    params.sigNum = sig.first;
    params.sigDen = sig.second;
    return w.composeBars (base, (std::size_t) (introBars + 2 - base), params);
}

std::vector<const Event*> piecesOf (const Bar& bar, Piece p)
{
    std::vector<const Event*> out;
    for (const auto& e : bar.groove)
        if (e.piece == p) out.push_back (&e);
    return out;
}
} // namespace

TEST_CASE ("an Intro counts in with sticks, rolls into the song, lands on a crash", "[rt][intro]")
{
    const auto c = introSong (2, { 4, 4 }, "basic_rock");
    // Bar 1: the count-in -- four clicks, nothing else.
    const Bar& count = c->bars[0];
    REQUIRE (piecesOf (count, Piece::Sticks).size() == 4);
    CHECK (count.groove.size() == 4);
    CHECK_FALSE (count.isFill);
    // Bar 2: groove, then a crescendo roll on the last beat instead of a fill.
    const Bar& last = c->bars[1];
    CHECK_FALSE (last.isFill);
    const auto roll = piecesOf (last, Piece::Snare);
    std::vector<const Event*> lastBeat;
    for (const auto* e : roll)
        if (e->tick >= 12) lastBeat.push_back (e);
    REQUIRE (lastBeat.size() == 4);
    CHECK (lastBeat.back()->velocity > lastBeat.front()->velocity);
    CHECK (! piecesOf (last, Piece::Kick).empty()); // the groove plays before the roll
    // Verse bar 1: a crash on the downbeat.
    bool crashOnOne = false;
    for (const auto* e : piecesOf (c->bars[2], Piece::Crash1)) crashOnOne = crashOnOne || e->tick == 0;
    CHECK (crashOnOne);
}

TEST_CASE ("the count-in follows the meter: five clicks in 5/4", "[rt][intro]")
{
    const auto c = introSong (2, { 5, 4 }, "prog_5_4");
    CHECK (piecesOf (c->bars[0], Piece::Sticks).size() == 5);
}

TEST_CASE ("a one-bar Intro counts three and rolls the fourth beat", "[rt][intro]")
{
    const auto c = introSong (1, { 4, 4 }, "basic_rock");
    const Bar& b = c->bars[0];
    CHECK (piecesOf (b, Piece::Sticks).size() == 3);
    CHECK (piecesOf (b, Piece::Snare).size() == 4); // 16ths of beat 4
    CHECK_FALSE (b.isFill);
}

TEST_CASE ("an Intro set to the plain groove opens on the groove", "[rt][intro]")
{
    const auto c =
        introSong (2, { 4, 4 }, "basic_rock", IntroDials{ CountIn::None, IntroBody::Groove, IntroPickup::None });
    CHECK (piecesOf (c->bars[0], Piece::Sticks).empty());
    CHECK (! piecesOf (c->bars[0], Piece::Kick).empty());
}

TEST_CASE ("an Intro plays a sober groove: no ghost, no tom, no 16th, where the song plays them", "[rt][intro]")
{
    const auto c =
        introSong (3, { 4, 4 }, "modern_funk", IntroDials{ CountIn::None, IntroBody::Groove, IntroPickup::None });
    const auto busy = [] (const Bar& b) {
        int loudestSnare = 0, n = 0;
        for (const auto& e : b.groove)
            if (e.piece == Piece::Snare) loudestSnare = std::max<int> (loudestSnare, e.velocity);
        for (const auto& e : b.groove)
            n += e.tick % 2 == 1 || (e.piece == Piece::Snare && e.velocity * 10 < loudestSnare * 6)
                || e.piece == Piece::HighTom || e.piece == Piece::HighMidTom || e.piece == Piece::FloorTom;
        return n;
    };
    REQUIRE (busy (c->bars[3]) > 0); // the verse plays its ghosts and 16ths
    for (std::size_t b = 0; b < 3; ++b)
    {
        INFO ("intro bar " << b);
        if (c->bars[b].isFill) continue; // its fill into the song is a fill
        CHECK (busy (c->bars[b]) == 0);
        CHECK_FALSE (c->bars[b].groove.empty());
    }
}

TEST_CASE ("odd and compound Intros: count the pulses, roll the last, crash in", "[rt][intro]")
{
    struct Case
    {
        const char* style;
        std::pair<std::uint8_t, std::uint8_t> sig;
        std::vector<std::uint16_t> clicks; // count-in ticks (16th grid)
        std::uint16_t rollFrom, barEnd;
        bool hasCrash; // the landing crash: every kit's, even in a style that lists none
    };
    for (const Case& k : { Case{ "odd_7_8", { 7, 8 }, { 0, 4, 8 }, 8, 14, true },      // 2+2+3
                           Case{ "soul_ballad", { 6, 8 }, { 0, 6 }, 6, 12, true },     // dotted quarters
                           Case{ "odd_7_8", { 4, 4 }, { 0, 4, 8, 12 }, 12, 16, true } }) // 7/8 style, 4/4 host
    {
        INFO (k.style << " in " << (int) k.sig.first << "/" << (int) k.sig.second);
        const auto c = introSong (2, k.sig, k.style);
        std::vector<std::uint16_t> clicks;
        for (const auto* e : piecesOf (c->bars[0], Piece::Sticks)) clicks.push_back (e->tick);
        CHECK (clicks == k.clicks);
        // The roll covers the last pulse to the bar line, one stroke per tick.
        std::set<std::uint16_t> rolled;
        for (const auto& e : c->bars[1].groove)
            if (e.articulation == Articulation::Roll) rolled.insert (e.tick);
        CHECK (rolled.size() == (std::size_t) (k.barEnd - k.rollFrom));
        CHECK ((! rolled.empty() && *rolled.begin() == k.rollFrom && *rolled.rbegin() == k.barEnd - 1));
        bool crash = false;
        for (const auto& e : c->bars[2].groove)
            crash = crash || (e.tick == 0 && (e.piece == Piece::Crash1 || e.piece == Piece::Crash2));
        CHECK (crash == k.hasCrash);
    }
}

TEST_CASE ("a Soundless drummer's Intro stays silent; no roll means no crash-in", "[rt][intro]")
{
    const auto quiet = introSong (2, { 4, 4 }, "basic_rock", IntroDials{}, "soundless");
    for (const auto& b : quiet->bars) CHECK (b.groove.empty());

    // Roll off: the Verse opens on its own groove, no crash forced on it.
    const auto noRoll =
        introSong (2, { 4, 4 }, "basic_rock", IntroDials{ CountIn::Sticks, IntroBody::Groove, IntroPickup::None });
    const auto withRoll = introSong (2, { 4, 4 }, "basic_rock");
    const auto crashes = [] (const Bar& b) {
        return std::count_if (b.groove.begin(), b.groove.end(), [] (const Event& e) {
            return e.tick == 0 && (e.piece == Piece::Crash1 || e.piece == Piece::Crash2);
        });
    };
    CHECK (crashes (withRoll->bars[2]) == 1);
    CHECK (crashes (noRoll->bars[2]) <= crashes (withRoll->bars[2]));
}

TEST_CASE ("the Intro -> Verse crossing is the same whatever window composed it", "[rt][intro]")
{
    // crashIn looks back at the previous part and the jitter bound at the
    // previous bar: a window starting on the Verse must give the same bars.
    const auto whole = introSong (2, { 4, 4 }, "basic_rock", IntroDials{}, "wilde");
    const auto fromVerse = introSong (2, { 4, 4 }, "basic_rock", IntroDials{}, "wilde", 2);
    for (std::size_t i = 0; i < fromVerse->bars.size(); ++i)
    {
        const auto& a = whole->bars[2 + i].groove;
        const auto& b = fromVerse->bars[i].groove;
        REQUIRE (a.size() == b.size());
        for (std::size_t k = 0; k < a.size(); ++k)
        {
            CHECK (a[k].piece == b[k].piece);
            CHECK (a[k].microTimingMs == b[k].microTimingMs);
        }
    }
}

TEST_CASE ("the limb speed limit keeps a bar the same whatever window composed it", "[rt][limb]")
{
    // Bounding a bar's first strokes against the previous bar must not make
    // bar 5 depend on where the playback / export window started.
    SongStructure song ({ { SectionKind::Verse, 4, 2 }, { SectionKind::Chorus, 4, 1 } });
    ComposeWorker w (style ("mambo"), persona ("wilde"), song, 4);
    const ComposeParams params{ 1.0f, 1.0f, 0.0f };
    const auto whole = w.composeBars (0, 12, params);
    for (const std::uint64_t base : { 1, 5, 7 })
    {
        const auto part = w.composeBars (base, 3, params);
        for (std::size_t i = 0; i < part->bars.size(); ++i)
        {
            INFO ("window at " << base << ", bar " << base + i);
            const auto& a = whole->bars[base + i].groove;
            const auto& b = part->bars[i].groove;
            REQUIRE (a.size() == b.size());
            for (std::size_t k = 0; k < a.size(); ++k)
            {
                CHECK (a[k].tick == b[k].tick);
                CHECK (a[k].microTimingMs == b[k].microTimingMs);
            }
        }
    }
}

TEST_CASE ("an idle worker backs off yet still serves a request fast", "[rt][worker]")
{
    // A stopped transport sends no request: the worker polls slower (no 1000
    // wakes/s per instance), and the next request is served within a bar's
    // breath anyway.
    ComposeWorker w (style ("basic_rock"), persona ("marge"), 8);
    std::this_thread::sleep_for (std::chrono::milliseconds (300)); // idle: fully backed off
    const auto t0 = std::chrono::steady_clock::now();
    w.request (40, ComposeParams{ 0.5f, 1.0f });
    const bool served = waitFor ([&] {
        auto c = w.currentCache();
        return c && c->bar (40) != nullptr;
    });
    REQUIRE (served);
    // A backed-off poll is 16 ms (kIdlePoll) plus the composing; 500 ms leaves room for a runner
    // under load or TSan, and is still half a bar at 120 BPM.
    CHECK (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds (500));
}

TEST_CASE ("a part's style override must share the song's grid", "[rt][override]")
{
    // One grid per song (manual: the bar is a 16th grid; swing is the
    // part's shuffle). A 12-cell ternary style on a part of a 16-grid
    // song would play its tick 6 (mid-bar) at 6/16: it is not used -- the part
    // plays the global style. A same-grid override is used.
    const auto global = style ("basic_rock");
    const auto ternary = style ("jazz_swing");
    const auto straight = style ("hard_rock");
    REQUIRE (global.subdivision == 16);
    REQUIRE (ternary.subdivision == 12);
    REQUIRE (straight.subdivision == 16);
    const auto compose = [&] (const std::string& overrideId) {
        Part p;
        p.kind = SectionKind::Verse;
        p.bars = 4;
        p.styleOverride = overrideId;
        ComposeWorker w (global, persona ("marge"), SongStructure ({ p }), 4);
        w.setOverrides ({ { ternary.id, ternary }, { straight.id, straight } }, {});
        return w.composeBars (0, 4, ComposeParams{});
    };
    const auto plain = compose ("");
    const auto withTernary = compose (ternary.id);
    const auto withStraight = compose (straight.id);
    bool straightDiffers = false;
    for (std::size_t b = 0; b < 4; ++b)
    {
        const auto& a = plain->bars[b].groove;
        const auto& t = withTernary->bars[b].groove;
        REQUIRE (a.size() == t.size());
        for (std::size_t k = 0; k < a.size(); ++k)
        {
            CHECK (a[k].tick == t[k].tick);
            CHECK (a[k].piece == t[k].piece);
        }
        straightDiffers = straightDiffers || withStraight->bars[b].groove.size() != a.size();
    }
    CHECK (straightDiffers); // the same-grid override really plays
}

TEST_CASE ("a swung style pushes its off-beats by its swing, at the song's tempo; a part may play it straight",
           "[rt][swing]")
{
    // The style's swing is a share of the way to the triplet: 1 puts the off-beat eighth on the
    // last third of the beat. At 60 BPM a beat is 1 s, so full swing is 1/6 s late.
    auto swung = style ("basic_rock");
    swung.swing = 1.0f;
    swung.swingNote = 8;
    const auto lateness = [&] (const StyleDef& s, std::optional<PartPocket> pocket, float bpm) {
        Part p;
        p.kind = SectionKind::Verse;
        p.bars = 2;
        p.pocketOverride = pocket;
        ComposeWorker w (s, persona ("marge"), SongStructure ({ p }), 2);
        ComposeParams cp;
        cp.bpm = bpm;
        const auto cache = w.composeBars (0, 2, cp);
        // The off-beat eighths against the beats: the persona's own feel is in both.
        float off = 0.0f, on = 0.0f;
        int nOff = 0, nOn = 0;
        for (const auto& bar : cache->bars)
            for (const auto& e : bar.groove)
                if (e.piece == Piece::ClosedHat)
                {
                    if (e.tick % 4 == 2) off += e.microTimingMs, ++nOff;
                    if (e.tick % 4 == 0) on += e.microTimingMs, ++nOn;
                }
        REQUIRE (nOff > 0);
        REQUIRE (nOn > 0);
        return off / (float) nOff - on / (float) nOn;
    };
    CHECK (std::abs (lateness (style ("basic_rock"), std::nullopt, 60.0f)) < 3.0f); // straight
    CHECK (lateness (swung, std::nullopt, 60.0f) == Catch::Approx (1000.0f / 6.0f).margin (3.0f));
    CHECK (lateness (swung, std::nullopt, 120.0f) == Catch::Approx (500.0f / 6.0f).margin (3.0f));
    PartPocket straight;
    straight.shuffle = 0; // the part plays it straight
    CHECK (std::abs (lateness (swung, straight, 60.0f)) < 3.0f);
    PartPocket styles; // a pocket left on the style's swing (the default)
    CHECK (styles.shuffle == kShuffleFromStyle);
    CHECK (lateness (swung, styles, 60.0f) == Catch::Approx (1000.0f / 6.0f).margin (3.0f));
}

TEST_CASE ("a part keeps one of its style's patterns through all its bars, unless it names one", "[rt][patterns]")
{
    const auto s = style ("reggae");
    REQUIRE (s.patterns.size() >= 2);
    PersonaDef plain; // no habit, no fill dials: the lanes as written
    plain.id = "plain";
    std::set<std::set<std::uint16_t>> acrossParts;
    for (std::uint32_t uid = 1; uid <= 12; ++uid)
    {
        Part p;
        p.kind = SectionKind::Verse;
        p.bars = 8;
        p.uid = uid;
        p.repetitionFill = 2; // no fill: every bar is the groove
        p.transitionFill = 2;
        ComposeWorker w (s, plain, SongStructure ({ p }), 8);
        const auto cache = w.composeBars (0, 8, ComposeParams{});
        std::set<std::set<std::uint16_t>> kicks;
        for (const auto& bar : cache->bars)
        {
            std::set<std::uint16_t> k;
            for (const auto& e : bar.groove)
                if (e.piece == Piece::Kick) k.insert (e.tick);
            kicks.insert (k);
        }
        INFO ("part uid " << uid);
        CHECK (kicks.size() == 1); // one pattern the whole part
        acrossParts.insert (*kicks.begin());
    }
    CHECK (acrossParts.size() >= 2); // another part may draw another

    Part named;
    named.kind = SectionKind::Verse;
    named.bars = 4;
    named.stylePattern = "Steppers";
    named.repetitionFill = 2;
    named.transitionFill = 2;
    ComposeWorker w (s, plain, SongStructure ({ named }), 4);
    // Held in a name: a range-for over `composeBars (...)->bars` would destroy the shared_ptr
    // (and the bars) before the loop runs (heap-use-after-free under TSan).
    const auto composed = w.composeBars (0, 4, ComposeParams{});
    for (const auto& bar : composed->bars)
    {
        std::set<std::uint16_t> k;
        for (const auto& e : bar.groove)
            if (e.piece == Piece::Kick) k.insert (e.tick);
        CHECK (k == std::set<std::uint16_t>{ 0, 4, 8, 12 });
    }
}

TEST_CASE ("the worker composes each bar in its own meter from the learned map", "[rt][timemap]")
{
    // Learned: 4/4 for bars 0-3, 7/8 from bar 4. The host now says 4/4 (the
    // playhead is still before the change): bar 4 must already be 7/8, so its
    // downbeat is ready when the change arrives.
    auto map = std::make_unique<TimeMap>();
    map->observe (0.0, 0, 4, 4, 0.0, 120.0, 1.0);
    map->observe (16.0, 4, 7, 8, 16.0, 120.0, 1.0);
    ComposeWorker w (style ("basic_rock"), persona ("marge"), 4);
    w.setTimeMap (map.get());
    const auto c = w.composeBars (0, 6, ComposeParams{ 0.7f, 1.0f, 0.0f, 4, 4 });
    const auto maxTick = [] (const Bar& b) {
        int m = -1;
        for (const auto& e : b.groove) m = std::max (m, (int) e.tick);
        return m;
    };
    CHECK (maxTick (c->bars[3]) >= 14); // a 4/4 bar: 16 ticks (a hit past tick 13)
    for (std::size_t b = 4; b < 6; ++b)
    {
        INFO ("bar " << b);
        REQUIRE_FALSE (c->bars[b].groove.empty());
        CHECK (maxTick (c->bars[b]) < 14); // a 7/8 bar: 14 ticks
    }
    CHECK (c->meterVersion == map->meterVersion());
}

TEST_CASE ("a kit shapes every composed bar", "[rt][kit]")
{
    ComposeWorker w (style ("basic_rock"), persona ("marge"), 4);
    ComposeParams params;
    params.power = 0.9f;

    const auto pieces = [&] (const std::shared_ptr<const BarCache>& c) {
        std::set<Piece> out;
        for (const auto& b : c->bars)
            for (const auto& e : b.groove) out.insert (e.piece);
        return out;
    };
    const auto free = pieces (w.composeBars (0, 16, params)); // no kit: whatever the style plays
    REQUIRE (free.size() > 3);

    auto small = std::make_shared<KitDef>();
    small->pieces = { KitPiece (Piece::Kick, 36), KitPiece (Piece::Snare, 38), KitPiece (Piece::ClosedHat, 42) };
    w.setKit (small);
    const auto shaped = pieces (w.composeBars (0, 16, params));
    REQUIRE_FALSE (shaped.empty());
    for (const auto p : shaped)
        CHECK (small->pieces.end()
               != std::find_if (small->pieces.begin(), small->pieces.end(),
                                [&] (const KitPiece& k) { return k.piece == p; }));

    // Muting the snare silences it; the rest of the kit plays on.
    auto muted = std::make_shared<KitDef> (*small);
    muted->pieces.erase (muted->pieces.begin() + 1);
    muted->routes.push_back ({ Piece::Snare, PadRouteMode::Muted, Piece::Snare });
    w.setKit (muted);
    const auto silent = pieces (w.composeBars (0, 16, params));
    CHECK_FALSE (silent.count (Piece::Snare));
    CHECK (silent.count (Piece::Kick));
}

TEST_CASE ("changing the kit recomposes the published window", "[rt][kit]")
{
    ComposeWorker w (style ("basic_rock"), persona ("marge"), 4);
    const auto kickCount = [&] {
        int n = 0;
        if (auto c = w.currentCache())
            for (const auto& b : c->bars)
                for (const auto& e : b.groove) n += e.piece == Piece::Kick;
        return n;
    };
    REQUIRE (kickCount() > 0);
    auto noKick = std::make_shared<KitDef>();
    noKick->pieces = { KitPiece (Piece::Snare, 38), KitPiece (Piece::ClosedHat, 42) };
    noKick->routes.push_back ({ Piece::Kick, PadRouteMode::Muted, Piece::Kick });
    w.setKit (noKick);
    CHECK (waitFor ([&] { return kickCount() == 0; }, 3000));
}

namespace
{
/** The notes of a bar, without the micro-timing (the bar-line jitter bound may
    nudge a part's first bar against a different previous bar). */
std::vector<std::tuple<std::uint16_t, Piece, std::uint8_t>> notesOf (const Bar& b)
{
    std::vector<std::tuple<std::uint16_t, Piece, std::uint8_t>> out;
    for (const auto& e : b.groove) out.emplace_back (e.tick, e.piece, e.velocity);
    std::sort (out.begin(), out.end());
    return out;
}
/** The bars of the part at `index` in `song`, composed through the worker. */
std::vector<Bar> partBars (const SongStructure& song, std::size_t index)
{
    ComposeWorker w (style ("basic_rock"), persona ("terry"), song, 8);
    const auto start = *song.barStartOf (index);
    const auto& p = song.parts()[index];
    const auto bars = w.composeBars (start, (std::size_t) p.bars * p.reps, ComposeParams{ 0.8f, 1.0f, 0.0f });
    return bars->bars;
}
} // namespace

TEST_CASE ("a part you do not touch keeps its notes when the song around it changes", "[rt][seed]")
{
    SongStructure song ({ { SectionKind::Intro, 1, 1 }, { SectionKind::Verse, 2, 2 }, { SectionKind::Chorus, 2, 2 } });
    const auto chorus = partBars (song, 2);

    const auto same = [&] (const std::vector<Bar>& other) {
        REQUIRE (other.size() == chorus.size());
        for (std::size_t b = 0; b < chorus.size(); ++b)
        {
            INFO ("bar " << b);
            CHECK (notesOf (other[b]) == notesOf (chorus[b]));
        }
    };
    SECTION ("more repetitions of an earlier part")
    {
        auto parts = song.parts();
        parts[1].reps = 3;
        same (partBars (SongStructure (parts), 2));
    }
    SECTION ("a part inserted before it")
    {
        auto parts = song.parts();
        parts.insert (parts.begin(), Part{ SectionKind::Intro, 2, 1 });
        same (partBars (SongStructure (parts), 3));
    }
    SECTION ("moved down one place")
    {
        // (Moved right after the Intro it would gain the Intro's landing crash:
        // that is the music, not the seed.)
        auto parts = song.parts();
        parts.push_back (Part{ SectionKind::Bridge, 2, 1 });
        std::swap (parts[2], parts[3]);
        same (partBars (SongStructure (parts), 3));
    }
    SECTION ("and it survives a save and reload") { same (partBars (parseStructure (serializeStructure (song)), 2)); }
}

TEST_CASE ("two parts with the same settings still play different bars", "[rt][seed]")
{
    SongStructure song ({ { SectionKind::Verse, 2, 1 }, { SectionKind::Verse, 2, 1 } });
    const auto a = partBars (song, 0), b = partBars (song, 1);
    CHECK ((notesOf (a[0]) != notesOf (b[0]) || notesOf (a[1]) != notesOf (b[1])));
}

namespace
{
/** `song` with part `index` locked on the notes `w` composes for it now. */
SongStructure lockedSong (const ComposeWorker& w, SongStructure song, std::size_t index, ComposeParams params)
{
    auto parts = song.parts();
    parts[index].frozen = w.composePartForLock (index, params);
    parts[index].locked = ! parts[index].frozen.empty();
    return SongStructure (parts);
}
std::vector<std::vector<std::tuple<std::uint16_t, Piece, std::uint8_t>>> notesFrom (const BarCache& c, std::size_t from,
                                                                                    std::size_t n)
{
    std::vector<std::vector<std::tuple<std::uint16_t, Piece, std::uint8_t>>> out;
    for (std::size_t i = from; i < from + n; ++i) out.push_back (notesOf (c.bars[i]));
    return out;
}
} // namespace

TEST_CASE ("a locked part keeps its notes when the drummer, style or power change", "[rt][lock]")
{
    const SongStructure song ({ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 2, 1 } });
    const ComposeParams p{ 0.7f, 1.0f, 0.0f };
    ComposeWorker w (style ("basic_rock"), persona ("marge"), song, 8);
    const auto locked = lockedSong (w, song, 1, p);
    REQUIRE (locked.parts()[1].locked);
    REQUIRE (locked.parts()[1].frozen.size() == 2);
    w.reconfigureStructure (locked);
    const auto before = w.composeBars (0, 4, p);

    w.reconfigure (style ("hard_rock"), persona ("wilde"));
    const auto after = w.composeBars (0, 4, ComposeParams{ 1.0f, 1.0f, 0.0f, 4, 4, 2.0f });
    CHECK (notesFrom (*after, 2, 2) == notesFrom (*before, 2, 2)); // the locked chorus
    CHECK (notesFrom (*after, 0, 2) != notesFrom (*before, 0, 2)); // the verse follows the change

    SECTION ("a save and reload keeps the lock and its notes")
    {
        const auto back = parseStructure (serializeStructure (locked));
        REQUIRE (back.parts()[1].locked);
        w.reconfigureStructure (back);
        CHECK (notesFrom (*w.composeBars (0, 4, p), 2, 2) == notesFrom (*after, 2, 2));
    }
}

TEST_CASE ("a locked part still goes through the kit, and recomposes in another meter", "[rt][lock]")
{
    const SongStructure song ({ { SectionKind::Verse, 2, 1 } });
    const ComposeParams p{ 0.7f, 1.0f, 0.0f };
    ComposeWorker w (style ("basic_rock"), persona ("marge"), song, 8);
    w.reconfigureStructure (lockedSong (w, song, 0, p));
    const auto played = w.composeBars (0, 2, p);
    const auto hasSnare = [] (const BarCache& c) {
        for (const auto& b : c.bars)
            for (const auto& e : b.groove)
                if (e.piece == Piece::Snare) return true;
        return false;
    };
    REQUIRE (hasSnare (*played));

    auto kit = std::make_shared<KitDef>();
    for (int i = 0; i < kNumPieces; ++i)
        if ((Piece) i != Piece::Snare) kit->pieces.push_back ({ (Piece) i, (std::uint8_t) (35 + i) });
    kit->routes.push_back ({ Piece::Snare, PadRouteMode::Muted, {} });
    w.setKit (kit);
    CHECK_FALSE (hasSnare (*w.composeBars (0, 2, p))); // the snare is muted: silent, lock or not
    w.setKit (nullptr);

    // A 3/4 host bar: the 4/4 copy does not fit, the part composes in 3/4.
    const auto waltz = w.composeBars (0, 1, ComposeParams{ 0.7f, 1.0f, 0.0f, 3, 4 });
    CHECK (notesOf (waltz->bars[0]) != notesOf (played->bars[0]));
}

TEST_CASE ("a part set to the 2nd kick and snare plays them, locked or not; the other parts do not", "[rt][second]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 2, 1 } };
    parts[0].secondKickSnare = true;
    const ComposeParams p{ 0.7f, 1.0f, 0.0f };
    ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure (parts), 8);
    auto kit = std::make_shared<KitDef>();
    for (int i = 0; i < kNumPieces; ++i) kit->pieces.push_back ({ (Piece) i, gmNote ((Piece) i) });
    w.setKit (kit);
    const auto count = [] (const BarCache& c, std::size_t from, Piece piece) {
        int n = 0;
        for (std::size_t b = from; b < from + 2; ++b)
            for (const auto& e : c.bars[b].groove) n += e.piece == piece;
        return n;
    };
    const auto bars = w.composeBars (0, 4, p);
    CHECK (count (*bars, 0, Piece::Kick) == 0);
    CHECK (count (*bars, 0, Piece::Kick2) > 0);
    CHECK (count (*bars, 0, Piece::Snare) == 0);
    CHECK (count (*bars, 0, Piece::Snare2) > 0);
    CHECK (count (*bars, 2, Piece::Snare2) == 0); // the chorus keeps its own drums
    CHECK (count (*bars, 2, Piece::Snare) > 0);

    w.reconfigureStructure (lockedSong (w, SongStructure (parts), 0, p));
    CHECK (count (*w.composeBars (0, 4, p), 0, Piece::Snare2) == count (*bars, 0, Piece::Snare2));
}

TEST_CASE ("a half-time part puts the backbeat on 3 and halves the kick; the hats and the other parts stay",
           "[rt][halftime]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 }, { SectionKind::Bridge, 2, 1 } };
    parts[1].halfTime = true;
    parts[1].transitionFill = 2; // no fill: the groove only
    parts[0].transitionFill = 2;
    const ComposeParams p{ 0.7f, 1.0f, 0.0f };
    ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure (parts), 8);
    const auto bars = w.composeBars (0, 4, p);
    const auto strokes = [&] (std::size_t b, Piece piece) {
        std::set<std::uint16_t> t;
        for (const auto& e : bars->bars[b].groove)
            if (e.piece == piece && e.velocity >= 70) t.insert (e.tick); // the backbone, not the ghosts
        return t;
    };
    const auto hats = [&] (std::size_t b) {
        int n = 0;
        for (const auto& e : bars->bars[b].groove) n += e.piece == Piece::ClosedHat || e.piece == Piece::Ride;
        return n;
    };
    for (std::size_t b : { 0u, 1u })
        CHECK (strokes (b, Piece::Snare) == std::set<std::uint16_t>{ 4, 12 }); // the verse: 2 and 4
    for (std::size_t b : { 2u, 3u })
    {
        INFO ("bridge bar " << b);
        CHECK (strokes (b, Piece::Snare) == std::set<std::uint16_t>{ 8 }); // half time: the 3
        for (const auto t : strokes (b, Piece::Kick)) CHECK (t % 2 == 0);
        CHECK (hats (b) >= hats (b - 2) - 2); // the hand keeps its pattern
    }
}

TEST_CASE ("the song ends as its ending says, on the downbeat after the last bar", "[rt][ending]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 }, { SectionKind::Outro, 2, 1 } };
    const ComposeParams p{ 0.7f, 1.0f, 0.0f };
    const auto pieces = [] (const Bar& b) {
        std::multiset<Piece> out;
        for (const auto& e : b.groove) out.insert (e.piece);
        return out;
    };
    const auto song = [&] (Ending e, std::uint8_t endBars = 1) {
        auto q = parts;
        q[1].outroOverride = OutroDials{ e, endBars };
        ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure (q), 8);
        return w.composeBars (0, 7, p);
    };
    const auto isTom = [] (const Event& e) {
        return e.piece == Piece::HighTom || e.piece == Piece::HighMidTom || e.piece == Piece::LowMidTom
            || e.piece == Piece::LowTom || e.piece == Piece::FloorTom || e.piece == Piece::LowFloorTom;
    };
    const auto firstTom = [&] (const Bar& b) {
        int t = 999;
        for (const auto& e : b.groove)
            if (isTom (e)) t = std::min<int> (t, e.tick);
        return t;
    };
    {
        const auto bars = song (Ending::Crash);
        const auto end = pieces (bars->bars[4]);
        CHECK (end.count (Piece::Kick) == 1);
        CHECK (end.count (Piece::Crash1) + end.count (Piece::Crash2) == 1);
        CHECK (end.size() == 2);
        for (const auto& e : bars->bars[4].groove)
        {
            CHECK (e.tick == 0);
            CHECK (e.velocity >= 90); // a hit, not a tap
        }
        CHECK (bars->bars[5].groove.empty()); // then silence
    }
    CHECK (pieces (song (Ending::Hit)->bars[4]) == std::multiset<Piece>{ Piece::Kick });
    CHECK (pieces (song (Ending::Stop)->bars[4]) == std::multiset<Piece>{ Piece::Kick, Piece::Snare });
    {
        // A kick and crash ending: the groove, then a fill on the last beat only.
        const auto bars = song (Ending::Crash);
        for (const auto& e : bars->bars[3].groove)
            if (e.tick < 12) CHECK_FALSE (isTom (e));
    }
    {
        // The long ending plays inside the song's last bar: a crash on its downbeat, a tom roll
        // over the bar, then the last crash on the downbeat after. Nothing after that.
        const auto bars = song (Ending::Big);
        const auto& big = bars->bars[3].groove;
        CHECK (std::any_of (big.begin(), big.end(), [] (const Event& e) {
            return e.tick == 0 && (e.piece == Piece::Crash1 || e.piece == Piece::Crash2);
        }));
        CHECK (std::count_if (big.begin(), big.end(), isTom) >= 4);
        const auto last = pieces (bars->bars[4]);
        CHECK (last.count (Piece::Kick) == 1);
        CHECK (last.count (Piece::Crash1) + last.count (Piece::Crash2) == 1);
        CHECK (bars->bars[5].groove.empty());
    }
    {
        // Over two bars the roll grows: it starts later in the first bar than in the last.
        const auto bars = song (Ending::Big, 2);
        CHECK (firstTom (bars->bars[2]) < 16);
        CHECK (firstTom (bars->bars[2]) > firstTom (bars->bars[3]));
        CHECK (bars->bars[5].groove.empty());
        CHECK (firstTom (song (Ending::Big)->bars[2]) == 999); // one bar: the bar before is the groove
    }
    const auto loudest = [] (const Bar& b) {
        int v = 0;
        for (const auto& e : b.groove) v = std::max<int> (v, e.velocity);
        return v;
    };
    {
        // The fade: no final hit, and the last bars play fewer, softer notes than the first.
        const auto bars = song (Ending::Fade, 2);
        CHECK (bars->bars[4].groove.empty());
        CHECK (bars->bars[3].groove.size() < bars->bars[0].groove.size());
        CHECK (loudest (bars->bars[3]) < loudest (bars->bars[0]));
        CHECK_FALSE (bars->bars[3].isFill); // a fade takes no fill
    }
    {
        // The fade lasts the bars it is given: over one bar, the bar before plays as written.
        const auto crash = song (Ending::Crash), one = song (Ending::Fade, 1), two = song (Ending::Fade, 2);
        CHECK (loudest (one->bars[2]) == loudest (crash->bars[2]));
        CHECK (loudest (two->bars[2]) < loudest (crash->bars[2]));
    }
    {
        // The drummer's own ending when the part sets none.
        auto own = persona ("marge");
        own.outroDefaults.ending = Ending::Stop;
        ComposeWorker w (style ("basic_rock"), own, SongStructure (parts), 8);
        CHECK (pieces (w.composeBars (4, 1, p)->bars[0]) == std::multiset<Piece>{ Piece::Kick, Piece::Snare });
    }
    {
        // Simplify at the top: every ending but the fade is a single kick.
        auto q = parts;
        q[1].outroOverride = OutroDials{ Ending::Big };
        ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure (q), 8);
        auto simple = p;
        simple.simplify = 1.0f;
        CHECK (pieces (w.composeBars (4, 1, simple)->bars[0]) == std::multiset<Piece>{ Piece::Kick });
    }
    {
        // A soundless drummer plays nothing, the ending included.
        auto silent = persona ("marge");
        silent.soundless = true;
        ComposeWorker w (style ("basic_rock"), silent, SongStructure (parts), 8);
        CHECK (w.composeBars (4, 1, p)->bars[0].groove.empty());
    }
}

TEST_CASE ("a mood in waves rises over its bars, then hits the downbeat alone, and starts again", "[rt][swell]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 8, 1 } };
    parts[0].transitionFill = 2; // the waves alone
    auto pe = persona ("marge");
    Mood wave;
    wave.id = "sw3110aa";
    wave.name = "Swell";
    wave.swellBars = 4;
    pe.moods.push_back (wave);
    ComposeWorker w (style ("basic_rock"), pe, SongStructure (parts), 8);
    w.setSongMood ("sw3110aa");
    const auto bars = w.composeBars (0, 8, ComposeParams{ 0.7f, 1.0f, 0.0f });
    const auto loudest = [] (const Bar& b) {
        int v = 0;
        for (const auto& e : b.groove) v = std::max<int> (v, e.velocity);
        return v;
    };
    for (const std::size_t first : { 0u, 4u })
    {
        INFO ("wave from bar " << first);
        CHECK (loudest (bars->bars[first]) < loudest (bars->bars[first + 2])); // it rises
        CHECK (bars->bars[first].groove.size() < bars->bars[first + 2].groove.size()); // sparse to full
        const auto& hit = bars->bars[first + 3].groove;
        REQUIRE_FALSE (hit.empty());
        for (const auto& e : hit) CHECK (e.tick == 0); // one hit, then silence
        CHECK (std::any_of (hit.begin(), hit.end(), [] (const Event& e) { return e.piece == Piece::Kick; }));
    }
}

TEST_CASE ("a mood with no cymbals plays none, its fills, count-in, crashes and ending included", "[rt][nocymbals]")
{
    std::vector<Part> parts{ { SectionKind::Intro, 2, 1 },
                             { SectionKind::Verse, 4, 1 },
                             { SectionKind::Chorus, 4, 1 } };
    ComposeWorker w (style ("basic_rock"), persona ("jerry"), SongStructure (parts), 8);
    w.setSongMood ("n0cymb4r");
    const auto bars = w.composeBars (0, 12, ComposeParams{ 0.8f, 1.0f, 0.0f });
    int cymbals = 0, cowbells = 0, toms = 0;
    for (const auto& b : bars->bars)
        for (const auto& e : b.groove)
        {
            cymbals += e.piece == Piece::ClosedHat || e.piece == Piece::OpenHat || e.piece == Piece::HalfOpenHat
                || e.piece == Piece::PedalHat || e.piece == Piece::Ride || e.piece == Piece::RideBell
                || e.piece == Piece::Crash1 || e.piece == Piece::Crash2 || e.piece == Piece::China
                || e.piece == Piece::Splash;
            cowbells += e.piece == Piece::Cowbell;
            toms += e.piece == Piece::HighTom || e.piece == Piece::HighMidTom || e.piece == Piece::FloorTom;
        }
    CHECK (cymbals == 0);
    CHECK (cowbells > 0); // the beats
    CHECK (toms > cowbells); // the time between them
    CHECK_FALSE (bars->bars[10].groove.empty()); // the final hit, on the skins
}

TEST_CASE ("a repetition fill has its own length and type; the hi-hat opens into a fill", "[rt][fill]")
{
    // An 8-bar verse (a repetition fill at the end of its first phrase, bar 3), then a chorus (a
    // transition fill on bar 7, the verse's last).
    std::vector<Part> parts{ { SectionKind::Verse, 8, 1 }, { SectionKind::Chorus, 2, 1 } };
    parts[0].repetitionFill = 1;
    auto pe = persona ("marge");
    pe.fillDefaults.lengthBeats = 2;           // a transition fill: the last two beats, free form
    pe.fillDefaults.fillType = FillType::FreeForm;
    pe.fillDefaults.repetitionLengthBeats = 1; // a repetition fill: the last beat, the hi-hat kept
    pe.fillDefaults.repetitionFillType = FillType::Groove;
    pe.fillDefaults.tomFocus = 1.0f;
    pe.fillDefaults.lengthVary = 0.0f; // the lengths as set (no Simplify shortening them)
    pe.fillDefaults.simplify = 0.0f;
    const auto firstFillTom = [] (const Bar& b) {
        int t = 999;
        for (const auto& e : b.groove)
            if (e.piece == Piece::HighTom || e.piece == Piece::HighMidTom || e.piece == Piece::LowTom
                || e.piece == Piece::FloorTom)
                t = std::min<int> (t, e.tick);
        return t;
    };
    const auto hatsFrom = [] (const Bar& b, int from) {
        return std::count_if (b.groove.begin(), b.groove.end(), [from] (const Event& e) {
            return e.tick >= from && (e.piece == Piece::ClosedHat || e.piece == Piece::OpenHat);
        });
    };
    {
        ComposeWorker w (style ("basic_rock"), pe, SongStructure (parts), 8);
        const auto bars = w.composeBars (0, 10, ComposeParams{ 0.7f, 1.0f, 0.0f });
        REQUIRE (bars->bars[3].isFill);
        REQUIRE (bars->bars[7].isFill);
        CHECK (firstFillTom (bars->bars[3]) >= 12); // the last beat
        CHECK (hatsFrom (bars->bars[3], 12) > 0);   // a groove fill: the hat goes on
        CHECK (firstFillTom (bars->bars[7]) >= 8); // two beats: the groove before 8
        CHECK (std::any_of (bars->bars[7].groove.begin(), bars->bars[7].groove.end(), [] (const Event& e) {
            return e.tick >= 8 && e.tick < 12 && e.priority >= 6; // the fill from 8
        }));
    }
    {
        // The open-hat lead-in, over the beat before the fill: half open, then open on its last stroke.
        auto open = pe;
        open.fillDefaults.openHatIntro = 1.0f;
        open.fillDefaults.openHatOpening = 1.0f;
        ComposeWorker w (style ("basic_rock"), open, SongStructure (parts), 8);
        const auto bars = w.composeBars (0, 10, ComposeParams{ 0.7f, 1.0f, 0.0f });
        const auto& lead = bars->bars[7].groove; // the transition fill starts on 8
        const auto at = [&] (Piece p, int from, int to) {
            return std::count_if (lead.begin(), lead.end(),
                                  [&] (const Event& e) { return e.piece == p && e.tick >= from && e.tick < to; });
        };
        CHECK (at (Piece::OpenHat, 4, 8) == 1);
        CHECK (at (Piece::HalfOpenHat, 4, 8) >= 1);
        CHECK (at (Piece::ClosedHat, 4, 8) == 0);
    }
}

TEST_CASE ("a pop fill takes the last two beats and lands its crash on the next part's downbeat", "[rt][fill]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 2, 1 } };
    auto pe = persona ("simply"); // a drummer that sets no fill length
    pe.fillDefaults.endCrash = 1.0f;
    ComposeWorker w (style ("basic_rock"), pe, SongStructure (parts), 8);
    const auto bars = w.composeBars (0, 4, ComposeParams{ 0.7f, 1.0f, 0.0f });
    const auto at = [] (const Bar& b, Piece p, std::uint16_t t) {
        return std::any_of (b.groove.begin(), b.groove.end(),
                            [&] (const Event& e) { return e.piece == p && e.tick == t; });
    };
    const auto crashAt0 = [&] (const Bar& b) {
        return at (b, Piece::Crash1, 0) || at (b, Piece::Crash2, 0);
    };
    REQUIRE (bars->bars[1].isFill);
    CHECK (at (bars->bars[1], Piece::Snare, 4)); // the backbeat on 2 before the fill
    CHECK (at (bars->bars[1], Piece::Kick, 0));  // the groove's downbeat stays
    CHECK_FALSE (crashAt0 (bars->bars[1]));      // no crash on the fill's own downbeat
    CHECK (crashAt0 (bars->bars[2]));            // it lands on the chorus
}

TEST_CASE ("the tempo shapes the playing: unchanged at a normal tempo, 16th hats become 8ths when it races",
           "[rt][tempo]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 4, 1 } };
    parts[0].transitionFill = 2; // the groove only
    ComposeWorker w (style ("modern_funk"), persona ("marge"), SongStructure (parts), 8);
    const auto notes = [] (const BarCache& c) {
        std::vector<std::tuple<std::uint16_t, Piece, std::uint8_t>> out;
        for (const auto& b : c.bars)
            for (const auto& e : b.groove) out.emplace_back (e.tick, e.piece, e.velocity);
        return out;
    };
    ComposeParams p{ 0.8f, 1.0f, 0.0f };
    const auto unknown = w.composeBars (0, 4, p);
    p.bpm = 120.0f;
    CHECK (notes (*w.composeBars (0, 4, p)) == notes (*unknown)); // a normal tempo changes nothing

    const auto oddHats = [] (const BarCache& c) {
        int n = 0;
        for (const auto& b : c.bars)
            for (const auto& e : b.groove)
                n += e.limb == Limb::RightHand && e.articulation == Articulation::Single && e.tick % 2 == 1;
        return n;
    };
    REQUIRE (oddHats (*unknown) > 0); // the style plays 16ths with the right hand
    p.bpm = 250.0f;
    CHECK (oddHats (*w.composeBars (0, 4, p)) == 0);
}

TEST_CASE ("a part's power offset plays it as if the Power dial were moved for it alone", "[rt][partpower]")
{
    const auto notes = [] (const BarCache& c, std::size_t from, std::size_t n) {
        std::vector<std::tuple<std::uint16_t, Piece, std::uint8_t>> out;
        for (std::size_t b = from; b < from + n; ++b)
            for (const auto& e : c.bars[b].groove) out.emplace_back (e.tick, e.piece, e.velocity);
        return out;
    };
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 2, 1 } };
    parts[0].transitionFill = parts[1].transitionFill = 2;
    auto loud = parts;
    loud[1].powerOffset = 0.3f;
    ComposeWorker plain (style ("basic_rock"), persona ("marge"), SongStructure (parts), 8);
    ComposeWorker lifted (style ("basic_rock"), persona ("marge"), SongStructure (loud), 8);

    const auto at50 = lifted.composeBars (0, 5, ComposeParams{ 0.5f, 1.0f, 0.0f });
    const auto at80 = plain.composeBars (0, 5, ComposeParams{ 0.8f, 1.0f, 0.0f });
    const auto ref50 = plain.composeBars (0, 5, ComposeParams{ 0.5f, 1.0f, 0.0f });
    CHECK (notes (*at50, 0, 2) == notes (*ref50, 0, 2)); // the verse keeps the dial's power
    CHECK (notes (*at50, 2, 2) == notes (*at80, 2, 2));  // the chorus plays at 0.5 + 0.3
    CHECK (notes (*at50, 4, 1) == notes (*at80, 4, 1));  // and so does the final hit after it

    // The sum stays within 0..1.
    const auto top = lifted.composeBars (2, 2, ComposeParams{ 0.9f, 1.0f, 0.0f });
    const auto max = plain.composeBars (2, 2, ComposeParams{ 1.0f, 1.0f, 0.0f });
    CHECK (notes (*top, 0, 2) == notes (*max, 0, 2));
}

TEST_CASE ("a part's power ramp plays each bar as if the Power dial were moved there: more than volume",
           "[rt][partpower][ramp]")
{
    const auto notes = [] (const BarCache& c, std::size_t b) {
        std::vector<std::tuple<std::uint16_t, Piece, std::uint8_t>> out;
        for (const auto& e : c.bars[b].groove) out.emplace_back (e.tick, e.piece, e.velocity);
        return out;
    };
    // A 2-bar Verse, then a 3-bar Chorus ramping from -0.3 to +0.3 around a dial at 0.5.
    std::vector<Part> parts{ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 3, 1 } };
    parts[0].transitionFill = parts[1].transitionFill = 2;
    auto ramp = parts;
    ramp[1].powerOffset = -0.3f;
    ramp[1].powerOffsetEnd = 0.3f;
    ComposeWorker plain (style ("basic_rock"), persona ("marge"), SongStructure (parts), 8);
    ComposeWorker rising (style ("basic_rock"), persona ("marge"), SongStructure (ramp), 8);

    // A bar's power alone, without its neighbours' bar-line checks: the drummer's raw bars.
    const auto raw = [] (const ComposeWorker& w, std::size_t part, float power) {
        std::vector<std::vector<std::tuple<std::uint16_t, Piece, std::uint8_t>>> out;
        for (const auto& b : w.composePartForLock (part, ComposeParams{ power, 1.0f, 0.0f }))
        {
            out.emplace_back();
            for (const auto& e : b.events) out.back().emplace_back (e.tick, e.piece, e.velocity);
        }
        return out;
    };
    const auto chorus = raw (rising, 1, 0.5f);
    const auto p20 = raw (plain, 1, 0.2f), p50 = raw (plain, 1, 0.5f), p80 = raw (plain, 1, 0.8f);
    REQUIRE (chorus.size() == 3);
    CHECK (raw (rising, 0, 0.5f) == raw (plain, 0, 0.5f)); // the verse keeps the dial's power
    CHECK (chorus[0] == p20[0]);                            // the chorus starts at 0.5 - 0.3
    CHECK (chorus[1] == p50[1]);                            // halfway
    CHECK (chorus[2] == p80[2]);                            // and ends at 0.5 + 0.3
    // The final hit, after the song, lands where the ramp went.
    const auto r = rising.composeBars (0, 6, ComposeParams{ 0.5f, 1.0f, 0.0f });
    const auto f80 = plain.composeBars (0, 6, ComposeParams{ 0.8f, 1.0f, 0.0f });
    CHECK (notes (*r, 5) == notes (*f80, 5));

    // Not only louder: the drummer plays other notes at the top than at the bottom.
    std::multiset<std::pair<std::uint16_t, Piece>> low, high;
    for (const auto& [tick, piece, vel] : p20[0]) low.emplace (tick, piece);
    for (const auto& [tick, piece, vel] : p80[0]) high.emplace (tick, piece);
    CHECK (low != high);
}

TEST_CASE ("Power min and max bound how loud the kit plays; the drummer still decides with the real Power",
           "[rt][powerbounds]")
{
    using Hit = std::pair<std::uint16_t, Piece>;
    const auto hits = [] (const BarCache& c) {
        std::vector<Hit> out;
        for (const auto& b : c.bars)
            for (const auto& e : b.groove) out.emplace_back (e.tick, e.piece);
        return out;
    };
    const auto vels = [] (const BarCache& c) {
        std::vector<int> out;
        for (const auto& b : c.bars)
            for (const auto& e : b.groove) out.push_back (e.velocity);
        return out;
    };
    std::vector<Part> parts{ { SectionKind::Verse, 4, 1 } };
    ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure (parts), 8);
    const auto with = [&] (float power, float lo, float hi) {
        ComposeParams p{ power, 1.0f, 0.0f };
        p.powerMin = lo;
        p.powerMax = hi;
        return w.composeBars (0, 4, p);
    };

    // Inside the bounds (the defaults are 0 and 1): the bars are exactly as before.
    const auto soft = with (0.2f, 0.0f, 1.0f);
    CHECK (vels (*with (0.2f, 0.1f, 0.9f)) == vels (*soft));

    // A floor above the Power: the same hits (the drummer's choices at 0.2), played as loud as at 0.6.
    const auto floored = with (0.2f, 0.6f, 1.0f);
    REQUIRE (hits (*floored) == hits (*soft));
    const auto a = vels (*soft), b = vels (*floored);
    REQUIRE (a.size() > 20); // four bars of a groove: the check below holds on real hits
    REQUIRE (a.size() == b.size());
    CHECK (b != a);
    const float gain = (0.5f + 0.5f * 0.6f) / (0.5f + 0.5f * 0.2f); // the composition's velocity law
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        INFO ("hit " << i << ": " << a[i] << " -> " << b[i]);
        CHECK (b[i] == std::clamp ((int) std::lround ((float) a[i] * gain), 1, 127));
    }

    // A ceiling under the Power: softer, the same hits.
    const auto loud = with (0.9f, 0.0f, 1.0f), capped = with (0.9f, 0.0f, 0.5f);
    REQUIRE (hits (*capped) == hits (*loud));
    const auto c = vels (*loud), d = vels (*capped);
    for (std::size_t i = 0; i < c.size(); ++i) CHECK (d[i] <= c[i]);
    CHECK (d != c);

    // Bounds that cross (automation can): the max wins.
    CHECK (vels (*with (0.9f, 0.8f, 0.5f)) == d);
}

TEST_CASE ("the count-in and the final hit are played exactly as at the bounded power", "[rt][powerbounds]")
{
    // Their velocity laws are their own (70 + 25 p, 85 + 35 p...), not the groove's: each is made at
    // the bounded power, so a Velocity min of 60 % plays them exactly as Power 60 % does.
    std::vector<Part> parts{ { SectionKind::Intro, 2, 1 }, { SectionKind::Verse, 2, 1 } };
    IntroDials d; // sticks on each pulse, then a roll into a crash on the next part's downbeat
    d.countIn = CountIn::Sticks;
    d.pickup = IntroPickup::Roll;
    parts[0].introOverride = d;
    ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure (parts), 8);
    ComposeParams bounded{ 0.2f, 1.0f, 0.0f };
    bounded.powerMin = 0.6f;
    const auto b = w.composeBars (0, 5, bounded);
    const auto at60 = w.composeBars (0, 5, ComposeParams{ 0.6f, 1.0f, 0.0f });
    REQUIRE_FALSE (b->bars[0].groove.empty());     // the count-in bar
    CHECK (notesOf (b->bars[0]) == notesOf (at60->bars[0]));
    REQUIRE_FALSE (b->bars[4].groove.empty());     // the final hit, after the four bars
    CHECK (notesOf (b->bars[4]) == notesOf (at60->bars[4]));
    // The crash that lands the roll, on the verse's downbeat, among the verse's own notes.
    const auto landing = [] (const Bar& bar) {
        for (const auto& e : bar.groove)
            if (e.tick == 0 && (e.piece == Piece::Crash1 || e.piece == Piece::Crash2)) return (int) e.velocity;
        return -1;
    };
    REQUIRE (landing (at60->bars[2]) > 0);
    CHECK (landing (b->bars[2]) == landing (at60->bars[2]));
}

TEST_CASE ("a locked part keeps its velocities whatever Velocity min and max say", "[rt][lock][powerbounds]")
{
    // Locked at Power 30 %: its notes, velocities included, are those of 30 %. Moving the dial to 90 %
    // with a Max of 50 % must not scale them by the gain 90 % -> 50 % would give: they were never at 90 %.
    const SongStructure song ({ { SectionKind::Verse, 2, 1 }, { SectionKind::Chorus, 2, 1 } });
    ComposeWorker w (style ("basic_rock"), persona ("marge"), song, 8);
    const auto locked = lockedSong (w, song, 1, ComposeParams{ 0.3f, 1.0f, 0.0f });
    REQUIRE (locked.parts()[1].locked);
    w.reconfigureStructure (locked);
    const auto free = w.composeBars (0, 4, ComposeParams{ 0.9f, 1.0f, 0.0f });
    ComposeParams bounded{ 0.9f, 1.0f, 0.0f };
    bounded.powerMax = 0.5f;
    const auto capped = w.composeBars (0, 4, bounded);
    CHECK (notesFrom (*capped, 2, 2) == notesFrom (*free, 2, 2)); // the locked chorus, as locked
    CHECK (notesFrom (*capped, 0, 2) != notesFrom (*free, 0, 2)); // the free verse is bounded
    bounded.powerMax = 1.0f;
    bounded.power = 0.1f;
    bounded.powerMin = 0.8f;
    const auto low = w.composeBars (0, 4, ComposeParams{ 0.1f, 1.0f, 0.0f });
    CHECK (notesFrom (*w.composeBars (0, 4, bounded), 2, 2) == notesFrom (*low, 2, 2)); // Min too
}

TEST_CASE ("a cycling drummer repeats its groove every N bars of a part, fills apart", "[rt][cycle]")
{
    const auto groove = [] (const Bar& b) {
        std::vector<std::tuple<int, int, int>> g;
        for (const auto& e : b.groove) g.emplace_back (e.tick, (int) e.piece, e.velocity);
        std::sort (g.begin(), g.end());
        return g;
    };
    auto pe = persona ("marge");
    // A 9-bar verse (its last bar fills), then a chorus: the cycle restarts per part.
    SongStructure song ({ { SectionKind::Verse, 9, 1 }, { SectionKind::Chorus, 4, 1 } });
    {
        ComposeWorker w (style ("basic_rock"), pe, song, 4);
        const auto bars = w.composeBars (0, 8, ComposeParams{});
        std::set<std::vector<std::tuple<int, int, int>>> shapes;
        for (const auto& b : bars->bars) shapes.insert (groove (b));
        CHECK (shapes.size() > 2); // a plain drummer varies its bars
    }
    CycleElement c;
    c.bars = 2;
    Element el;
    el.element = c;
    pe.personality.push_back (el);
    ComposeWorker w (style ("basic_rock"), pe, song, 4);
    const auto bars = w.composeBars (0, 13, ComposeParams{});
    for (std::size_t b = 2; b < 8; ++b)
    {
        INFO ("bar " << b);
        CHECK (groove (bars->bars[b]) == groove (bars->bars[b - 2]));
    }
    CHECK (groove (bars->bars[0]) != groove (bars->bars[1])); // a 2-bar cell, not one bar
    CHECK (bars->bars[8].isFill);                             // the part still ends on its fill
    // The chorus cycles on its own (past the downbeat, where bar 9 takes the verse fill's crash).
    const auto pastOne = [&] (const Bar& b) {
        auto g = groove (b);
        g.erase (std::remove_if (g.begin(), g.end(), [] (const auto& n) { return std::get<0> (n) == 0; }), g.end());
        return g;
    };
    CHECK (pastOne (bars->bars[11]) == pastOne (bars->bars[9]));
}

TEST_CASE ("a phrase over the bar runs its own meter across the host's bars and realigns", "[rt][phrase]")
{
    // A 2/4 groove (8 sixteenths): a kick on its first cell only.
    StyleDef two;
    two.id = "two4";
    two.displayName = "Two";
    two.subdivision = 16;
    two.timeSignature = { 2, 4 };
    two.supportedTimeSignatures = { { 2, 4 } };
    Lane kick;
    kick.piece = Piece::Kick;
    kick.limb = Limb::RightFoot;
    kick.weights = { 1, 0, 0, 0, 0, 0, 0, 0 };
    kick.velocity = { 100, 100 };
    two.lanes.push_back (kick);
    PersonaDef plain;
    plain.id = "plain";
    plain.displayName = "Plain";
    std::vector<Part> parts (1);
    parts[0].kind = SectionKind::Verse;
    parts[0].bars = 6;
    parts[0].phrase = { 2, 4 };
    ComposeWorker w (two, plain, SongStructure (parts), 8);
    ComposeParams params;
    params.sigNum = 5; // the host's loop: 5/4, 20 sixteenths
    params.sigDen = 4;
    const auto bars = w.composeBars (0, 4, params);
    const auto kicks = [&] (std::size_t b) {
        std::set<int> t;
        for (const auto& e : bars->bars[b].groove)
            if (e.piece == Piece::Kick) t.insert (e.tick);
        return t;
    };
    // Every 8 sixteenths across the bar line: 0 8 16 | 24 32 -> 4 12 | 40 = 0 again.
    CHECK (kicks (0) == std::set<int>{ 0, 8, 16 });
    CHECK (kicks (1) == std::set<int>{ 4, 12 });
    CHECK (kicks (2) == kicks (0)); // realigned after 2 bars (40 sixteenths)
    CHECK (kicks (3) == kicks (1));

    // Kept through a save, shared by a linked part.
    const auto back = parseStructure (serializeStructure (SongStructure (parts)));
    REQUIRE (back.parts().size() == 1);
    CHECK (back.parts()[0].phrase == std::pair<std::uint8_t, std::uint8_t>{ 2, 4 });
}

namespace
{
/** One limb group's strokes of a bar, as (tick, piece): the feet, or every other limb. */
std::set<std::pair<int, int>> strokesOf (const Bar& b, bool feet)
{
    std::set<std::pair<int, int>> out;
    for (const auto& e : b.groove)
        if ((e.limb == Limb::RightFoot || e.limb == Limb::LeftFoot) == feet) out.insert ({ e.tick, (int) e.piece });
    return out;
}
} // namespace

TEST_CASE ("a phrase over the bar can run in the feet alone or the hands alone", "[rt][phrase]")
{
    PersonaDef plain;
    plain.id = "plain";
    plain.displayName = "Plain";
    const auto render = [&] (std::pair<std::uint8_t, std::uint8_t> phrase, PhraseLimbs limbs) {
        std::vector<Part> parts (1);
        parts[0].kind = SectionKind::Verse;
        parts[0].bars = 6;
        parts[0].phrase = phrase;
        parts[0].phraseLimbs = limbs;
        ComposeWorker w (style ("basic_rock"), plain, SongStructure (parts), 8);
        return w.composeBars (0, 4, ComposeParams{});
    };
    const auto none = render ({ 0, 0 }, PhraseLimbs::All);
    const auto all = render ({ 3, 4 }, PhraseLimbs::All);
    const auto feet = render ({ 3, 4 }, PhraseLimbs::Feet);
    const auto hands = render ({ 3, 4 }, PhraseLimbs::Hands);
    bool crossed = false;
    for (std::size_t b = 0; b < 4; ++b)
    {
        INFO ("bar " << b);
        CHECK (strokesOf (feet->bars[b], true) == strokesOf (all->bars[b], true));
        CHECK (strokesOf (feet->bars[b], false) == strokesOf (none->bars[b], false));
        CHECK (strokesOf (hands->bars[b], false) == strokesOf (all->bars[b], false));
        CHECK (strokesOf (hands->bars[b], true) == strokesOf (none->bars[b], true));
        crossed = crossed || strokesOf (all->bars[b], true) != strokesOf (none->bars[b], true);
    }
    CHECK (crossed); // the 3/4 kick really runs across the 4/4 bar

    // Kept through a save.
    std::vector<Part> parts (1);
    parts[0].phrase = { 3, 4 };
    parts[0].phraseLimbs = PhraseLimbs::Feet;
    const auto back = parseStructure (serializeStructure (SongStructure (parts)));
    REQUIRE (back.parts().size() == 1);
    CHECK (back.parts()[0].phraseLimbs == PhraseLimbs::Feet);
}

TEST_CASE ("a drummer's mood phrase plays as the part's, and the part's own phrase wins", "[rt][phrase][mood]")
{
    PersonaDef plain;
    plain.id = "plain";
    plain.displayName = "Plain";
    Mood osti;
    osti.id = "osti0001";
    osti.name = "Ostinato";
    osti.phrase = { 3, 4 };
    osti.phraseLimbs = PhraseLimbs::Feet;
    PersonaDef moody = plain;
    moody.moods.push_back (osti);
    const auto render = [&] (const PersonaDef& pe, std::pair<std::uint8_t, std::uint8_t> phrase,
                             const std::string& mood) {
        std::vector<Part> parts (1);
        parts[0].kind = SectionKind::Verse;
        parts[0].bars = 6;
        parts[0].phrase = phrase;
        parts[0].phraseLimbs = PhraseLimbs::Feet;
        parts[0].moodOverride = mood;
        ComposeWorker w (style ("basic_rock"), pe, SongStructure (parts), 8);
        return w.composeBars (0, 4, ComposeParams{});
    };
    const auto byMood = render (moody, { 0, 0 }, "osti0001");
    const auto byPart = render (plain, { 3, 4 }, "");
    const auto own = render (moody, { 5, 4 }, "osti0001");
    const auto own54 = render (plain, { 5, 4 }, "");
    for (std::size_t b = 0; b < 4; ++b)
    {
        INFO ("bar " << b);
        CHECK (strokesOf (byMood->bars[b], true) == strokesOf (byPart->bars[b], true));
        CHECK (strokesOf (own->bars[b], true) == strokesOf (own54->bars[b], true));
    }
}

TEST_CASE ("a phrase over the bar starts again on the bar after a fill", "[rt][phrase]")
{
    PersonaDef plain;
    plain.id = "plain";
    plain.displayName = "Plain";
    plain.fillDefaults.endCrash = 0.0f; // the groove's shape, not the crash a fill lands
    std::vector<Part> parts (1);
    parts[0].kind = SectionKind::Verse;
    parts[0].bars = 9;
    parts[0].phrase = { 3, 4 };
    parts[0].repetitionFill = 1; // a fill on bar 4 of the 8 (index 3), then on the last bar
    ComposeWorker w (style ("basic_rock"), plain, SongStructure (parts), 8);
    const auto bars = w.composeBars (0, 6, ComposeParams{});
    REQUIRE (bars->bars[3].isFill);
    const auto shape = [&] (std::size_t b) {
        auto s = strokesOf (bars->bars[b], true);
        s.merge (strokesOf (bars->bars[b], false));
        return s;
    };
    CHECK (shape (1) != shape (0)); // the 3/4 cell runs across the bar line
    CHECK (shape (4) == shape (0)); // after the fill, from the cell's first beat again
    CHECK (shape (5) == shape (1));
}

TEST_CASE ("a same-notes copy plays its head's notes; a plain linked part plays its own", "[rt][links]")
{
    std::vector<Part> parts (3);
    for (auto& p : parts)
    {
        p.kind = SectionKind::Chorus;
        p.bars = 4;
    }
    parts[1].linkedTo = 0;
    parts[2].linkedTo = 0;
    parts[2].sameNotes = true;
    ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure (parts), 4);
    const auto bars = w.composeBars (0, 12, ComposeParams{});
    const auto notes = [&] (std::size_t b) {
        std::vector<std::tuple<int, int, int>> n;
        for (const auto& e : bars->bars[b].groove)
            if (e.tick > 0) // the downbeat takes the crash the part before lands
                n.emplace_back (e.tick, (int) e.piece, e.velocity);
        std::sort (n.begin(), n.end());
        return n;
    };
    bool ownDiffers = false;
    for (std::size_t b = 0; b < 3; ++b) // the bars before each part's closing fill
    {
        INFO ("bar " << b);
        CHECK (notes (8 + b) == notes (b));
        ownDiffers = ownDiffers || notes (4 + b) != notes (b);
    }
    CHECK (ownDiffers);
}

TEST_CASE ("a stop-time part strikes each downbeat and leaves the rest of the bar silent", "[rt][kinds]")
{
    // Stop-time, then a verse: its last bar may fill into the verse, the others only strike.
    SongStructure song ({ { SectionKind::StopTime, 3, 1 }, { SectionKind::Verse, 4, 1 } });
    ComposeWorker w (style ("basic_rock"), persona ("marge"), song, 4);
    const auto bars = w.composeBars (0, 4, ComposeParams{});
    for (std::size_t b = 0; b < 2; ++b)
    {
        INFO ("bar " << b);
        const auto& g = bars->bars[b].groove;
        REQUIRE_FALSE (g.empty());
        bool kick = false, cymbal = false;
        for (const auto& e : g)
        {
            CHECK (e.tick == 0);
            kick = kick || e.piece == Piece::Kick;
            cymbal = cymbal || e.piece == Piece::Crash1 || e.piece == Piece::Crash2;
        }
        CHECK (kick);
        CHECK (cymbal);
    }
    // Its last bar: the hit, then the fill into the next part.
    const auto& last = bars->bars[2];
    CHECK (last.isFill);
    CHECK (std::any_of (last.groove.begin(), last.groove.end(),
                        [] (const Event& e) { return e.tick == 0 && e.piece == Piece::Kick; }));
    // The verse plays its groove again.
    CHECK (bars->bars[3].groove.size() > 4);
}

TEST_CASE ("shipped library: the cycling drummers repeat their cell through a part", "[rt][cycle][assets]")
{
    for (const auto& [drummer, cell] :
         std::vector<std::pair<const char*, std::size_t>>{ { "dada", 2 }, { "boris", 4 }, { "terry", 4 } })
    {
        INFO (drummer);
        ComposeWorker w (style ("basic_rock"), persona (drummer),
                         SongStructure ({ { SectionKind::Verse, 9, 1 }, { SectionKind::Outro, 2, 1 } }),
                         4); // an Outro ends it
        const auto bars = w.composeBars (0, 8, ComposeParams{}); // the fill bar (8) left out
        std::set<std::vector<std::pair<int, int>>> shapes;
        for (const auto& b : bars->bars)
        {
            std::vector<std::pair<int, int>> g;
            for (const auto& e : b.groove) g.emplace_back (e.tick, (int) e.piece);
            std::sort (g.begin(), g.end());
            shapes.insert (g);
        }
        CHECK (shapes.size() <= cell);
    }
}

TEST_CASE ("Simplify takes notes away bar by bar, never a velocity, and leaves a locked part alone", "[rt][simplify]")
{
    std::vector<Part> parts{ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 } };
    ComposeWorker w (style ("modern_funk"), persona ("wilde"), SongStructure (parts), 8);
    const auto at = [&w] (float s) {
        ComposeParams p{ 0.7f, 1.0f, 0.0f };
        p.simplify = s;
        return w.composeBars (0, 8, p);
    };
    const auto base = at (0.0f);
    std::size_t before = 0, after = 0;
    const auto full = at (1.0f);
    for (std::size_t b = 0; b < 8; ++b)
    {
        if (base->bars[b].isFill || full->bars[b].isFill || b == 7) continue; // bar 7: the ending's
        before += base->bars[b].groove.size();
        after += full->bars[b].groove.size();
        for (const auto& e : full->bars[b].groove)
        {
            INFO ("bar " << b << " tick " << e.tick);
            CHECK (std::any_of (base->bars[b].groove.begin(), base->bars[b].groove.end(), [&e] (const Event& x) {
                return x.tick == e.tick && x.piece == e.piece && x.velocity == e.velocity;
            }));
        }
    }
    CHECK (after < before / 2);
    // The part's own value wins over the global one.
    auto own = parts;
    own[0].simplify = 1.0f;
    ComposeWorker w2 (style ("modern_funk"), persona ("wilde"), SongStructure (own), 8);
    const auto mixed = w2.composeBars (0, 8, ComposeParams{ 0.7f, 1.0f, 0.0f });
    CHECK (mixed->bars[1].groove.size() == full->bars[1].groove.size());
    CHECK (mixed->bars[5].groove.size() == base->bars[5].groove.size());
}

TEST_CASE ("a simpler song plays a simpler Intro pickup, and still lands on the crash", "[rt][intro][simplify]")
{
    Part intro;
    intro.kind = SectionKind::Intro;
    intro.bars = 2;
    intro.introOverride = IntroDials{ CountIn::Sticks, IntroBody::Groove, IntroPickup::Roll };
    Part verse;
    verse.kind = SectionKind::Verse;
    verse.bars = 2;
    ComposeWorker w (style ("basic_rock"), persona ("marge"), SongStructure ({ intro, verse }), 4);
    ComposeParams p;
    p.simplify = 1.0f;
    const auto bars = w.composeBars (0, 3, p);
    const auto& last = bars->bars[1].groove;
    CHECK (
        std::none_of (last.begin(), last.end(), [] (const Event& e) { return e.articulation == Articulation::Roll; }));
    CHECK (std::any_of (bars->bars[2].groove.begin(), bars->bars[2].groove.end(), [] (const Event& e) {
        return e.tick == 0 && (e.piece == Piece::Crash1 || e.piece == Piece::Crash2);
    }));
}
