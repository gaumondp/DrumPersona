// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// dp_render -- headless renderer + musical-invariant checker (no JUCE, no DAW).
//
// Renders a song for (style x drummer) through EXACTLY the playback path
// (ComposeWorker::composeBars + the realtime scheduler + the .mid tick rule),
// then:
//   * --check   asserts hard invariants (exit 1 on any failure) -- a CI gate;
//   * --summary prints one metrics row per combo (density, per-piece counts,
//               velocity spread, ghosts, flams, fills, bar variety, feel);
//   * --json    writes the same analysis JSON the plugin exports;
//   * --mid     writes the same .mid the plugin exports (GM kit/bridge).
// So an agent can iterate on styles/drummers and judge the real output
// without a person in a DAW.
//
// Usage: dp_render [--assets DIR] [--style ID|all] [--drummer ID|all] [--kit ID]
//                  [--structure demo|Kind:BARSxREPS,...] [--power P] [--perc P]
//                  [--timing T] [--accents A] [--simplify S] [--bpm B] [--sig N/D] [--check] [--summary]
//                  [--require-notes] [--require-groove]
//                  [--json FILE] [--mid FILE] [--kit-file PATH] [--mood ID|NAME|all] [--phrase N/D]
// IDs are file stems (basic_rock, terry) or asset ids. --mood plays the drummer's song mood (its
// id or its name); `all` renders each drummer once as written and once per song mood.

#include "dp_compose/compose.hpp"
#include "dp_compose/intro.hpp"
#include "dp_compose/playability.hpp"
#include "dp_engine/bridge.hpp"
#include "dp_engine/smf.hpp"
#include "dp_model/io.hpp"
#include "dp_model/kit_edit.hpp"
#include "dp_rt/bar_cache.hpp"
#include "dp_rt/emit.hpp"
#include "dp_rt/export_timeline.hpp"
#include "dp_time/time.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace dp;

