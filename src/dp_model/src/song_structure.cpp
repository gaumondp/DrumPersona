// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Flat string (de)serialization for SongStructure. Kept out of the plugin so
// the DAW-state format is pure C++ and unit-tested without JUCE.

#include "dp_model/song_structure.hpp"
#include "dp_model/io.hpp"
#include "dp_model/num.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace dp
{
namespace
{
// Split `text` on a single-char delimiter, keeping empty fields (so a trailing
// empty override is preserved and the field count stays stable).
std::vector<std::string> split (const std::string& text, char delim)
{
    std::vector<std::string> out;
    std::string cur;
    std::istringstream in (text);
    while (std::getline (in, cur, delim)) out.push_back (cur);
    // getline drops a trailing empty field; restore it if text ends with delim.
    if (! text.empty() && text.back() == delim) out.push_back (std::string{});
    return out;
}

/**
 * A whole number written with digits only (a take, a time in seconds), exactly: no float on the
 * way, so a time of 1.7 billion seconds keeps its last digits.
 * @param s the text.
 * @return the number, or nullopt for anything else.
 */
std::optional<std::uint64_t> parseCount (const std::string& s)
{
    if (s.empty() || s.size() > 19 || ! std::all_of (s.begin(), s.end(), [] (char c) { return c >= '0' && c <= '9'; }))
        return std::nullopt;
    return std::stoull (s);
}

/**
 * Encode a locked part's bars: bars joined by '|', each "num,den,fill" then its
 * events, each "/tick,piece,limb,vel,articulation,priority,microMs". No ':' or
 * ';', the structure's own separators.
 * @param bars the frozen bars.
 * @return the field, empty when there are none.
 */
std::string encodeFrozen (const std::vector<FrozenBar>& bars)
{
    std::ostringstream o;
    for (std::size_t b = 0; b < bars.size(); ++b)
    {
        if (b > 0) o << '|';
        o << (int) bars[b].sigNum << ',' << (int) bars[b].sigDen << ',' << (bars[b].isFill ? 1 : 0);
        for (const auto& e : bars[b].events)
            o << '/' << e.tick << ',' << toString (e.piece) << ',' << (int) e.limb << ',' << (int) e.velocity << ','
              << toString (e.articulation) << ',' << (int) e.priority << ',' << formatNumber (e.microTimingMs);
    }
    return o.str();
}

/**
 * Decode encodeFrozen's field. Any malformed or out-of-range value refuses the
 * whole field (a lock with half its notes would play a broken part).
 * @param s the field.
 * @return the bars, or empty.
 */
std::vector<FrozenBar> decodeFrozen (const std::string& s)
{
    std::vector<FrozenBar> out;
    if (s.empty()) return out;
    try
    {
        for (const auto& barText : split (s, '|'))
        {
            const auto items = split (barText, '/');
            const auto head = split (items.at (0), ',');
            if (head.size() != 3) return {};
            FrozenBar fb;
            const auto n = [] (const std::string& t) {
                return parseInt (t).value_or (-1);
            }; // -1: refused below
            const int num = n (head[0]), den = n (head[1]);
            if (num < 1 || num > 64 || den < 1 || den > 64) return {};
            fb.sigNum = (std::uint8_t) num;
            fb.sigDen = (std::uint8_t) den;
            fb.isFill = head[2] == "1";
            for (std::size_t i = 1; i < items.size(); ++i)
            {
                const auto v = split (items[i], ',');
                if (v.size() != 7) return {};
                // The piece and the stroke by name: one added before them never changes these notes.
                const auto piece = pieceFromString (v[1]);
                const auto art = articulationFromString (v[4]);
                const int tick = n (v[0]), limb = n (v[2]), vel = n (v[3]), prio = n (v[5]);
                if (tick < 0 || tick > 0xFFFF || ! piece || limb < 0 || limb >= kNumLimbs || vel < 0 || vel > 127
                    || ! art || prio < 0 || prio > 255)
                    return {};
                const auto parsed = parseNumber (v[6]);
                if (! parsed || std::abs (*parsed) > 1000.0f) return {};
                const float micro = *parsed;
                Event e;
                e.tick = (std::uint16_t) tick;
                e.piece = *piece;
                e.limb = (Limb) limb;
                e.velocity = (std::uint8_t) vel;
                e.articulation = *art;
                e.priority = (std::uint8_t) prio;
                e.microTimingMs = micro;
                fb.events.push_back (e);
            }
            out.push_back (std::move (fb));
        }
    }
    catch (...)
    {
        return {};
    }
    return out;
}

// Encode a FillDials as a ','-joined field (31 values, fixed order). Empty when
// there is no override. Decoded by decodeFillDials; order must stay in sync.
std::string encodeFillDials (const FillDials& d)
{
    const auto f = [] (float v) {
        return formatNumber (v);
    };
    const auto i = [] (int v) {
        return std::to_string (v);
    };
    std::string o;
    for (const auto& field : { f (d.densityScale),
                               f (d.tomFocus),
                               f (d.snareFocus),
                               f (d.ghosts),
                               f (d.stEmph),
                               f (d.shuffle),
                               f (d.uniformity),
                               f (d.snareCrash),
                               f (d.tomRange),
                               i ((int) d.tomDirection),
                               f (d.stop),
                               i ((int) d.lengthBeats),
                               f (d.lengthVary),
                               f (d.simplify),
                               f (d.doubleStrokes),
                               f (d.kickSingles),
                               f (d.kickDoubles),
                               f (d.kickCymbal),
                               f (d.startCrash),
                               f (d.endCrash),
                               f (d.chimes),
                               f (d.hatEnding),
                               f (d.early),
                               f (d.openHatIntro),
                               i ((int) d.fillType),
                               f (d.modulation),
                               i ((int) d.stopMode),
                               i ((int) d.hihatFoot),
                               i (d.noGroove ? 1 : 0),
                               f (d.styleDrummerBalance),
                               i ((int) d.powerProfile),
                               i ((int) d.repetitionLengthBeats),
                               i ((int) d.repetitionFillType),
                               f (d.hatFocus),
                               f (d.openHatOpening),
                               i ((int) d.endCymbal) })
        o += (o.empty() ? "" : ",") + field;
    return o;
}

std::optional<FillDials> decodeFillDials (const std::string& s)
{
    if (s.empty()) return std::nullopt;
    const auto v = split (s, ',');
    if (v.size() < 30) return std::nullopt;         // malformed -> no override
    auto fF = [&v] (std::size_t i, float def) {
        return i < v.size() ? parseNumber (v[i]).value_or (def) : def;
    };
    auto fI = [&v] (std::size_t i, int def) {
        return i < v.size() ? parseInt (v[i]).value_or (def) : def;
    };
    FillDials d;
    d.densityScale = fF (0, 1.0f);
    d.tomFocus = fF (1, 0.0f);
    d.snareFocus = fF (2, 0.0f);
    d.ghosts = fF (3, 0.0f);
    d.stEmph = fF (4, 0.0f);
    d.shuffle = fF (5, 0.0f);
    d.uniformity = fF (6, 0.0f);
    d.snareCrash = fF (7, 0.0f);
    d.tomRange = fF (8, 1.0f);
    d.tomDirection = static_cast<TomDirection> (std::clamp (fI (9, 0), 0, 2));
    d.stop = fF (10, 0.0f);
    d.lengthBeats = static_cast<std::uint8_t> (std::clamp (fI (11, 0), 0, 64));
    d.lengthVary = fF (12, 0.0f);
    d.simplify = fF (13, 0.0f);
    d.doubleStrokes = fF (14, 0.0f);
    d.kickSingles = fF (15, 0.0f);
    d.kickDoubles = fF (16, 0.0f);
    d.kickCymbal = fF (17, 0.0f);
    d.startCrash = fF (18, 0.0f);
    d.endCrash = fF (19, 1.0f);
    d.chimes = fF (20, 0.0f);
    d.hatEnding = fF (21, 0.0f);
    d.early = fF (22, 0.0f);
    d.openHatIntro = fF (23, 0.0f);
    d.fillType = static_cast<FillType> (std::clamp (fI (24, 0), 0, 5));
    d.modulation = fF (25, 0.0f);
    d.stopMode = static_cast<StopMode> (std::clamp (fI (26, 0), 0, 3));
    d.hihatFoot = static_cast<HihatFoot> (std::clamp (fI (27, 0), 0, 3));
    d.noGroove = fI (28, 0) != 0;
    d.styleDrummerBalance = fF (29, 0.5f);
    // Field 30 (power mode) came later: older projects have 30 fields.
    if (v.size() > 30) d.powerProfile = static_cast<FillPowerProfile> (std::clamp (fI (30, 0), 0, 5));
    // Fields 31..35 (the repetition fill's length and type, hat focus and opening, end cymbal) came
    // later: an older project's repetition fill takes the transition's length, a groove fill.
    d.repetitionLengthBeats = static_cast<std::uint8_t> (std::clamp (fI (31, d.lengthBeats), 0, 64));
    d.repetitionFillType = static_cast<FillType> (std::clamp (fI (32, (int) FillType::Groove), 0, 5));
    d.hatFocus = fF (33, 0.0f);
    d.openHatOpening = fF (34, 0.0f);
    d.endCymbal = static_cast<EndCymbal> (std::clamp (fI (35, 0), 0, 4));
    return d;
}

// Encode a PartPocket as a ','-joined field (5 values). Empty = no override.
std::string encodePocket (const PartPocket& p)
{
    return formatNumber (p.pocketMs) + ',' + formatNumber (p.timingVary) + ',' + formatNumber (p.powerVary) + ','
        + std::to_string ((int) p.shuffle) + ',' + formatNumber (p.shuffleDepth);
}

std::optional<PartPocket> decodePocket (const std::string& s)
{
    if (s.empty()) return std::nullopt;
    const auto v = split (s, ',');
    if (v.size() < 3) return std::nullopt;
    auto fF = [&v] (std::size_t i, float def) {
        return i < v.size() ? parseNumber (v[i]).value_or (def) : def;
    };
    auto fI = [&v] (std::size_t i, int def) {
        return i < v.size() ? parseInt (v[i]).value_or (def) : def;
    };
    PartPocket p;
    p.pocketMs = fF (0, 0.0f);
    p.timingVary = fF (1, 0.0f);
    p.powerVary = fF (2, 0.0f);
    if (v.size() >= 5)
    {
        p.shuffle = (std::uint8_t) std::clamp (fI (3, kShuffleFromStyle), 0, (int) kShuffleFromStyle);
        p.shuffleDepth = std::clamp (fF (4, 0.0f), 0.0f, 1.0f);
    }
    return p;
}

// Encode a per-part GhostLayer override (2 values). Empty = no override.
// Decoded by decodeGhostLayer; order must stay in sync.
std::string encodeGhostLayer (const GhostLayerElement& g)
{ return formatNumber (g.density) + ',' + formatNumber (g.syncopation); }

std::optional<GhostLayerElement> decodeGhostLayer (const std::string& s)
{
    if (s.empty()) return std::nullopt;
    const auto v = split (s, ',');
    if (v.size() < 2) return std::nullopt;
    auto fF = [&v] (std::size_t i, float def) {
        return i < v.size() ? parseNumber (v[i]).value_or (def) : def;
    };
    GhostLayerElement g;
    g.density = fF (0, 0.0f);
    g.syncopation = fF (1, 0.0f);
    return g;
}

// Per-part Tom pattern override: only roll,amount are per-part (the melodic
// pattern stays a drummer trait, so it is NOT serialized here).
std::string encodeTomPattern (const TomPatternElement& t)
{ return formatNumber (t.roll) + ',' + formatNumber (t.amount); }

std::optional<TomPatternElement> decodeTomPattern (const std::string& s)
{
    if (s.empty()) return std::nullopt;
    const auto v = split (s, ',');
    if (v.size() < 2) return std::nullopt;
    auto fF = [&v] (std::size_t i, float def) {
        return i < v.size() ? parseNumber (v[i]).value_or (def) : def;
    };
    TomPatternElement t;
    t.roll = fF (0, 0.0f);
    t.amount = fF (1, 0.0f);
    return t;
}
} // namespace

std::string serializeStructure (const SongStructure& s)
{
    std::string out;
    bool first = true;
    for (const auto& p : s.parts())
    {
        if (! first) out += ';';
        first = false;
        out += std::string (toString (p.kind));
        out += ':' + std::to_string (p.bars);
        out += ':' + std::to_string (p.reps);
        out += ':' + p.styleOverride;
        out += ':' + p.personaOverride;
        out += ':' + std::to_string (p.linkedTo);
        out += ':' + p.colorOverride;
        out += ':' + std::to_string (p.triggerNote);
        out += ':' + std::to_string ((int) p.repetitionFill);
        out += ':' + std::to_string ((int) p.transitionFill);
        out += ':' + (p.fillOverride ? encodeFillDials (*p.fillOverride) : std::string{});
        out += ':' + (p.pocketOverride ? encodePocket (*p.pocketOverride) : std::string{});
        out += ':' + (p.ghostLayerOverride ? encodeGhostLayer (*p.ghostLayerOverride) : std::string{});
        out += ':' + (p.tomPatternOverride ? encodeTomPattern (*p.tomPatternOverride) : std::string{});
        auto optf = [] (const std::optional<float>& o) {
            return o ? formatNumber (*o) : std::string{};
        };
        out += ':' + optf (p.zoneHat);
        out += ':' + optf (p.flamAmount);
        out += ':' + optf (p.crossStickThr);
        out += ':' + optf (p.rimshotThr);
        out += ':' + optf (p.accents);
        // Intro override: "countIn,body,roll" as small integers, empty = none.
        out += ':'
            + (p.introOverride ? std::to_string ((int) p.introOverride->countIn) + ','
                       + std::to_string ((int) p.introOverride->body) + ','
                       + std::to_string ((int) p.introOverride->pickup)
                               : std::string{});
        out += ':' + std::to_string (p.uid); // the seed identity (SongStructure::seedKey)
        out += std::string (":") + (p.locked ? "1" : "0");
        out += ':' + encodeFrozen (p.frozen);
        out += std::string (":") + (p.secondKickSnare ? "1" : "0");
        out += std::string (":") + (p.halfTime ? "1" : "0");
        out += ':' + optf (p.powerOffset);
        out += ':' + p.stylePattern; // a style's names never hold ':' ';' ',' '=' (loadStyle)
        std::string opts;
        for (const auto& [name, amount] : p.styleOptions)
            opts += (opts.empty() ? "" : ",") + name + '=' + formatNumber (amount);
        out += ':' + opts;
        out += ':' + p.moodOverride; // an id holds none of ':' ';' (short ids), kNoMood is "-"
        out += std::string (":") + (p.sectionMood ? "1" : "0");
        out += ':' + (p.phrase.first ? std::to_string (p.phrase.first) + '/' + std::to_string (p.phrase.second) : "");
        out += std::string (":")
            + (p.phraseLimbs == PhraseLimbs::Feet        ? "f"
                   : p.phraseLimbs == PhraseLimbs::Hands ? "h"
                                                         : "");
        out += std::string (":") + (p.sameNotes ? "1" : "0");
        std::string takes;
        for (const auto& k : p.takes)
            takes += (takes.empty() ? "" : ",") + std::to_string (k.take) + '@' + std::to_string (k.made);
        out += ':' + std::to_string (p.take) + ':' + takes;
        out += ':' + optf (p.powerOffsetEnd);
        out += ':' + p.percussionStyleOverride; // an id holds none of ':' ';'
        // The percussion layer: plays, percussionist, mood, power, power at the end, pocket, fill, accents.
        const auto& pc = p.percussion;
        out += std::string (":") + (pc.plays ? "1" : "0");
        out += ':' + pc.personaOverride + ':' + pc.moodOverride;
        out += ':' + formatNumber (pc.powerOffset) + ':' + optf (pc.powerOffsetEnd);
        out += ':' + (pc.pocketOverride ? encodePocket (*pc.pocketOverride) : std::string{});
        out += ':' + (pc.fillOverride ? encodeFillDials (*pc.fillOverride) : std::string{});
        out += ':' + optf (pc.accents);
        out += ':' + optf (p.simplify) + ':' + optf (pc.simplify);
        out += ':' + (p.outroOverride ? std::to_string ((int) p.outroOverride->ending) : std::string{});
        out += ':' + (p.outroOverride ? std::to_string ((int) p.outroOverride->bars) : std::string{});
    }
    return out;
}

SongStructure percussionView (const SongStructure& s, bool powerLinked, const std::string& soundlessId)
{
    std::vector<Part> parts = s.parts();
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        Part& p = parts[i];
        const PartPercussion pc = p.percussion;
        p.personaOverride = s.parts()[s.groupHead (i)].percussion.plays ? pc.personaOverride : soundlessId;
        p.moodOverride = pc.moodOverride;
        p.pocketOverride = pc.pocketOverride;
        p.fillOverride = pc.fillOverride;
        p.accents = pc.accents;
        p.simplify = pc.simplify;
        if (! powerLinked)
        {
            p.powerOffset = pc.powerOffset;
            p.powerOffsetEnd = pc.powerOffsetEnd;
        }
        // The drummer's habits, intro and lock stay with the drums.
        p.introOverride.reset();
        p.outroOverride.reset();
        p.ghostLayerOverride.reset();
        p.tomPatternOverride.reset();
        p.zoneHat.reset();
        p.flamAmount.reset();
        p.crossStickThr.reset();
        p.rimshotThr.reset();
        p.secondKickSnare = false;
        p.locked = false;
        p.frozen.clear();
    }
    return SongStructure (std::move (parts));
}

SongStructure parseStructure (const std::string& text)
{
    std::vector<Part> parts;
    if (text.empty()) return SongStructure{};
    for (const auto& item : split (text, ';'))
    {
        if (item.empty()) continue;
        const auto f = split (item, ':');
        if (f.size() < 3) continue;                 // need at least kind:bars:reps
        const auto kind = sectionKindFromString (f[0]);
        if (! kind) continue;                        // skip an unknown kind
        Part p;
        p.kind = *kind;
        const auto bars = parseInt (f[1]), reps = parseInt (f[2]);
        if (! bars || ! reps) continue; // non-numeric bars/reps -> skip
        p.bars = static_cast<std::uint16_t> (std::clamp (*bars, 1, 64));
        p.reps = static_cast<std::uint16_t> (std::clamp (*reps, 1, 64));
        if (f.size() >= 4) p.styleOverride = f[3];
        if (f.size() >= 5) p.personaOverride = f[4];
        auto toInt = [] (const std::string& s, int def) {
            return parseInt (s).value_or (def);
        };
        if (f.size() >= 6) p.linkedTo = toInt (f[5], -1);
        if (f.size() >= 7) p.colorOverride = f[6];
        if (f.size() >= 8) p.triggerNote = toInt (f[7], -1);
        if (f.size() >= 9) p.repetitionFill = (std::uint8_t) std::clamp (toInt (f[8], 0), 0, 2);
        if (f.size() >= 10) p.transitionFill = (std::uint8_t) std::clamp (toInt (f[9], 0), 0, 2);
        if (f.size() >= 11) p.fillOverride = decodeFillDials (f[10]);
        if (f.size() >= 12) p.pocketOverride = decodePocket (f[11]);
        if (f.size() >= 13) p.ghostLayerOverride = decodeGhostLayer (f[12]);
        if (f.size() >= 14) p.tomPatternOverride = decodeTomPattern (f[13]);
        auto optAt = [&f] (std::size_t idx, std::optional<float>& dst) {
            if (f.size() > idx)
                if (const auto v = parseNumber (f[idx]); v) dst = v; // an unreadable value keeps the default
        };
        optAt (14, p.zoneHat);
        optAt (15, p.flamAmount);
        optAt (16, p.crossStickThr);
        optAt (17, p.rimshotThr);
        optAt (18, p.accents);
        if (f.size() > 19 && ! f[19].empty())
        {
            const auto v = split (f[19], ',');
            if (v.size() == 3)
            {
                IntroDials d;
                d.countIn = (CountIn) std::clamp (toInt (v[0], 1), 0, 2);
                d.body = (IntroBody) std::clamp (toInt (v[1], 0), 0, 1);
                d.pickup = (IntroPickup) std::clamp (toInt (v[2], 1), 0, (int) IntroPickup::OpenHat);
                p.introOverride = d;
            }
        }
        // A missing or bad uid stays 0: SongStructure assigns a fresh one.
        if (f.size() > 20) p.uid = (std::uint32_t) std::max (0, toInt (f[20], 0));
        if (f.size() > 22) p.frozen = decodeFrozen (f[22]);
        // A lock needs its notes: a part saved locked whose notes do not read back plays unlocked.
        p.locked = f.size() > 21 && f[21] == "1" && ! p.frozen.empty();
        if (! p.locked) p.frozen.clear();
        p.secondKickSnare = f.size() > 23 && f[23] == "1";
        p.halfTime = f.size() > 24 && f[24] == "1";
        std::optional<float> power;
        optAt (25, power);
        p.powerOffset = std::clamp (power.value_or (0.0f), -0.5f, 0.5f); // a hand-edited file stays in range
        if (f.size() > 26) p.stylePattern = f[26];
        if (f.size() > 27 && ! f[27].empty())
            for (const auto& kv : split (f[27], ','))
            {
                const auto eq = kv.find ('=');
                const auto amount = eq == std::string::npos ? std::nullopt : parseNumber (kv.substr (eq + 1));
                if (amount && eq > 0) p.styleOptions.emplace_back (kv.substr (0, eq), std::clamp (*amount, 0.0f, 1.0f));
            }
        if (f.size() > 28) p.moodOverride = f[28];
        p.sectionMood = ! (f.size() > 29 && f[29] == "0");
        if (f.size() > 30 && ! f[30].empty())
            if (const auto sl = f[30].find ('/'); sl != std::string::npos)
            {
                const auto n = parseNumber (f[30].substr (0, sl)), d = parseNumber (f[30].substr (sl + 1));
                // A meter a bar can be: 1..32 over 2, 4, 8 or 16; anything else plays without one.
                if (n && d && *n >= 1 && *n <= 32 && (*d == 2 || *d == 4 || *d == 8 || *d == 16))
                    p.phrase = { (std::uint8_t) *n, (std::uint8_t) *d };
            }
        if (f.size() > 31)
            p.phraseLimbs = f[31] == "f" ? PhraseLimbs::Feet : f[31] == "h" ? PhraseLimbs::Hands : PhraseLimbs::All;
        p.sameNotes = f.size() > 32 && f[32] == "1";
        if (f.size() > 33)
            if (const auto t = parseCount (f[33]); t && *t <= 0xFFFFFFFFull) p.take = (std::uint32_t) *t;
        if (f.size() > 34)
            for (const auto& item : split (f[34], ','))
                if (const auto at = item.find ('@'); at != std::string::npos)
                {
                    const auto n = parseCount (item.substr (0, at)), when = parseCount (item.substr (at + 1));
                    if (n && when && *n <= 0xFFFFFFFFull && p.takes.size() < kMaxTakes)
                        p.takes.push_back ({ (std::uint32_t) *n, (std::int64_t) *when });
                }
        optAt (35, p.powerOffsetEnd);
        if (p.powerOffsetEnd) p.powerOffsetEnd = std::clamp (*p.powerOffsetEnd, -0.5f, 0.5f);
        if (f.size() > 36) p.percussionStyleOverride = f[36];
        auto& pc = p.percussion;
        pc.plays = ! (f.size() > 37 && f[37] == "0");
        if (f.size() > 38) pc.personaOverride = f[38];
        if (f.size() > 39) pc.moodOverride = f[39];
        std::optional<float> percPower;
        optAt (40, percPower);
        pc.powerOffset = std::clamp (percPower.value_or (0.0f), -0.5f, 0.5f);
        optAt (41, pc.powerOffsetEnd);
        if (pc.powerOffsetEnd) pc.powerOffsetEnd = std::clamp (*pc.powerOffsetEnd, -0.5f, 0.5f);
        if (f.size() > 42) pc.pocketOverride = decodePocket (f[42]);
        if (f.size() > 43) pc.fillOverride = decodeFillDials (f[43]);
        optAt (44, pc.accents);
        optAt (45, p.simplify);
        optAt (46, pc.simplify);
        for (auto* v : { &p.simplify, &pc.simplify })
            if (*v) *v = std::clamp (**v, 0.0f, 1.0f);
        if (f.size() > 47 && ! f[47].empty())
            p.outroOverride =
                OutroDials{ (Ending) std::clamp (toInt (f[47], 1), 0, (int) Ending::Fade),
                            (std::uint8_t) std::clamp (f.size() > 48 ? toInt (f[48], 1) : 1, 1, (int) kMaxEndingBars) };
        parts.push_back (std::move (p));
    }
    return SongStructure (std::move (parts));
}