namespace
{
/**
 * Who plays a stroke: the drummer's limb, or on Limb::Percussion the piece's
 * own player (dp::sameLimb).
 * @param e a stroke.
 * @return a key equal for two strokes of one player only.
 */
std::pair<Limb, int> playerOf (const Event& e) { return { e.limb, e.limb == Limb::Percussion ? (int) e.piece : -1 }; }

struct Opts
{
    std::string assets =
#ifdef DP_ASSETS_XML_DIR
        DP_ASSETS_XML_DIR;
#else
        "assets-xml";
#endif
    std::string style = "basic_rock", drummer = "marge", structure = "demo", kit, kitFile, mood;
    float power = 0.78f, perc = 1.0f, timing = 0.0f, accents = 1.0f, simplify = 0.0f;
    double bpm = 120.0;
    std::uint8_t sigNum = 0, sigDen = 0;       // 0 = the style's own meter
    std::uint8_t phraseNum = 0, phraseDen = 0; // every part's phrase over the bar (0 = none)
    bool check = false, summary = false, requireNotes = false, requireGroove = false;
    std::string json, mid;
};

std::string slurp (const fs::path& p)
{
    std::ifstream f (p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

template <class Def, class Loader> std::vector<std::pair<std::string, Def>> loadAll (const fs::path& dir, Loader load)
{
    std::vector<std::pair<std::string, Def>> out;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator (dir))
        if (e.path().extension() == ".xml") files.push_back (e.path());
    std::sort (files.begin(), files.end());
    for (const auto& p : files)
    {
        auto r = load (slurp (p));
        if (auto* d = std::get_if<Def> (&r))
            out.push_back ({ p.stem().string(), *d });
        else
            std::cerr << "warn: cannot load " << p << "\n";
    }
    return out;
}

template <class Def>
std::vector<std::pair<std::string, Def>> pick (const std::vector<std::pair<std::string, Def>>& all,
                                               const std::string& want)
{
    if (want == "all") return all;
    for (const auto& [stem, d] : all)
        if (stem == want || d.id == want) return { { stem, d } };
    return {};
}

bool parseNum (const std::string& s, double lo, double hi, double& out);

/** Parse "demo" or "Verse:4x2,Chorus:4x1".
    @param s   the --structure value
    @param out the parsed song
    @return false on any malformed part (unknown kind, bars/reps not 1..256) */
bool parseStructure (const std::string& s, SongStructure& out)
{
    if (s == "demo")
    {
        out = SongStructure ({ { SectionKind::Intro, 2, 1 },
                               { SectionKind::Verse, 4, 2 },
                               { SectionKind::Chorus, 4, 2 },
                               { SectionKind::Bridge, 2, 1 },
                               { SectionKind::Outro, 2, 1 } });
        return true;
    }
    std::vector<Part> parts;
    std::stringstream ss (s);
    std::string item;
    while (std::getline (ss, item, ','))
    {
        const auto colon = item.find (':'), x = item.find ('x');
        if (colon == std::string::npos || x == std::string::npos || x < colon) return false;
        const auto kind = sectionKindFromString (item.substr (0, colon));
        if (! kind) return false;
        Part p;
        p.kind = *kind;
        double bars = 0, reps = 0;
        if (! parseNum (item.substr (colon + 1, x - colon - 1), 1, 256, bars)
            || ! parseNum (item.substr (x + 1), 1, 256, reps))
            return false;
        p.bars = (std::uint16_t) bars;
        p.reps = (std::uint16_t) reps;
        parts.push_back (p);
    }
    if (parts.empty()) return false;
    out = SongStructure (std::move (parts));
    return true;
}

/** Parse a whole string as a number in [lo, hi]; false on junk, trailing text
    or out of range (CLI input is a trust boundary). */
bool parseNum (const std::string& s, double lo, double hi, double& out)
{
    char* end = nullptr;
    const double v = std::strtod (s.c_str(), &end);
    if (s.empty() || end != s.c_str() + s.size() || ! std::isfinite (v) || v < lo || v > hi) return false;
    out = v;
    return true;
}

// Human speed (kMinHandGapMs / kMinFootGapMs) comes from dp_compose/playability.hpp:
// the same limit the composer keeps.

bool isCrash (Piece p) { return p == Piece::Crash1 || p == Piece::Crash2 || p == Piece::China || p == Piece::Splash; }
bool isTom (Piece p)
{
    return p == Piece::HighTom || p == Piece::HighMidTom || p == Piece::LowMidTom || p == Piece::LowTom
        || p == Piece::FloorTom || p == Piece::LowFloorTom || p == Piece::Rototom1 || p == Piece::Rototom2
        || p == Piece::Rototom3 || p == Piece::Rototom4;
}
bool isHat (Piece p)
{ return p == Piece::ClosedHat || p == Piece::HalfOpenHat || p == Piece::OpenHat || p == Piece::PedalHat; }

struct Rendered
{
    std::string styleStem, drummerStem;
    StyleDef style;
    PersonaDef drummer;
    SongStructure song;
    ComposeParams params;
    std::uint16_t tpb{ 16 };
    std::uint32_t mtpb{ 4 * kPPQ };
    std::shared_ptr<const BarCache> bars;
    std::optional<KitDef> kit; // --kit: the bars went through this kit
};

std::vector<std::string> fails;
void fail (const Rendered& r, std::uint32_t bar, const std::string& what)
{
    std::ostringstream m;
    m << r.styleStem << " x " << r.drummerStem << " bar " << bar << ": " << what;
    fails.push_back (m.str());
}

/** What makes a song groove rather than tick a bare pulse (--require-groove). */
struct GrooveTraits
{ bool fills = false, snare = false, kickMoves = false; };

/**
 * The groove traits of a rendered song: it fills, its snare speaks, and its
 * kick is not stuck on the downbeat alone.
 * @param bars The composed song.
 * @param from The first bar after the Intro: a sober Intro does not dilute how often the kick moves.
 * @param songBars The song's bars (the final hit after them is not a groove bar).
 * @return The traits found.
 */
GrooveTraits grooveTraits (const BarCache& bars, std::size_t from, std::size_t songBars)
{
    GrooveTraits g;
    std::size_t moving = 0; // bars whose kick strikes somewhere past the downbeat
    for (std::size_t b = 0; b < bars.bars.size(); ++b)
    {
        const Bar& bar = bars.bars[b];
        g.fills = g.fills || bar.isFill;
        bool moved = false;
        for (const auto& e : bar.groove)
        {
            moved = moved || ((e.piece == Piece::Kick || e.piece == Piece::Kick2) && e.tick != 0);
            g.snare =
                g.snare || e.piece == Piece::Snare || e.piece == Piece::SnareRimshot || e.piece == Piece::SideStick;
        }
        moving += moved && b >= from && b < songBars ? 1 : 0;
    }
    // A trait of the groove, not one lucky bar: in at least a tenth of the bars.
    g.kickMoves = moving > 0 && moving * 10 >= songBars - std::min (from, songBars);
    return g;
}

/**
 * --require-groove: a style played in a host meter it does not declare keeps
 * every groove trait it has in its own meter (the "9/8 math rock plays one
 * kick and one snare, no fill" bug).
 * @param r The combo rendered in the host meter.
 * @param own The same combo rendered in the style's own meter.
 * @param from The first bar after the Intro.
 */
void checkGroove (const Rendered& r, const BarCache& own, std::size_t from)
{
    const auto host = grooveTraits (*r.bars, from, own.bars.size()), ref = grooveTraits (own, from, own.bars.size());
    if (ref.fills && ! host.fills) fail (r, 0, "no fill in the whole song (it fills in its own meter)");
    if (ref.snare && ! host.snare) fail (r, 0, "no snare in the whole song (it has one in its own meter)");
    if (ref.kickMoves && ! host.kickMoves) fail (r, 0, "the kick only marks the downbeat (it moves in its own meter)");
}

/** Hard invariants: a failure here is a bug, not a matter of taste. */
void checkInvariants (Rendered& r, const ComposeWorker& w, double bpm, bool requireNotes)
{
    const auto again = w.composeBars (0, r.bars->bars.size(), r.params);
    {
        // Simplify only takes notes away, never a velocity: at the top every groove bar holds a
        // subset of its notes, and the song plays fewer of them.
        auto top = r.params;
        top.simplify = 1.0f;
        const auto simple = w.composeBars (0, r.bars->bars.size(), top);
        std::size_t full = 0, kept = 0;
        for (std::uint32_t b = 0; b < r.bars->bars.size(); ++b)
        {
            const Bar& bar = r.bars->bars[b];
            const Bar& s = simple->bars[b];
            // A fill is its own; the Intro's gestures and the ending's bars too (Simplify steps
            // the ending down: a big ending's roll becomes a single kick).
            const std::size_t endBars = std::max<std::size_t> (1, r.drummer.outroDefaults.bars);
            if (bar.isFill || s.isFill || b < 2 || b + endBars + 1 >= r.bars->bars.size()) continue;
            // A wave's last bar (a swell mood): one hit on the downbeat, a gesture too.
            if (std::all_of (bar.groove.begin(), bar.groove.end(), [] (const Event& e) { return e.tick == 0; }))
                continue;
            full += bar.groove.size();
            kept += s.groove.size();
            // A note may still differ where the full bar plays that hand at that tick: two strokes
            // clashed there (one limb, or one kit pad) and the one Simplify removed won the clash.
            for (const auto& e : s.groove)
                if (std::none_of (bar.groove.begin(), bar.groove.end(), [&e] (const Event& x) {
                        return x.tick == e.tick
                            && ((x.piece == e.piece && x.velocity == e.velocity) || x.limb == e.limb);
                    }))
                {
                    fail (r, b, "Simplify added or changed a note");
                    break;
                }
        }
        // Nothing to take away is fine when the song already plays only on the pulses (a pulse
        // pattern of a percussionist); a note left off them at the top is not.
        const std::vector<std::uint8_t>* grp = r.style.beatGrouping ? &*r.style.beatGrouping : nullptr;
        const auto pulses = countInPulses (r.params.sigNum, r.params.sigDen,
                                           playbackSubdivision (r.style, r.params.sigNum, r.params.sigDen), grp);
        bool offPulse = false;
        for (std::uint32_t b = 2; pulses && b < simple->bars.size(); ++b)
            if (! simple->bars[b].isFill)
                for (const auto& e : simple->bars[b].groove)
                    offPulse = offPulse || ! std::binary_search (pulses->ticks.begin(), pulses->ticks.end(), e.tick);
        if (! r.drummer.soundless && full > 0 && kept >= full && offPulse)
            fail (r, 0, "Simplify at the top takes no note away");
    }
    auto cap = playerCapacity (r.style, r.drummer); // the style's voices + the crash and hat foot every kit has
                                                    // (+ a percussionist's own percussion)
    if (r.drummer.moodNoCymbals) cap.insert (Piece::Cowbell); // the time on the beats, with no cymbal
    if (r.kit)
    {
        // With a kit, a style voice may land on its kit stand-in (kit routing).
        const auto styleVoices = cap;
        for (const Piece p : styleVoices)
        {
            std::vector<Event> one (1);
            one[0].piece = p;
            one[0].velocity = 100;
            applyKitRouting (one, *r.kit);
            for (const auto& e : one) cap.insert (e.piece);
        }
    }
    const FillDials dials = r.drummer.fillDefaults;
    const bool noCrashDials =
        dials.endCrash <= 0.0f && dials.startCrash <= 0.0f && dials.snareCrash <= 0.0f && dials.kickCymbal <= 0.0f;
    for (std::uint32_t b = 0; b < r.bars->bars.size(); ++b)
    {
        const Bar& bar = r.bars->bars[b];
        const Bar& rep = again->bars[b];
        // 1. Determinism: the same bar on every replay.
        bool same = rep.groove.size() == bar.groove.size() && rep.isFill == bar.isFill;
        for (std::size_t k = 0; same && k < bar.groove.size(); ++k)
            same = bar.groove[k].tick == rep.groove[k].tick && bar.groove[k].piece == rep.groove[k].piece
                && bar.groove[k].velocity == rep.groove[k].velocity
                && bar.groove[k].microTimingMs == rep.groove[k].microTimingMs;
        if (! same) fail (r, b, "not deterministic (a replay differs)");
        // 2. Soundless plays nothing.
        if (r.drummer.soundless && ! bar.groove.empty()) fail (r, b, "soundless drummer plays notes");
        if (requireNotes && ! r.drummer.soundless && bar.groove.empty()) fail (r, b, "empty bar");
        // 2b. A percussionist plays only percussion: the drums are the drummer's.
        if (r.drummer.percussionist)
            for (const auto& e : bar.groove)
                if (! isPercussionistPiece (e.piece))
                    fail (r, b, std::string ("percussionist plays a drum voice: ") + std::string (toString (e.piece)));
        std::map<std::uint16_t, std::set<Limb>> limbsAt;
        std::map<std::pair<std::uint16_t, std::pair<Limb, int>>, int> strokes; // per player (playerOf)
        std::map<std::pair<std::uint16_t, Piece>, int> pieceAt;
        for (const auto& e : bar.groove)
        {
            // 3. Valid MIDI values, micro-timing inside the scheduler window.
            if (e.velocity < 1 || e.velocity > 127) fail (r, b, "velocity out of 1..127");
            if (std::abs (e.microTimingMs) > kMaxMicroMs) fail (r, b, "micro-timing beyond +-150 ms (clamped)");
            if (e.tick >= r.tpb) fail (r, b, "tick outside the bar grid");
            // 4. Capacity: never a voice the style does not declare.
            if (cap.find (e.piece) == cap.end())
                fail (r, b, std::string ("piece outside the style: ") + std::string (toString (e.piece)));
            // 4b. The kit (--kit): never a piece the kit does not play.
            if (r.kit && ! kitActivePieces (*r.kit).count (e.piece))
                fail (r, b, std::string ("piece outside the kit: ") + std::string (toString (e.piece)));
            // 5. No crash at all when every crash dial is 0 (fill bars).
            if (bar.isFill && noCrashDials && isCrash (e.piece))
                fail (r, b, "crash in a fill with every crash dial at 0");
            if (e.articulation == Articulation::Grace)
            {
                // 6. A flam grace sits kFlamLeadMs ahead of its own, louder stroke.
                const auto m = std::find_if (bar.groove.begin(), bar.groove.end(), [&] (const Event& s) {
                    return s.articulation != Articulation::Grace && s.tick == e.tick && s.piece == e.piece
                        && s.limb == e.limb;
                });
                if (m == bar.groove.end())
                    fail (r, b, "orphan flam grace");
                else
                {
                    if (std::abs ((m->microTimingMs - e.microTimingMs) - kFlamLeadMs) > 0.01f)
                        fail (r, b, "flam lead is not 25 ms");
                    if (e.velocity >= m->velocity) fail (r, b, "flam grace not softer than its stroke");
                }
                continue;
            }
            if (e.limb != Limb::Percussion) limbsAt[e.tick].insert (e.limb); // the drummer's own four
            if (++strokes[{ e.tick, playerOf (e) }] > 1) fail (r, b, "one limb strikes twice on one tick");
            // 6b. One drum is struck once per tick (two hands on one tambourine = one note).
            if (++pieceAt[{ e.tick, e.piece }] > 1) fail (r, b, "one piece struck twice on one tick");
        }
        // 7. Four limbs at most.
        for (const auto& [t, ls] : limbsAt)
            if (ls.size() > 4) fail (r, b, "more than 4 limbs at once");
        // 8. A whole bar fits the MIDI buffer the host wrapper pre-reserves, so
        //    processBlock's addEvent never allocates even if one block spans a
        //    bar. JUCE's VST3 wrapper (preparePlugin) and clap-juce-extensions
        //    (activate) call midiBuffer.ensureSize (2048); a message costs 3 +
        //    4 + 2 bytes (juce_MidiBuffer.cpp addEvent); a hit is note-on +
        //    note-off + maybe a hi-hat CC; leave room for a full pad audition.
        // Count what is sent: a note-on and a note-off per hit, plus the CC only
        // a hi-hat stroke carries (any bridge may turn it on). The window is
        // four quarter notes (a 4/4 bar, 0.8 s even at 300 BPM): no host block
        // spans that much, so a long 9/4 or 17/8 bar is judged per 4/4 span.
        constexpr std::size_t kHostMidiReserve = 2048, kMsgBytes = 9, kAuditionBytes = 34 * 2 * kMsgBytes;
        const auto window =
            (std::uint32_t) std::min<double> (r.tpb, r.tpb * 4.0 / ((double) r.params.sigNum * 4.0 / r.params.sigDen));
        for (const auto& w : bar.groove)
        {
            std::size_t bytes = 0;
            for (const auto& e : bar.groove)
                if (e.tick >= w.tick && e.tick < w.tick + window)
                    bytes += kMsgBytes
                        * (e.piece == Piece::ClosedHat || e.piece == Piece::OpenHat || e.piece == Piece::PedalHat ? 3
                                                                                                                  : 2);
            if (bytes > kHostMidiReserve - kAuditionBytes)
            {
                fail (r, b,
                      "four beats exceed the host's pre-reserved MIDI buffer (would allocate on the audio thread)");
                break;
            }
        }
    }

    // 10. Human speed: one limb never strikes two single strokes closer than a
    //     hand or foot can (a flam grace, a double/bounce/roll stroke rebound
    //     off the stick and are exempt). Across bar lines too.
    {
        const double msPerTick = (double) r.params.sigNum * 4.0 / r.params.sigDen * (60000.0 / bpm) / r.tpb;
        struct Hit
        {
            double ms;
            std::uint32_t bar;
            const Event* e;
        };
        std::map<std::pair<Limb, int>, std::vector<Hit>> at;
        for (std::uint32_t b = 0; b < r.bars->bars.size(); ++b)
            for (const auto& e : r.bars->bars[b].groove)
                if (e.articulation == Articulation::Single || e.articulation == Articulation::Brush
                    || e.articulation == Articulation::Flam)
                    at[playerOf (e)].push_back ({ ((double) b * r.tpb + e.tick) * msPerTick + e.microTimingMs, b, &e });
        for (auto& [player, hits] : at)
        {
            const Limb limb = player.first;
            std::sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.ms < b.ms; });
            const double minGap = (limb == Limb::LeftFoot || limb == Limb::RightFoot) ? kMinFootGapMs : kMinHandGapMs;
            for (std::size_t i = 1; i < hits.size(); ++i)
                if (hits[i].ms - hits[i - 1].ms < minGap)
                {
                    const auto desc = [] (const Hit& h) {
                        std::ostringstream o;
                        o << toString (h.e->piece) << "@" << h.e->tick << (h.e->microTimingMs >= 0 ? "+" : "")
                          << h.e->microTimingMs << "ms" << (h.e->priority <= 5 ? "(p" : "(P") << (int) h.e->priority
                          << ")";
                        return o.str();
                    };
                    std::ostringstream m;
                    m << "faster than a " << toString (limb) << " can play: " << desc (hits[i - 1]) << " then "
                      << desc (hits[i]) << ", " << (int) (hits[i].ms - hits[i - 1].ms) << " ms apart";
                    fail (r, hits[i].bar, m.str());
                    break;
                }
        }
    }

    // 9. Playback timing == .mid timing: schedule with the realtime scheduler
    //    (512-sample blocks, 48 kHz) and compare each hit to midiTickOf.
    const double sr = 48000.0, spq = 60.0 / bpm * sr, msPerQ = 60000.0 / bpm;
    const double qPerBar = (double) r.params.sigNum * 4.0 / r.params.sigDen;
    std::vector<double> playMs, midiMs;
    const long long total = (long long) std::ceil (r.bars->bars.size() * qPerBar * spq);
    for (long long s0 = 0; s0 < total; s0 += 512)
    {
        BlockWindow bw;
        bw.ppqStart = (double) s0 / spq;
        bw.ppqEnd = (double) (s0 + 512) / spq;
        bw.samplesPerQuarter = spq;
        bw.msPerQuarter = msPerQ;
        bw.ticksPerQuarter = r.tpb / qPerBar;
        bw.ticksPerBar = r.tpb;
        bw.numSamples = 512;
        bw.continuous = s0 != 0;
        forEachHitInBlock (
            bw, [&] (std::uint64_t i) { return r.bars->bar (i); },
            [&] (const Event&, int s) { playMs.push_back ((double) (s0 + s) / sr * 1000.0); });
    }
    for (std::uint32_t b = 0; b < r.bars->bars.size(); ++b)
        for (const auto& e : r.bars->bars[b].groove)
            midiMs.push_back (midiTickOf (e, b, r.tpb, r.mtpb, kPPQ, msPerQ) * msPerQ / kPPQ);
    std::sort (playMs.begin(), playMs.end());
    std::sort (midiMs.begin(), midiMs.end());
    if (playMs.size() != midiMs.size())
        fail (r, 0, "playback and .mid hold a different number of hits");
    else
        for (std::size_t i = 0; i < playMs.size(); ++i)
            if (std::abs (playMs[i] - midiMs[i]) > 1.0)
            {
                fail (r, 0, "playback and .mid timing differ by > 1 ms");
                break;
            }
    // 10. A percussionist plays its percussion in every style (reported 2026-11-14: Percu was
    //     silent through bossa nova, its claves and congas waiting for a style that had them),
    //     on any kit that has a pad for one of its own patterns' pieces (a drums-only kit, or one
    //     with only a hand clap, leaves it nothing to play).
    std::set<Piece> own;
    for (const auto& lane : r.drummer.percussion.lanes) own.insert (lane.piece);
    for (const auto& el : r.drummer.personality)
        if (const auto* tg = std::get_if<TomPatternElement> (&el.element); tg != nullptr && el.enabled)
            for (const auto& step : tg->pattern) own.insert (step.second);
    bool kitHasPercussion = ! r.kit;
    if (r.kit)
        for (const Piece p : kitActivePieces (*r.kit)) kitHasPercussion = kitHasPercussion || own.count (p) > 0;
    if (r.drummer.percussionist && ! r.drummer.soundless && kitHasPercussion)
    {
        std::size_t perc = 0;
        for (const auto& bar : r.bars->bars)
            for (const auto& e : bar.groove) perc += isPercussionistPiece (e.piece) && e.piece != Piece::Sticks ? 1 : 0;
        if (perc == 0) fail (r, 0, "percussionist plays no percussion in the whole song");
    }
}