KindDefaults kindDefaults (SectionKind kind) noexcept
{
    switch (kind)
    {
        case SectionKind::Interlude:  return { 4, true, -0.10f };
        case SectionKind::Breakdown:  return { 4, false, -0.15f };
        case SectionKind::Transition: return { 2, false, 0.0f };
        case SectionKind::StopTime:   return { 1, false, 0.0f };
        default:                      return {};
    }
}

std::vector<Take> takesOf (const Part& p) { return p.takes.empty() ? std::vector<Take>{ { p.take, 0 } } : p.takes; }

void newTake (Part& p, std::int64_t now)
{
    const auto was = p.take;
    p.takes = takesOf (p);
    std::uint32_t next = p.take;
    for (const auto& k : p.takes) next = std::max (next, k.take);
    p.take = next + 1;
    p.takes.push_back ({ p.take, now });
    // Past the limit the oldest goes, unless it is the one that was playing (then the next oldest).
    if (p.takes.size() > kMaxTakes) p.takes.erase (p.takes.begin() + (p.takes.front().take == was ? 1 : 0));
}

void chooseTake (Part& p, std::uint32_t take) noexcept
{
    for (const auto& k : takesOf (p))
        if (k.take == take) p.take = take;
}

void retypePart (Part& p, SectionKind kind) noexcept
{
    const auto from = kindDefaults (p.kind), to = kindDefaults (kind);
    if (p.bars == from.bars) p.bars = to.bars;
    if (p.halfTime == from.halfTime) p.halfTime = to.halfTime;
    if (p.powerOffset == from.powerOffset) p.powerOffset = to.powerOffset;
    p.kind = kind;
}