/**
 * A JSON string body (RFC 8259): quote and backslash escaped, and every
 * control character below 0x20 as \uXXXX, so a name with a newline stays valid.
 * @param s UTF-8 text.
 * @return the escaped text.
 */
std::string jsonEscape (const std::string& s)
{
    std::string o;
    for (const char c : s)
    {
        if (c == '"' || c == '\\')
            o += std::string ("\\") + c;
        else if ((unsigned char) c < 0x20)
        {
            char u[8];
            std::snprintf (u, sizeof (u), "\\u%04x", (unsigned) (unsigned char) c);
            o += u;
        }
        else
            o += c;
    }
    return o;
}

/** Same schema as the plugin's "Export analysis (JSON)". */
void writeJson (const Rendered& r, double bpm, std::ostream& o)
{
    o << "{\"globalStyle\":\"" << jsonEscape (r.style.id) << "\",\"globalDrummer\":\""
      << jsonEscape (r.drummer.displayName) << "\",\"power\":" << r.params.power
      << ",\"meterNum\":" << (int) r.params.sigNum << ",\"meterDen\":" << (int) r.params.sigDen << ",\"bpm\":" << bpm
      << ",\"percussion\":" << r.params.percLimit << ",\"timing\":" << r.params.timing << ",\"parts\":" << r.song.size()
      << ",\"totalBars\":" << r.song.totalBars() << ",\"partsData\":[";
    for (std::size_t i = 0; i < r.song.size(); ++i)
    {
        const Part& p = r.song.parts()[i];
        const auto start = r.song.barStartOf (i).value_or (0);
        const FillDials fd = r.song.resolveFillDials (i, r.drummer.fillDefaults);
        o << (i ? "," : "") << "{\"index\":" << i << ",\"kind\":\"" << toString (p.kind) << "\",\"bars\":" << p.bars
          << ",\"reps\":" << p.reps << ",\"startBar\":" << start << ",\"linkedHead\":" << r.song.groupHead (i)
          << ",\"styleId\":\"" << jsonEscape (r.style.id) << "\",\"drummer\":\"" << jsonEscape (r.drummer.displayName)
          << "\",\"endCrash\":" << fd.endCrash << ",\"startCrash\":" << fd.startCrash << ",\"tomFocus\":" << fd.tomFocus
          << ",\"densityScale\":" << fd.densityScale << ",\"barsData\":[";
        for (std::uint32_t b = 0; b < (std::uint32_t) p.bars * p.reps; ++b)
        {
            const Bar* bar = r.bars->bar (start + b);
            if (! bar) continue;
            // Same per-bar fields as the plugin's analysis JSON (one meter here).
            o << (b ? "," : "") << "{\"bar\":" << start + b << ",\"fill\":" << (bar->isFill ? "true" : "false")
              << ",\"meterNum\":" << (int) r.params.sigNum << ",\"meterDen\":" << (int) r.params.sigDen
              << ",\"bpm\":" << bpm << ",\"ticksPerBar\":" << r.tpb << ",\"events\":[";
            bool first = true;
            auto ev = [&] (const Event& e, bool edit) {
                o << (first ? "" : ",") << "{\"tick\":" << e.tick << ",\"piece\":\"" << toString (e.piece)
                  << "\",\"limb\":\"" << toString (e.limb) << "\",\"vel\":" << (int) e.velocity
                  << ",\"microMs\":" << e.microTimingMs
                  << (e.articulation == Articulation::Grace ? ",\"grace\":true" : "") << (edit ? ",\"edit\":true" : "")
                  << "}";
                first = false;
            };
            for (const auto& e : bar->groove) ev (e, false);
            for (const auto& e : bar->locked) ev (e, true);
            o << "]}";
        }
        o << "]}";
    }
    o << "]}\n";
}

/** Same bytes as the plugin's .mid export, through a GM kit + channel-10 bridge. */
bool writeMid (const Rendered& r, double bpm, const KitDef& kit, const BridgeDef& bridge, const std::string& path)
{
    // The plugin's timeline (one meter, one tempo here), so the file declares
    // its time signature too (SMF 1.0: tempo AND time signature), and the
    // plugin's own note stream (groove and locked notes alike).
    const auto tl =
        exportTimeline (nullptr, r.style, 0, r.bars->bars.size(), r.params.sigNum, r.params.sigDen, bpm, kPPQ);
    const auto stream = midiStream (r.bars->bars, tl, kit, bridge);
    const auto bytes = writeSmfTimed (stream.notes, stream.ccs, (std::uint16_t) kPPQ, tl.smf);
    std::ofstream f (path, std::ios::binary);
    f.write (reinterpret_cast<const char*> (bytes.data()), (std::streamsize) bytes.size());
    return (bool) f;
}

/** One metrics row: what an ear would judge, as numbers. */
void printSummary (const Rendered& r)
{
    const double n = std::max<std::size_t> (1, r.bars->bars.size());
    std::size_t notes = 0, kick = 0, snare = 0, hat = 0, tom = 0, cym = 0, ghosts = 0, flams = 0, fills = 0;
    double vSum = 0, vSq = 0, mSum = 0, mSq = 0;
    std::set<std::string> shapes;
    for (const auto& bar : r.bars->bars)
    {
        fills += bar.isFill;
        std::string shape;
        for (const auto& e : bar.groove)
        {
            ++notes;
            if (e.articulation == Articulation::Grace)
            {
                ++flams;
                continue;
            }
            vSum += e.velocity;
            vSq += (double) e.velocity * e.velocity;
            mSum += e.microTimingMs;
            mSq += (double) e.microTimingMs * e.microTimingMs;
            if (e.piece == Piece::Kick)
                ++kick;
            else if (e.piece == Piece::Snare || e.piece == Piece::SnareRimshot)
            {
                ++snare;
                if (e.velocity < 55) ++ghosts;
            }
            else if (isHat (e.piece) || e.piece == Piece::Ride || e.piece == Piece::RideBell)
                ++hat;
            else if (isTom (e.piece))
                ++tom;
            else if (isCrash (e.piece))
                ++cym;
            shape += std::to_string (e.tick) + std::string (toString (e.piece)) + ";";
        }
        shapes.insert (shape);
    }
    const double strokes = std::max (1.0, (double) (notes - flams));
    const double vMean = vSum / strokes, vStd = std::sqrt (std::max (0.0, vSq / strokes - vMean * vMean));
    const double mMean = mSum / strokes, mStd = std::sqrt (std::max (0.0, mSq / strokes - mMean * mMean));
    std::printf (
        "%-22s %-10s %5.1f %4.1f %4.1f %4.1f %4.1f %4.2f | vel %5.1f+-%4.1f | ghost %3zu flam %3zu fill %2zu | shapes %2zu/%-3zu | feel %+5.1f+-%4.1fms\n",
        r.styleStem.c_str(), r.drummerStem.c_str(), notes / n, kick / n, snare / n, hat / n, tom / n, cym / n, vMean,
        vStd, ghosts, flams, fills, shapes.size(), r.bars->bars.size(), mMean, mStd);
}
} // namespace