namespace
{
// Apply a per-part override of element type T onto a persona: find the first T
// in the personality, run `mutate` on it (and enable it); if none exists, build
// one with `make` and append it. This is the one shape every per-part habit
// override shares (replace-or-add), so each habit is one call, not a copy of
// the find-loop.
template <typename T, typename Mutate> void mergeOrAdd (PersonaDef& persona, Mutate mutate)
{
    for (auto& el : persona.personality)
        if (auto* existing = std::get_if<T> (&el.element))
        {
            mutate (*existing);
            el.enabled = true;
            return;
        }
    T fresh{};
    mutate (fresh);
    Element e;
    e.element = fresh;
    e.enabled = true;
    e.frozen = false;
    persona.personality.push_back (std::move (e));
}
} // namespace

PersonaDef withPersonaOverrides (PersonaDef persona, const SongStructure& s, std::size_t i)
{
    if (auto sg = s.resolveGhostLayerOverride (i))
        // Replace the drummer's GhostLayer wholesale (both fields are per-part).
        mergeOrAdd<GhostLayerElement> (persona, [&] (GhostLayerElement& g) { g = *sg; });
    if (auto tg = s.resolveTomPatternOverride (i))
        // Only roll/amount are per-part: keep the drummer's melodic pattern.
        mergeOrAdd<TomPatternElement> (persona, [&] (TomPatternElement& t) {
            t.roll = tg->roll;
            t.amount = tg->amount;
        });
    if (auto z = s.resolveZoneHat (i); z && *z != 0.0f)
    {
        // "Zone" = a Bias on the hi-hat built from one slider. Mask over a
        // 16-cell reference bar: z<0 pulls the hats to the FRONT (drop the last
        // |z| of the bar), z>0 to the BACK (drop the first z of the bar). The
        // compose filter treats a missing trailing cell as allowed, so odd
        // meters just keep anything past cell 16 (fine for a local tweak).
        constexpr int cells = 16;
        const float v = std::clamp (*z, -1.0f, 1.0f);
        BiasElement b;
        b.piece = Piece::ClosedHat;
        b.allowedTicks.assign (cells, true);
        if (v < 0.0f)
        {
            const int drop = (int) (-v * cells);
            for (int c = cells - drop; c < cells; ++c) b.allowedTicks[(std::size_t) c] = false;
        }
        else
        {
            const int drop = (int) (v * cells);
            for (int c = 0; c < drop; ++c) b.allowedTicks[(std::size_t) c] = false;
        }
        // A Bias is per-piece; the hi-hat Zone always ADDS its own (it does not
        // mutate a drummer Bias that may target another piece), so push directly.
        Element e;
        e.element = b;
        e.enabled = true;
        e.frozen = false;
        persona.personality.push_back (std::move (e));
    }
    // Single-field habits: mutate the drummer's element (keeping its other
    // fields -- Flam minVel, Rimshot routeTo) or add a bare one.
    if (auto a = s.resolveFlamAmount (i)) mergeOrAdd<FlamElement> (persona, [&] (FlamElement& f) { f.amount = *a; });
    if (auto t = s.resolveCrossStickThr (i))
        mergeOrAdd<AutoCrossStickElement> (persona, [&] (AutoCrossStickElement& c) { c.threshold = *t; });
    if (auto t = s.resolveRimshotThr (i))
        mergeOrAdd<AutoRimshotElement> (persona, [&] (AutoRimshotElement& r) {
            r.threshold = *t;
            if (r.routeTo == Piece{}) r.routeTo = Piece::SnareRimshot;
        });
    return persona;
}

PersonaDef withPartMoods (PersonaDef persona, const SongStructure& s, std::size_t i, const std::string& songMood)
{
    const Part* part = s.at (i);
    if (part == nullptr) return persona;
    const std::string own = s.resolveMood (i);
    const std::string mood = own == kNoMood ? std::string() : own.empty() ? songMood : own;
    return applyMoods (std::move (persona), mood,
                       s.resolveSectionMood (i) ? std::optional<SectionKind> (part->kind) : std::nullopt);
}

void scaleAccents (PersonaDef& persona, float factor) noexcept
{
    const float f = std::max (0.0f, factor);
    if (f == 1.0f) return;
    for (auto& el : persona.personality)
        if (auto* a = std::get_if<AccentElement> (&el.element))
            for (float* d : { &a->cymbals, &a->openHats, &a->extraKicks, &a->trailingToms, &a->rideBell, &a->doubleKick,
                              &a->layers, &a->hatChatter })
                *d = std::clamp (*d * f, 0.0f, 1.0f);
}

} // namespace dp