int main (int argc, char** argv)
{
    Opts o;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            return i + 1 < argc ? argv[++i] : std::string();
        };
        if (a == "--assets")
            o.assets = next();
        else if (a == "--style")
            o.style = next();
        else if (a == "--drummer")
            o.drummer = next();
        else if (a == "--kit")
            o.kit = next();
        else if (a == "--kit-file")
            o.kitFile = next(); // a kit XML anywhere (a user's imported SoundFont kit)
        else if (a == "--structure")
            o.structure = next();
        else if (a == "--power" || a == "--perc" || a == "--timing" || a == "--bpm" || a == "--accents"
                 || a == "--simplify")
        {
            const double lo = a == "--timing" ? -1.0 : a == "--bpm" ? 20.0 : 0.0;
            const double hi = a == "--bpm" ? 400.0 : a == "--accents" ? 2.0 : 1.0;
            double v = 0;
            if (! parseNum (next(), lo, hi, v))
            {
                std::cerr << "bad " << a << " (range " << lo << ".." << hi << ")\n";
                return 2;
            }
            if (a == "--power")
                o.power = (float) v;
            else if (a == "--perc")
                o.perc = (float) v;
            else if (a == "--timing")
                o.timing = (float) v;
            else if (a == "--accents")
                o.accents = (float) v;
            else if (a == "--simplify")
                o.simplify = (float) v;
            else
                o.bpm = v;
        }
        else if (a == "--sig")
        {
            const auto s = next();
            const auto sl = s.find ('/');
            double num = 0, den = 0;
            if (sl == std::string::npos || ! parseNum (s.substr (0, sl), 1, 32, num)
                || ! parseNum (s.substr (sl + 1), 1, 32, den))
            {
                std::cerr << "bad --sig (N/D)\n";
                return 2;
            }
            o.sigNum = (std::uint8_t) num;
            o.sigDen = (std::uint8_t) den;
        }
        else if (a == "--check")
            o.check = true;
        else if (a == "--summary")
            o.summary = true;
        else if (a == "--require-notes")
            o.requireNotes = true; // every bar plays something
        else if (a == "--require-groove")
            o.requireGroove = true; // any style in any meter still grooves
        else if (a == "--json")
            o.json = next();
        else if (a == "--mid")
            o.mid = next();
        else if (a == "--mood")
            o.mood = next();
        else if (a == "--phrase")
        {
            const auto s = next();
            const auto sl = s.find ('/');
            double num = 0, den = 0;
            if (sl == std::string::npos || ! parseNum (s.substr (0, sl), 1, 32, num)
                || ! parseNum (s.substr (sl + 1), 2, 16, den))
            {
                std::cerr << "bad --phrase (N/D)\n";
                return 2;
            }
            o.phraseNum = (std::uint8_t) num;
            o.phraseDen = (std::uint8_t) den;
        }
        else
        {
            std::cerr << "unknown option " << a << " (see the header of dp_render.cpp)\n";
            return 2;
        }
    }
    if (! o.check && o.json.empty() && o.mid.empty()) o.summary = true;

    const fs::path root (o.assets);
    const auto styles = pick (loadAll<StyleDef> (root / "styles", loadStyleXml), o.style);
    const auto drummers = pick (loadAll<PersonaDef> (root / "personas", loadPersonaXml), o.drummer);
    const auto percussionStyles = loadAll<PercussionStyleDef> (root / "percussion", loadPercussionStyleXml);
    // Each drummer with the song moods to play it in ("" = as written), and a percussionist with
    // each percussion style that stars it (by file name).
    struct Run
    {
        std::string drummer, mood, percussion; // stems and mood id; "" = as written, no percussion style
    };
    std::vector<Run> runs;
    std::map<std::string, std::string> moodNames; // mood id -> shown name
    const auto addRun = [&] (const std::string& dStem, const std::string& mood, const PersonaDef& pe) {
        std::vector<std::string> percs;
        if (pe.percussionist)
            for (const auto& [pStem, ps] : percussionStyles)
                if (std::find (ps.suggestedPersonas.begin(), ps.suggestedPersonas.end(), pe.id)
                    != ps.suggestedPersonas.end())
                    percs.push_back (pStem);
        // shortcut: --json/--mid write one file, so a percussionist plays its first style there.
        if (percs.size() > 1 && (! o.json.empty() || ! o.mid.empty())) percs.resize (1);
        if (percs.empty()) runs.push_back ({ dStem, mood, {} });
        for (auto& p : percs) runs.push_back ({ dStem, mood, std::move (p) });
    };
    for (const auto& [dStem, pe] : drummers)
    {
        if (o.mood.empty() || o.mood == "all") addRun (dStem, "", pe);
        for (const auto& m : pe.moods)
        {
            if (m.section) continue; // a section mood plays in its own parts
            moodNames[m.id] = m.name;
            if (o.mood == "all" || o.mood == m.id || o.mood == m.name) addRun (dStem, m.id, pe);
        }
    }
    if (runs.empty())
    {
        std::cerr << "no such mood\n";
        return 2;
    }
    if (styles.empty() || drummers.empty())
    {
        std::cerr << "no such style/drummer\n";
        return 2;
    }
    std::optional<KitDef> kit;
    if (! o.kit.empty())
    {
        const auto kits = pick (loadAll<KitDef> (root / "kits", loadKitXml), o.kit);
        if (kits.empty())
        {
            std::cerr << "no such kit\n";
            return 2;
        }
        kit = kits.front().second;
    }
    if (! o.kitFile.empty())
    {
        auto k = loadKitXml (slurp (o.kitFile));
        if (! std::holds_alternative<KitDef> (k))
        {
            std::cerr << "cannot read the kit file " << o.kitFile << "\n";
            return 2;
        }
        kit = std::get<KitDef> (k);
    }
    SongStructure song;
    if (! parseStructure (o.structure, song))
    {
        std::cerr << "bad --structure\n";
        return 2;
    }
    if (o.phraseNum)
    {
        auto parts = song.parts();
        for (auto& p : parts) p.phrase = { o.phraseNum, o.phraseDen };
        song = SongStructure (std::move (parts));
    }
    if ((! o.json.empty() || ! o.mid.empty()) && styles.size() * runs.size() != 1)
    {
        std::cerr << "--json/--mid need one style and one drummer\n";
        return 2;
    }

    if (o.summary)
        std::printf ("%-22s %-10s %5s %4s %4s %4s %4s %4s   (per bar)\n", "style", "drummer", "notes", "kick", "snr",
                     "hat", "tom", "cym");
    std::size_t combos = 0;
    for (const auto& [sStem, st] : styles)
        for (const auto& run : runs)
        {
            const auto& moodId = run.mood;
            const auto& pe = std::find_if (drummers.begin(), drummers.end(), [&run] (const auto& d) {
                                 return d.first == run.drummer;
                             })->second;
            const std::string dStem = (moodId.empty() ? run.drummer : run.drummer + ":" + moodNames[moodId])
                + (run.percussion.empty() ? "" : "+" + run.percussion);
            Rendered r;
            r.styleStem = sStem;
            r.drummerStem = dStem;
            r.style = st;
            r.drummer = pe;
            for (const auto& m : pe.moods) // a mood with no cymbal brings its own cowbell
                if (m.id == moodId && m.noCymbals) r.drummer.moodNoCymbals = true;
            r.song = song;
            const std::uint8_t num = o.sigNum ? o.sigNum : st.timeSignature.first;
            const std::uint8_t den = o.sigDen ? o.sigDen : st.timeSignature.second;
            const auto ts = TimeSignature::make (num, den);
            // Playback's grid (an exact multiple of the style's subdivision).
            const auto tpb = ts ? ts->ticksPerBar (playbackSubdivision (st, num, den)) : std::nullopt;
            const auto mtpb = ts ? ts->midiTicksPerBar() : std::nullopt;
            if (! tpb || ! mtpb)
            {
                // A meter with no playback grid would play silence: a failure.
                r.styleStem = sStem;
                r.drummerStem = dStem;
                fail (r, 0, "no playback grid for " + std::to_string (num) + "/" + std::to_string (den) + " (silence)");
                continue;
            }
            r.tpb = *tpb;
            r.mtpb = *mtpb;
            r.params = { o.power, o.perc, o.timing, num, den, o.accents, (float) std::round (o.bpm) };
            r.params.simplify = o.simplify;
            // One worker per song: its mood, its percussion style, its kit.
            const StyleDef& style = st; // (a lambda captures no structured binding in C++17)
            const auto workerFor = [&] (const SongStructure& sng) {
                auto wk = std::make_unique<ComposeWorker> (style, pe, sng, 1);
                wk->setSongMood (moodId);
                // A percussionist plays the run's percussion style.
                for (const auto& [pStem, ps] : percussionStyles)
                    if (pStem == run.percussion)
                    {
                        wk->setPercussionStyle (ps);
                        r.drummer = withPercussionStyle (pe, ps);
                    }
                if (kit)
                {
                    r.kit = kit;
                    wk->setKit (std::make_shared<const KitDef> (*kit));
                }
                return wk;
            };
            const auto wp = workerFor (song);
            auto& w = *wp;
            // The song and its ending (the bars after the last: a long ending takes two), as playback
            // and the plugin's .mid.
            {
                // The silence after the ending is not a bar of the song (a fade has no final hit).
                auto bars = std::make_shared<BarCache> (
                    *w.composeBars (0, song.totalBars() + (song.empty() ? 0 : 2), r.params));
                while (bars->bars.size() > song.totalBars() && bars->bars.back().groove.empty()) bars->bars.pop_back();
                r.bars = bars;
            }
            ++combos;
            if (o.check) checkInvariants (r, w, o.bpm, o.requireNotes);
            if (o.check && o.requireGroove)
            {
                // The grooves and fills compared, not the drummer's Intro and ending gestures: both
                // renders open (the roll) and end (kick and crash) the same way, and the traits are
                // read after the Intro (a sober Intro is not a missing trait).
                std::vector<Part> parts = song.parts();
                for (auto& p : parts)
                    if (p.kind == SectionKind::Intro) p.introOverride = IntroDials{};
                if (! parts.empty()) parts.back().outroOverride = OutroDials{ Ending::Crash };
                const auto gp = workerFor (SongStructure (parts));
                Rendered host = r;
                host.bars = gp->composeBars (0, song.totalBars() + (song.empty() ? 0 : 1), r.params);
                auto ownMeter = r.params;
                ownMeter.sigNum = st.timeSignature.first;
                ownMeter.sigDen = st.timeSignature.second;
                std::size_t intro = 0;
                for (const auto& p : parts)
                {
                    if (p.kind != SectionKind::Intro) break;
                    intro += (std::size_t) p.bars * p.reps;
                }
                checkGroove (host, *gp->composeBars (0, song.totalBars(), ownMeter), intro);
            }
            if (o.summary) printSummary (r);
            if (! o.json.empty())
            {
                if (o.json == "-")
                    writeJson (r, o.bpm, std::cout);
                else
                {
                    std::ofstream f (o.json);
                    writeJson (r, o.bpm, f);
                }
            }
            if (! o.mid.empty())
            {
                // The kit played (--kit, --kit-file) gives the notes; else the full General MIDI kit.
                auto kit = r.kit ? std::variant<KitDef, LoadError> (*r.kit)
                                 : loadKitXml (slurp (root / "kits" / "full_gm.xml"));
                auto br = loadBridgeXml (slurp (root / "bridges" / "gm_channel10.xml"));
                if (! std::holds_alternative<KitDef> (kit) || ! std::holds_alternative<BridgeDef> (br)
                    || ! writeMid (r, o.bpm, std::get<KitDef> (kit), std::get<BridgeDef> (br), o.mid))
                {
                    std::cerr << "cannot write " << o.mid << "\n";
                    return 1;
                }
            }
        }

    if (o.check)
    {
        const char* env = std::getenv ("DP_RENDER_MAX_FAILS"); // print more for triage
        const std::size_t kMaxPrinted = env ? (std::size_t) std::strtoul (env, nullptr, 10) : 40;
        for (std::size_t i = 0; i < fails.size() && i < kMaxPrinted; ++i) std::cerr << "FAIL " << fails[i] << "\n";
        if (fails.size() > kMaxPrinted) std::cerr << "... " << fails.size() - kMaxPrinted << " more\n";
        std::cerr << combos << " combos checked, " << fails.size() << " failures\n";
        return fails.empty() ? 0 : 1;
    }
    return 0;
}
