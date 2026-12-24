// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/io.hpp"
#include "dp_model/num.hpp"
#include "dp_model/kit_edit.hpp"
#include "dp_model/tree.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <iterator>
#include <sstream>
#include <variant>

namespace dp
{
namespace
{
LoadError missing (const std::string& field) { return { LoadError::Kind::MissingField, "missing field: " + field }; }

// Parse an unsigned integer in [0, max] from a string; nullopt on failure.
std::optional<std::uint32_t> parseUint (const std::string& s, std::uint32_t max)
{
    std::uint32_t v{};
    const char* begin = s.data();
    const char* end = s.data() + s.size();
    auto [p, ec] = std::from_chars (begin, end, v);
    if (ec != std::errc{} || p != end || v > max) return std::nullopt;
    return v;
}

// Common schemaVersion check: required, must be <= current.
std::optional<LoadError> checkVersion (const Tree& t)
{
    auto sv = t.get ("schemaVersion");
    if (! sv) return missing ("schemaVersion");
    auto v = parseUint (*sv, 1'000'000);
    if (! v) return LoadError{ LoadError::Kind::BadValue, "schemaVersion not a number" };
    if (*v > kCurrentSchemaVersion)
        return LoadError{ LoadError::Kind::FutureVersion,
                          "schemaVersion " + std::to_string (*v) + " newer than supported "
                              + std::to_string (kCurrentSchemaVersion) };
    return std::nullopt;
}
// Parse a float; nullopt on failure (dp::parseNumber: locale-free, no exception).
std::optional<float> parseFloat (const std::string& s) { return parseNumber (s); }

// Parse a comma-separated float list (lane weights). Empty string -> empty vec.
std::optional<std::vector<float>> parseFloatCsv (const std::string& s)
{
    std::vector<float> out;
    std::size_t i = 0;
    while (i < s.size())
    {
        std::size_t j = s.find (',', i);
        if (j == std::string::npos) j = s.size();
        auto tok = s.substr (i, j - i);
        // trim spaces
        while (! tok.empty() && std::isspace ((unsigned char) tok.front())) tok.erase (tok.begin());
        while (! tok.empty() && std::isspace ((unsigned char) tok.back())) tok.pop_back();
        if (! tok.empty())
        {
            auto v = parseFloat (tok);
            if (! v) return std::nullopt;
            out.push_back (*v);
        }
        i = j + 1;
    }
    return out;
}

// Parse "num" and "den" attributes into a TimeSig; nullopt if absent/invalid.
std::optional<TimeSig> parseTimeSig (const Tree& t, const char* numKey, const char* denKey)
{
    auto n = t.get (numKey);
    auto d = t.get (denKey);
    if (! n || ! d) return std::nullopt;
    auto nv = parseUint (*n, 255);
    auto dv = parseUint (*d, 64);
    // A denominator is a note value (TimeSignature::make): 1, 2, 4 ... 64, never 6.
    if (! nv || ! dv || *nv == 0 || *dv == 0 || (*dv & (*dv - 1)) != 0) return std::nullopt;
    return TimeSig{ static_cast<std::uint8_t> (*nv), static_cast<std::uint8_t> (*dv) };
}
/**
 * A <Lane> (a style's, or a percussionist's): its piece, limb, weights, velocities and variants.
 * @param c the element.
 * @return the lane, or why it is refused.
 */
std::variant<Lane, LoadError> readLane (const Tree& c)
{
    Lane lane;
    auto ps = c.get ("piece");
    auto ls = c.get ("limb");
    if (! ps || ! ls) return missing ("Lane.piece/limb");
    auto piece = pieceFromString (*ps);
    auto limb = limbFromString (*ls);
    if (! piece) return LoadError{ LoadError::Kind::BadEnum, "unknown Piece: " + *ps };
    if (! limb) return LoadError{ LoadError::Kind::BadEnum, "unknown Limb: " + *ls };
    lane.piece = *piece;
    lane.limb = *limb;
    auto w = c.get ("weights");
    auto weights = w ? parseFloatCsv (*w) : std::optional<std::vector<float>> (std::vector<float>{});
    if (! weights) return LoadError{ LoadError::Kind::BadValue, "Lane.weights" };
    lane.weights = std::move (*weights);
    if (auto eu = c.get ("euclid"))
    {
        // k strokes over n steps, evenly (step i strikes when i*k mod n < k), turned `turn` steps.
        const auto v = parseFloatCsv (*eu);
        const auto whole = [] (float f, int hi) {
            return f == std::floor (f) && f >= 0.0f && f <= (float) hi;
        };
        if (! v || v->size() < 2 || v->size() > 3 || ! whole ((*v)[0], 64) || ! whole ((*v)[1], 64) || (*v)[1] < 1.0f
            || (*v)[0] > (*v)[1] || (v->size() == 3 && ! whole ((*v)[2], 63)))
            return LoadError{ LoadError::Kind::BadValue, "Lane.euclid: k,n[,turn] with 0 <= k <= n <= 64" };
        lane.euclid = { (std::uint8_t) (*v)[0], (std::uint8_t) (*v)[1],
                        (std::uint8_t) (v->size() == 3 ? (*v)[2] : 0.0f) };
        const int k = lane.euclid.strokes, n = lane.euclid.steps;
        lane.weights.assign ((std::size_t) n, 0.0f);
        for (int i = 0; i < n; ++i)
            if (((i + lane.euclid.turn) % n) * k % n < k) lane.weights[(std::size_t) i] = 1.0f;
    }
    auto vmin = c.get ("velMin");
    auto vmax = c.get ("velMax");
    auto a = vmin ? parseUint (*vmin, 127) : std::nullopt;
    auto b = vmax ? parseUint (*vmax, 127) : std::nullopt;
    if (! a || ! b) return LoadError{ LoadError::Kind::BadValue, "Lane.velocity" };
    lane.velocity = { static_cast<std::uint8_t> (*a), static_cast<std::uint8_t> (*b) };
    if (auto vs = c.get ("velJitter")) lane.velJitter = parseFloat (*vs).value_or (0.0f);
    if (auto vp = c.get ("velProfile")) lane.velProfile = parseFloatCsv (*vp).value_or (std::vector<float>{});
    if (auto fo = c.get ("follow"))
    {
        static const std::pair<const char*, Lane::Follow> kinds[] = {
            { "kick", Lane::Follow::Kick },       { "snare", Lane::Follow::Snare },   { "hat", Lane::Follow::Hat },
            { "offbeat", Lane::Follow::Offbeat }, { "accent", Lane::Follow::Accent }, { "rest", Lane::Follow::Rest },
            { "lane", Lane::Follow::Lane }
        };
        const auto it =
            std::find_if (std::begin (kinds), std::end (kinds), [&] (const auto& k) { return *fo == k.first; });
        if (it == std::end (kinds)) return LoadError{ LoadError::Kind::BadEnum, "Lane.follow: " + *fo };
        lane.follow = it->second;
        if (lane.follow == Lane::Follow::Lane)
        {
            const auto target = pieceFromString (c.get ("lane").value_or (""));
            if (! target) return LoadError{ LoadError::Kind::BadValue, "Lane follow=\"lane\" needs lane=\"<Piece>\"" };
            lane.followPiece = *target;
            if (auto mv = c.get ("minVel"))
            {
                const auto v = parseUint (*mv, 127);
                if (! v) return LoadError{ LoadError::Kind::BadValue, "Lane.minVel" };
                lane.followMinVel = static_cast<std::uint8_t> (*v);
            }
        }
    }
    if (auto am = c.get ("amount"))
    {
        const auto v = parseFloat (*am);
        if (! v || *v < 0.0f || *v > 1.0f) return LoadError{ LoadError::Kind::BadValue, "Lane.amount" };
        lane.amount = *v;
    }
    for (const auto& vc : c.children) // <Variant name="Latin" weight="3" weights="..."/>
    {
        if (vc.type != "Variant") continue;
        Lane::Variant v;
        if (auto n = vc.get ("name")) v.name = *n;
        if (auto wt = vc.get ("weight")) v.weight = parseFloat (*wt).value_or (1.0f);
        auto vw = vc.get ("weights");
        auto vweights = vw ? parseFloatCsv (*vw) : std::nullopt;
        if (! vweights) return LoadError{ LoadError::Kind::BadValue, "Variant.weights" };
        v.weights = std::move (*vweights);
        lane.variants.push_back (std::move (v));
    }
    return lane;
}

/**
 * Write a lane as readLane reads it.
 * @param x the stream.
 * @param lane the lane.
 * @param indent the line indent.
 */
void writeLane (std::ostringstream& x, const Lane& lane, const char* indent)
{
    const auto f2s = [] (float v) {
        return formatNumber (v);
    };
    x << indent << "<Lane piece=\"" << toString (lane.piece) << "\" limb=\"" << toString (lane.limb) << "\" velMin=\""
      << (int) lane.velocity.first << "\" velMax=\"" << (int) lane.velocity.second << "\"";
    if (lane.euclid.steps > 0) // the rule, not the steps it makes
    {
        x << " euclid=\"" << (int) lane.euclid.strokes << ',' << (int) lane.euclid.steps;
        if (lane.euclid.turn > 0) x << ',' << (int) lane.euclid.turn;
        x << "\"";
    }
    else
    {
        x << " weights=\"";
        for (std::size_t i = 0; i < lane.weights.size(); ++i)
        {
            if (i) x << ',';
            x << f2s (lane.weights[i]);
        }
        x << "\"";
    }
    if (lane.velJitter > 0.0f) x << " velJitter=\"" << f2s (lane.velJitter) << "\"";
    if (! lane.velProfile.empty())
    {
        x << " velProfile=\"";
        for (std::size_t i = 0; i < lane.velProfile.size(); ++i)
        {
            if (i) x << ',';
            x << f2s (lane.velProfile[i]);
        }
        x << "\"";
    }
    if (lane.follow != Lane::Follow::None)
    {
        const char* names[] = { "", "kick", "snare", "hat", "offbeat", "accent", "rest", "lane" };
        x << " follow=\"" << names[static_cast<int> (lane.follow)] << "\"";
        if (lane.follow == Lane::Follow::Lane)
        {
            x << " lane=\"" << toString (lane.followPiece) << "\"";
            if (lane.followMinVel > 0) x << " minVel=\"" << (int) lane.followMinVel << "\"";
        }
    }
    if (lane.amount != 1.0f) x << " amount=\"" << f2s (lane.amount) << "\"";
    if (lane.variants.empty()) { x << "/>\n"; }
    else
    {
        x << ">\n";
        for (const auto& v : lane.variants)
        {
            x << indent << "  <Variant name=\"" << escape (v.name) << "\" weight=\"" << f2s (v.weight)
              << "\" weights=\"";
            for (std::size_t i = 0; i < v.weights.size(); ++i)
            {
                if (i) x << ',';
                x << f2s (v.weights[i]);
            }
            x << "\"/>\n";
        }
        x << indent << "</Lane>\n";
    }
}

} // namespace

LoadResult<StyleDef> loadStyle (const Tree& t)
{
    if (t.type != "StyleDef")
        return LoadError{ LoadError::Kind::BadStructure, "expected <StyleDef>, got <" + t.type + ">" };
    if (auto e = checkVersion (t)) return *e;

    StyleDef s;
    s.schemaVersion = kCurrentSchemaVersion;
    auto id = t.get ("id");
    if (! id) return missing ("id");
    s.id = *id;
    auto dn = t.get ("displayName");
    if (! dn) return missing ("displayName");
    s.displayName = *dn;
    auto fam = t.get ("family");
    if (! fam) return missing ("family");
    s.family = *fam;

    auto ts = parseTimeSig (t, "tsNum", "tsDen");
    if (! ts) return LoadError{ LoadError::Kind::BadValue, "invalid timeSignature" };
    s.timeSignature = *ts;

    if (auto sub = t.get ("subdivision"))
    {
        auto v = parseUint (*sub, 65535);
        if (! v) return LoadError{ LoadError::Kind::BadValue, "subdivision" };
        s.subdivision = static_cast<std::uint16_t> (*v);
    }
    if (auto sw = t.get ("swing"))
    {
        auto v = parseFloat (*sw);
        if (! v || *v < 0.0f || *v > 1.0f) return LoadError{ LoadError::Kind::BadValue, "swing" };
        s.swing = *v;
    }
    if (auto sn = t.get ("swingNote"))
    {
        if (*sn != "8" && *sn != "16") return LoadError{ LoadError::Kind::BadValue, "swingNote" };
        s.swingNote = static_cast<std::uint8_t> (*sn == "8" ? 8 : 16);
    }
    if (auto sk = t.get ("sticks"))
    {
        const auto a = articulationFromString (*sk);
        if (! a || ! isStickArticulation (*a)) return LoadError{ LoadError::Kind::BadEnum, "sticks: " + *sk };
        s.sticks = *a;
    }

    for (const auto& c : t.children)
    {
        if (c.type == "SupportedTimeSig")
        {
            auto sts = parseTimeSig (c, "num", "den");
            if (! sts) return LoadError{ LoadError::Kind::BadValue, "SupportedTimeSig" };
            s.supportedTimeSignatures.push_back (*sts);
        }
        else if (c.type == "BeatGrouping")
        {
            std::vector<std::uint8_t> groups;
            for (const auto& g : c.children)
            {
                if (g.type != "G") continue;
                auto v = g.get ("v");
                auto gv = v ? parseUint (*v, 255) : std::nullopt;
                if (! gv) return LoadError{ LoadError::Kind::BadValue, "BeatGrouping.G" };
                groups.push_back (static_cast<std::uint8_t> (*gv));
            }
            s.beatGrouping = std::move (groups);
        }
        else if (c.type == "Lane")
        {
            auto lane = readLane (c);
            if (auto* err = std::get_if<LoadError> (&lane)) return *err;
            s.lanes.push_back (std::move (std::get<Lane> (lane)));
        }
        else if (c.type == "FillRules")
        {
            auto lb = c.get ("lengthBars");
            auto dens = c.get ("density");
            auto lbv = lb ? parseUint (*lb, 255) : std::nullopt;
            auto dv = dens ? parseFloat (*dens) : std::nullopt;
            if (! lbv || ! dv) return LoadError{ LoadError::Kind::BadValue, "FillRules" };
            s.fillRules.lengthBars = static_cast<std::uint8_t> (*lbv);
            s.fillRules.density = *dv;
            for (const auto& p : c.children)
            {
                if (p.type != "Piece") continue;
                auto nm = p.get ("name");
                auto piece = nm ? pieceFromString (*nm) : std::nullopt;
                if (! piece) return LoadError{ LoadError::Kind::BadEnum, "FillRules Piece" };
                s.fillRules.pieces.push_back (*piece);
            }
        }
        else if (c.type == "Reach")
        {
            for (const auto& p : c.children)
            {
                if (p.type != "Piece") continue;
                auto nm = p.get ("name");
                auto piece = nm ? pieceFromString (*nm) : std::nullopt;
                if (! piece) return LoadError{ LoadError::Kind::BadEnum, "Reach Piece" };
                if (std::find (s.reach.begin(), s.reach.end(), *piece) == s.reach.end()) s.reach.push_back (*piece);
            }
        }
        else if (c.type == "Avoid")
        {
            for (const auto& p : c.children)
            {
                if (p.type != "Piece") continue;
                auto nm = p.get ("name");
                auto piece = nm ? pieceFromString (*nm) : std::nullopt;
                if (! piece) return LoadError{ LoadError::Kind::BadEnum, "Avoid Piece" };
                if (std::find (s.avoid.begin(), s.avoid.end(), *piece) == s.avoid.end()) s.avoid.push_back (*piece);
            }
        }
        else if (c.type == "SuggestedPersona")
        {
            if (auto pid = c.get ("id")) s.suggestedPersonas.push_back (*pid);
        }
        else if (c.type == "Pattern")
        {
            StyleDef::Pattern p;
            auto nm = c.get ("name");
            if (! nm || nm->empty()) return missing ("Pattern.name");
            if (nm->find_first_of (":;,=") != std::string::npos) // a project keeps the name in a list
                return LoadError{ LoadError::Kind::BadValue, "Pattern.name: " + *nm };
            p.name = *nm;
            if (auto w = c.get ("weight"))
            {
                const auto v = parseFloat (*w);
                if (! v || *v < 0.0f) return LoadError{ LoadError::Kind::BadValue, "Pattern.weight" };
                p.weight = *v;
            }
            s.patterns.push_back (std::move (p));
        }
        else if (c.type == "Option")
        {
            StyleDef::Option o;
            auto nm = c.get ("name");
            auto from = c.get ("from");
            if (! nm || nm->empty() || ! from) return missing ("Option.name/from");
            if (nm->find_first_of (":;,=") != std::string::npos)
                return LoadError{ LoadError::Kind::BadValue, "Option.name: " + *nm };
            o.name = *nm;
            const auto fp = pieceFromString (*from);
            if (! fp) return LoadError{ LoadError::Kind::BadEnum, "Option.from: " + *from };
            o.from = *fp;
            if (auto to = c.get ("to"))
            {
                const auto tp = pieceFromString (*to);
                if (! tp) return LoadError{ LoadError::Kind::BadEnum, "Option.to: " + *to };
                o.to = tp;
            }
            if (auto cs = c.get ("cells"))
            {
                const auto v = parseFloatCsv (*cs);
                if (! v) return LoadError{ LoadError::Kind::BadValue, "Option.cells" };
                for (const float f : *v)
                {
                    if (f < 0.0f || f > 65535.0f || f != std::floor (f))
                        return LoadError{ LoadError::Kind::BadValue, "Option.cells" };
                    o.cells.push_back ((std::uint16_t) f);
                }
            }
            s.options.push_back (std::move (o));
        }
    }
    // Lanes are written cell by cell for the style's own bar, so a declared
    // meter must have as many cells (num x subdivision / den): 4/4 lanes in
    // 7/8 would be cut, a 7/8 bar crammed into 4/4. Other meters play the
    // neutral fallback grid instead.
    const auto cells = [&s] (std::pair<std::uint8_t, std::uint8_t> m) {
        const unsigned long n = (unsigned long) m.first * s.subdivision;
        return m.second != 0 && n % m.second == 0 ? (long) (n / m.second) : -1L;
    };
    for (const auto& m : s.supportedTimeSignatures)
        if (cells (m) != cells (s.timeSignature))
            return LoadError{ LoadError::Kind::BadValue,
                              "SupportedTimeSig " + std::to_string (m.first) + "/" + std::to_string (m.second)
                                  + ": the lanes are written for " + std::to_string (s.timeSignature.first) + "/"
                                  + std::to_string (s.timeSignature.second) };
    return s;
}

LoadResult<KitDef> loadKit (const Tree& t)
{
    if (t.type != "KitDef")
        return LoadError{ LoadError::Kind::BadStructure, "expected <KitDef>, got <" + t.type + ">" };
    if (auto e = checkVersion (t)) return *e;

    KitDef kit;
    kit.schemaVersion = kCurrentSchemaVersion;
    auto id = t.get ("id");
    if (! id) return missing ("id");
    kit.id = *id;
    auto dn = t.get ("displayName");
    if (! dn) return missing ("displayName");
    kit.displayName = *dn;

    kit.genre = t.get ("genre").value_or ("");
    kit.origin = { t.get ("catalogId").value_or (""), t.get ("author").value_or (""), t.get ("licence").value_or (""),
                   t.get ("source").value_or (""),    t.get ("sha256").value_or (""), t.get ("file").value_or (""),
                   t.get ("map").value_or ("") };

    // kind: optional, defaults to DrumPerc.
    if (auto k = t.get ("kind"))
    {
        auto kk = kitKindFromString (*k);
        if (! kk) return LoadError{ LoadError::Kind::BadEnum, "unknown KitKind: " + *k };
        kit.kind = *kk;
    }

    for (const auto& c : t.children)
    {
        if (c.type == "KitPiece")
        {
            auto ps = c.get ("piece");
            if (! ps) return missing ("KitPiece.piece");
            auto gs = c.get ("gmNote");
            if (! gs) return missing ("KitPiece.gmNote");
            auto piece = pieceFromString (*ps);
            if (! piece) return LoadError{ LoadError::Kind::BadEnum, "unknown Piece: " + *ps };
            auto note = parseUint (*gs, 127);
            if (! note) return LoadError{ LoadError::Kind::BadValue, "gmNote out of range: " + *gs };
            kit.pieces.push_back (KitPiece (*piece, static_cast<std::uint8_t> (*note), c.get ("label").value_or ("")));
            if (auto tu = c.get ("tune"))
            {
                const auto v = parseFloat (*tu);
                if (! v || ! std::isfinite (*v) || *v < 0.0f || *v > 1.0f)
                    return LoadError{ LoadError::Kind::BadValue, "KitPiece.tune (0 to 1): " + *tu };
                kit.pieces.back().tune = *v;
            }
            for (const auto& v : c.children)
                if (v.type == "Voice")
                {
                    auto patch = v.get ("patch");
                    if (! patch || patch->empty()) return missing ("Voice.patch");
                    kit.pieces.back().voicePatch = *patch;
                }
                else if (v.type == "Articulation")
                {
                    // A stroke with another stick: its note and, maybe, its sound.
                    auto& pad = kit.pieces.back();
                    const auto name = v.get ("name").value_or ("");
                    const auto art = articulationFromString (name);
                    if (! art || ! isStickArticulation (*art))
                        return LoadError{ LoadError::Kind::BadEnum, "not a Brush or Mallet Articulation: " + name };
                    auto ns = v.get ("note");
                    if (! ns) return missing ("Articulation.note");
                    auto n = parseUint (*ns, 127);
                    if (! n) return LoadError{ LoadError::Kind::BadValue, "Articulation note out of range: " + *ns };
                    for (const auto& a : pad.articulations)
                        if (a.articulation == *art)
                            return LoadError{ LoadError::Kind::BadValue, "an Articulation given twice: " + name };
                    pad.articulations.push_back (
                        { *art, static_cast<std::uint8_t> (*n), v.get ("patch").value_or ("") });
                }
        }
        else if (c.type == "PadRoute")
        {
            auto ps = c.get ("piece");
            if (! ps) return missing ("PadRoute.piece");
            auto ms = c.get ("mode");
            if (! ms) return missing ("PadRoute.mode");
            auto piece = pieceFromString (*ps);
            if (! piece) return LoadError{ LoadError::Kind::BadEnum, "unknown Piece: " + *ps };
            PadRoute route;
            route.piece = *piece;
            if (*ms == "Muted")
                route.mode = PadRouteMode::Muted;
            else if (*ms == "Redirect")
            {
                route.mode = PadRouteMode::Redirect;
                auto ts = c.get ("to");
                if (! ts) return missing ("PadRoute.to");
                auto to = pieceFromString (*ts);
                if (! to) return LoadError{ LoadError::Kind::BadEnum, "unknown Piece: " + *ts };
                route.to = *to;
            }
            else
                return LoadError{ LoadError::Kind::BadEnum, "unknown PadRoute mode: " + *ms };
            kit.routes.push_back (route);
        }
        else if (c.type == "ChokeGroup") // <ChokeGroup cutsItself="true" fadeMs="40"><Piece name=".."/>
        {
            KitChokeGroup group;
            if (auto self = c.get ("cutsItself"))
            {
                if (*self != "true" && *self != "false")
                    return LoadError{ LoadError::Kind::BadValue, "ChokeGroup.cutsItself is true or false: " + *self };
                group.cutsItself = *self == "true";
            }
            if (auto fade = c.get ("fadeMs"))
            {
                auto v = parseFloat (*fade);
                if (! v) return LoadError{ LoadError::Kind::BadValue, "ChokeGroup.fadeMs is not a number: " + *fade };
                group.fadeMs = *v;
            }
            for (const auto& pc : c.children)
            {
                if (pc.type != "Piece" && pc.type != "CutBy") continue;
                auto nm = pc.get ("name");
                if (! nm) return missing ("ChokeGroup." + pc.type + ".name");
                auto piece = pieceFromString (*nm);
                if (! piece) return LoadError{ LoadError::Kind::BadEnum, "unknown Piece: " + *nm };
                (pc.type == "Piece" ? group.pieces : group.cutBy).push_back (*piece);
            }
            kit.chokeGroups.push_back (std::move (group));
        }
    }
    sanitizeKit (kit); // a route that cannot work is dropped, not an error
    if (kit.hasSound() && kit.genre.empty()) return missing ("genre"); // a sound kit is filed under a genre
    return kit;
}

LoadResult<BridgeDef> loadBridge (const Tree& t)
{
    if (t.type != "BridgeDef")
        return LoadError{ LoadError::Kind::BadStructure, "expected <BridgeDef>, got <" + t.type + ">" };
    if (auto e = checkVersion (t)) return *e;

    BridgeDef b;
    b.schemaVersion = kCurrentSchemaVersion;
    auto id = t.get ("id");
    if (! id) return missing ("id");
    b.id = *id;
    auto dn = t.get ("displayName");
    if (! dn) return missing ("displayName");
    b.displayName = *dn;

    if (auto ch = t.get ("channel"))
    {
        auto v = parseUint (*ch, 16);
        if (! v || *v == 0) return LoadError{ LoadError::Kind::BadValue, "channel out of range (1-16): " + *ch };
        b.channel = static_cast<std::uint8_t> (*v);
    }

    // chokeStrategy: attribute "NoteOff" or "ChokeCc" (+ chokeCc attr).
    if (auto cs = t.get ("chokeStrategy"))
    {
        if (*cs == "NoteOff")
            b.chokeStrategy = { ChokeStrategy::Kind::NoteOff, 0 };
        else if (*cs == "ChokeCc")
        {
            auto cc = t.get ("chokeCc");
            auto v = cc ? parseUint (*cc, 127) : std::nullopt;
            if (! v) return LoadError{ LoadError::Kind::BadValue, "ChokeCc needs a valid chokeCc 0-127" };
            b.chokeStrategy = { ChokeStrategy::Kind::ChokeCc, static_cast<std::uint8_t> (*v) };
        }
        else
            return LoadError{ LoadError::Kind::BadEnum, "unknown ChokeStrategy: " + *cs };
    }

    if (auto h = t.get ("hihatUseCc")) b.hihatUseCc = (*h == "true" || *h == "1");
    if (auto hc = t.get ("hihatCc"))
    {
        auto v = parseUint (*hc, 127);
        if (! v) return LoadError{ LoadError::Kind::BadValue, "hihatCc out of range: " + *hc };
        b.hihatCc = static_cast<std::uint8_t> (*v);
    }

    for (const auto& c : t.children)
    {
        if (c.type == "Note") // <Note from="36" to="38"/>
        {
            auto f = c.get ("from");
            auto to = c.get ("to");
            if (! f || ! to) return missing ("Note.from/to");
            auto fv = parseUint (*f, 127);
            auto tv = parseUint (*to, 127);
            if (! fv || ! tv) return LoadError{ LoadError::Kind::BadValue, "Note from/to out of range" };
            // insert_or_assign, not operator[]: GCC 15 sees a false stringop-overflow in the
            // default-constructed node operator[] makes for this map of bytes.
            b.noteMap.insert_or_assign (static_cast<std::uint8_t> (*fv), static_cast<std::uint8_t> (*tv));
        }
        else if (c.type == "ChokeGroup")
        {
            std::vector<Piece> group;
            for (const auto& pc : c.children)
            {
                if (pc.type != "Piece") continue;
                auto nm = pc.get ("name");
                if (! nm) return missing ("ChokeGroup.Piece.name");
                auto piece = pieceFromString (*nm);
                if (! piece) return LoadError{ LoadError::Kind::BadEnum, "unknown Piece: " + *nm };
                group.push_back (*piece);
            }
            b.chokeGroups.push_back (std::move (group));
        }
        // articulationMap is handled with Style/Persona (not needed here).
    }
    return b;
}

namespace
{
// Parse one <Element kind="..."> into a PersonaElement variant. Returns nullopt
// via the error channel (LoadError) when the kind or a field is invalid.
std::variant<Element, LoadError> loadElement (const Tree& e)
{
    auto kind = e.get ("kind");
    if (! kind) return LoadError{ LoadError::Kind::MissingField, "Element.kind" };

    Element wrapper;
    if (auto en = e.get ("enabled")) wrapper.enabled = (*en == "true" || *en == "1");
    if (auto fr = e.get ("frozen")) wrapper.frozen = (*fr == "true" || *fr == "1");

    auto piece = [] (const std::optional<std::string>& s) {
        return s ? pieceFromString (*s) : std::nullopt;
    };
    auto fnum = [] (const std::optional<std::string>& s) {
        return s ? parseFloat (*s) : std::nullopt;
    };

    const std::string& k = *kind;
    if (k == "Feel")
    {
        FeelElement f;
        f.timingStdMs = fnum (e.get ("timingStdMs")).value_or (0.0f);
        f.powerVary = fnum (e.get ("powerVary")).value_or (0.0f);
        f.accentuation = std::clamp (fnum (e.get ("accentuation")).value_or (0.0f), 0.0f, 1.0f);
        if (const auto wf = e.get ("strengthFactors")) // "strong,medium,weak"
        {
            std::istringstream in (*wf);
            std::string item;
            std::size_t n = 0;
            while (std::getline (in, item, ','))
            {
                const auto v = fnum (item);
                if (n >= 3 || ! v || ! (*v >= 0.0f && *v <= 4.0f))
                    return LoadError{ LoadError::Kind::BadValue, "Feel.strengthFactors" };
                f.strengthFactors[n++] = *v;
            }
            if (n != 3) return LoadError{ LoadError::Kind::BadValue, "Feel.strengthFactors" };
        }
        for (const auto& p : e.children) // <Pocket piece="Snare" ms="-5.0"/>
        {
            if (p.type != "Pocket") continue;
            auto pc = piece (p.get ("piece"));
            auto ms = fnum (p.get ("ms"));
            if (! pc || ! ms) return LoadError{ LoadError::Kind::BadValue, "Feel.Pocket" };
            f.pocketMsPerPiece[*pc] = *ms;
        }
        wrapper.element = f;
    }
    else if (k == "LeadHand")
    {
        LeadHandElement p;
        p.threshold = fnum (e.get ("threshold")).value_or (0.0f);
        auto rt = piece (e.get ("routeTo"));
        if (! rt) return LoadError{ LoadError::Kind::BadEnum, "LeadHand.routeTo" };
        p.routeTo = *rt;
        if (const auto f = e.get ("foot"))
        {
            if (*f == "Off")
                p.foot = HihatFoot::Off;
            else if (*f == "Quarter")
                p.foot = HihatFoot::Quarter;
            else if (*f == "Eighth")
                p.foot = HihatFoot::Eighth;
            else if (*f == "Backbeat")
                p.foot = HihatFoot::Backbeat;
            else
                return LoadError{ LoadError::Kind::BadEnum, "LeadHand.foot" };
        }
        wrapper.element = p;
    }
    else if (k == "Reduction")
    {
        ReductionElement r;
        r.curve = fnum (e.get ("curve")).value_or (0.0f);
        wrapper.element = r;
    }
    else if (k == "GhostLayer")
    {
        GhostLayerElement s;
        s.density = fnum (e.get ("density")).value_or (0.0f);
        s.syncopation = fnum (e.get ("syncopation")).value_or (0.0f);
        s.toms = std::clamp (fnum (e.get ("toms")).value_or (0.0f), 0.0f, 1.0f);
        wrapper.element = s;
    }
    else if (k == "AutoCrossStick")
    {
        AutoCrossStickElement a;
        a.threshold = fnum (e.get ("threshold")).value_or (0.0f);
        wrapper.element = a;
    }
    else if (k == "AutoRimshot")
    {
        AutoRimshotElement a;
        a.threshold = fnum (e.get ("threshold")).value_or (0.0f);
        auto rt = piece (e.get ("routeTo"));
        if (! rt) return LoadError{ LoadError::Kind::BadEnum, "AutoRimshot.routeTo" };
        a.routeTo = *rt;
        wrapper.element = a;
    }
    else if (k == "Redirection")
    {
        RedirectionElement r;
        auto from = piece (e.get ("from"));
        auto to = piece (e.get ("to"));
        if (! from || ! to) return LoadError{ LoadError::Kind::BadEnum, "Redirection.from/to" };
        r.from = *from;
        r.to = *to;
        if (auto w = e.get ("whenPowerAbove"))
        {
            auto v = parseFloat (*w);
            if (v) r.whenPowerAbove = v;
        }
        wrapper.element = r;
    }
    else if (k == "Rudiment")
    {
        RudimentElement r;
        for (const auto& pr : e.children) // <Preferred name="SingleStrokeRoll"/>
        {
            if (pr.type != "Preferred") continue;
            auto nm = pr.get ("name");
            auto rk = nm ? rudimentKindFromString (*nm) : std::nullopt;
            if (! rk) return LoadError{ LoadError::Kind::BadEnum, "Rudiment.preferred" };
            r.preferred.push_back (*rk);
        }
        auto l0 = e.get ("limb0");
        auto l1 = e.get ("limb1");
        auto a = l0 ? limbFromString (*l0) : std::optional<Limb> (Limb::RightHand);
        auto b = l1 ? limbFromString (*l1) : std::optional<Limb> (Limb::LeftHand);
        if (! a || ! b) return LoadError{ LoadError::Kind::BadEnum, "Rudiment.limbs" };
        r.limbs = { *a, *b };
        wrapper.element = r;
    }
    else if (k == "TomPattern")
    {
        TomPatternElement t;
        auto pr = e.get ("priority");
        auto pv = pr ? parseUint (*pr, 255) : std::nullopt;
        t.priority = static_cast<std::uint8_t> (pv.value_or (0));
        t.roll = fnum (e.get ("roll")).value_or (0.0f);
        t.amount = fnum (e.get ("amount")).value_or (0.0f);
        for (const auto& step : e.children) // <Step tick="0" piece="HighTom"/>
        {
            if (step.type != "Step") continue;
            auto tk = step.get ("tick");
            auto tv = tk ? parseUint (*tk, 65535) : std::nullopt;
            auto pc = piece (step.get ("piece"));
            if (! tv || ! pc) return LoadError{ LoadError::Kind::BadValue, "TomPattern.Step" };
            t.pattern.emplace_back (static_cast<std::uint16_t> (*tv), *pc);
        }
        for (const auto& ap : e.children) // <AltPattern name="Descend"><Step.../></AltPattern>
        {
            if (ap.type != "AltPattern") continue;
            TomPatternElement::AltPattern alt;
            if (auto n = ap.get ("name")) alt.name = *n;
            for (const auto& step : ap.children)
            {
                if (step.type != "Step") continue;
                auto tk = step.get ("tick");
                auto tv = tk ? parseUint (*tk, 65535) : std::nullopt;
                auto pc = piece (step.get ("piece"));
                if (! tv || ! pc) return LoadError{ LoadError::Kind::BadValue, "TomPattern.AltPattern.Step" };
                alt.pattern.emplace_back (static_cast<std::uint16_t> (*tv), *pc);
            }
            t.altPatterns.push_back (std::move (alt));
        }
        wrapper.element = t;
    }
    else if (k == "TomRedirect")
    {
        TomRedirectElement tr;
        auto fr = e.get ("from");
        tr.from = (fr && (*fr == "Snare" || *fr == "snare")) ? TomRedirectElement::From::Snare
                                                             : TomRedirectElement::From::Hat;
        auto to = piece (e.get ("toTom"));
        if (to) tr.toTom = *to;
        tr.threshold = fnum (e.get ("threshold")).value_or (0.6f);
        wrapper.element = tr;
    }
    else if (k == "Flam")
    {
        FlamElement fl;
        fl.amount = fnum (e.get ("amount")).value_or (0.5f);
        auto mv = e.get ("minVel");
        auto mvv = mv ? parseUint (*mv, 127) : std::nullopt;
        fl.minVel = static_cast<std::uint8_t> (mvv.value_or (100));
        wrapper.element = fl;
    }
    else if (k == "Accent")
    {
        // Doses and gate are 0..1; out-of-range values are clamped, never rejected.
        auto unit = [&e, &fnum] (const char* key, float def) {
            return std::clamp (fnum (e.get (key)).value_or (def), 0.0f, 1.0f);
        };
        AccentElement a;
        a.cymbals = unit ("cymbals", 0.0f);
        a.openHats = unit ("openHats", 0.0f);
        a.extraKicks = unit ("extraKicks", 0.0f);
        a.trailingToms = unit ("trailingToms", 0.0f);
        a.minPower = unit ("minPower", 0.4f);
        a.rideBell = unit ("rideBell", 0.0f);
        a.doubleKick = unit ("doubleKick", 0.0f);
        a.layers = unit ("layers", 0.0f);
        a.hatChatter = unit ("hatChatter", 0.0f);
        a.gallop = unit ("gallop", 0.0f);
        a.throwIns = unit ("throwIns", 0.0f);
        a.leadingHats = unit ("leadingHats", 0.0f);
        wrapper.element = a;
    }
    else if (k == "Linear")
    {
        LinearElement l;
        l.amount = std::clamp (fnum (e.get ("amount")).value_or (1.0f), 0.0f, 1.0f);
        wrapper.element = l;
    }
    else if (k == "Cycle")
    {
        CycleElement c;
        c.bars = (std::uint8_t) std::clamp ((int) std::lround (fnum (e.get ("bars")).value_or (2.0f)), 1, 16);
        wrapper.element = c;
    }
    else if (k == "Cross")
    {
        CrossElement c;
        const auto n = fnum (e.get ("strokes")).value_or (6.0f);
        if (n < 2.0f || n > 32.0f) return LoadError{ LoadError::Kind::BadValue, "Cross.strokes" };
        c.strokes = (std::uint8_t) std::lround (n);
        wrapper.element = c;
    }
    else if (k == "Pulse")
    {
        // <Pulse piece="Kick" mode="add|skip|keep" where="beats|backbeat|beat3|offbeats|all" velocity=".8"/>
        PulseElement pu;
        auto pc = piece (e.get ("piece"));
        if (! pc) return LoadError{ LoadError::Kind::BadValue, "Pulse.piece" };
        pu.piece = *pc;
        const auto mode = e.get ("mode").value_or ("");
        if (mode == "add")
            pu.mode = PulseElement::Mode::Add;
        else if (mode == "skip")
            pu.mode = PulseElement::Mode::Skip;
        else if (mode == "keep")
            pu.mode = PulseElement::Mode::Keep;
        else
            return LoadError{ LoadError::Kind::BadEnum, "Pulse.mode: " + mode };
        const auto where = e.get ("where").value_or ("");
        if (where == "beats")
            pu.where = PulseElement::Where::Beats;
        else if (where == "backbeat")
            pu.where = PulseElement::Where::Backbeat;
        else if (where == "beat3")
            pu.where = PulseElement::Where::Beat3;
        else if (where == "offbeats")
            pu.where = PulseElement::Where::Offbeats;
        else if (where == "all")
            pu.where = PulseElement::Where::All;
        else
            return LoadError{ LoadError::Kind::BadEnum, "Pulse.where: " + where };
        // A stroke on every cell is a roll, not a pulse.
        if (pu.mode == PulseElement::Mode::Add && pu.where == PulseElement::Where::All)
            return LoadError{ LoadError::Kind::BadValue, "Pulse: add everywhere" };
        pu.velocity = std::clamp (fnum (e.get ("velocity")).value_or (0.8f), 0.0f, 1.0f);
        wrapper.element = pu;
    }
    else if (k == "Bias")
    {
        // <Bias piece="ClosedHat" allowedTicks="1,1,0,..."/> -- a per-piece mask
        // of which cells that voice may keep. A 0 drops the voice on that
        // cell. Missing/short mask = all allowed (handled at compose time).
        BiasElement b;
        auto pc = piece (e.get ("piece"));
        if (! pc) return LoadError{ LoadError::Kind::BadValue, "Bias.piece" };
        b.piece = *pc;
        if (auto at = e.get ("allowedTicks"))
        {
            auto csv = parseFloatCsv (*at);
            if (! csv) return LoadError{ LoadError::Kind::BadValue, "Bias.allowedTicks" };
            for (float v : *csv) b.allowedTicks.push_back (v != 0.0f);
        }
        wrapper.element = b;
    }
    else
    {
        return LoadError{ LoadError::Kind::BadEnum, "unknown PersonaElement kind: " + k };
    }
    return wrapper;
}

// A mood patch is read as the element it changes: the drummer's element, written as the file
// writes it, with the patch's attributes over it (and its children in place of the element's when
// it gives some), read back by loadElement. The XML kind of each element is its writer's.
std::optional<std::string> elementKindName (const Element& el);
std::optional<Tree> elementTree (const Element& el);

/** The attribute that tells two elements of one kind apart (empty: one per drummer). */
std::string identityAttribute (const std::string& kind)
{
    if (kind == "Redirection" || kind == "TomRedirect") return "from";
    if (kind == "Bias" || kind == "Pulse") return "piece";
    return {};
}

std::optional<LoadError> readFillDefaults (const Tree& c, FillDials& d);

/**
 * Merge a mood into a drummer (see dp::withMood).
 * @param p the drummer, changed in place.
 * @param mood the mood.
 * @return the error of a patch that does not read, or nullopt.
 */
std::optional<LoadError> mergeMood (PersonaDef& p, const Mood& mood)
{
    for (const Tree& patch : mood.elements)
    {
        const std::string kind = patch.get ("kind").value_or ("");
        const std::string key = identityAttribute (kind);
        std::optional<std::size_t> target;
        Tree merged;
        merged.type = "Element";
        for (std::size_t i = 0; i < p.personality.size() && ! target; ++i)
        {
            if (elementKindName (p.personality[i]) != kind) continue;
            auto t = elementTree (p.personality[i]);
            if (! t) continue;
            if (! key.empty() && patch.get (key) && t->get (key) != patch.get (key)) continue;
            target = i;
            merged = *t;
        }
        for (const auto& [k, v] : patch.props) merged.props[k] = v;
        if (! patch.children.empty()) merged.children = patch.children;
        auto r = loadElement (merged);
        if (auto* err = std::get_if<LoadError> (&r))
            return LoadError{ err->kind, "Mood " + mood.id + ": " + err->message };
        if (target)
            p.personality[*target] = std::get<Element> (r);
        else
            p.personality.push_back (std::get<Element> (r));
    }
    if (mood.fill)
        if (auto e = readFillDefaults (*mood.fill, p.fillDefaults))
            return LoadError{ e->kind, "Mood " + mood.id + ": " + e->message };
    for (const Tree& patch : mood.percussion)
    {
        const auto piece = pieceFromString (patch.get ("piece").value_or (""));
        const auto scale = parseFloat (patch.get ("scale").value_or (""));
        if (! piece) return LoadError{ LoadError::Kind::BadEnum, "Mood " + mood.id + ": Percussion.piece" };
        if (! scale || *scale < 0.0f)
            return LoadError{ LoadError::Kind::BadValue, "Mood " + mood.id + ": Percussion.scale" };
        // A percussion style without that piece: nothing to scale (the mood plays the rest).
        auto scaleLane = [&] (Lane& lane) {
            if (lane.piece != *piece) return;
            auto times = [&] (std::vector<float>& w) {
                for (auto& x : w) x = std::min (x * *scale, 1.0f);
            };
            if (lane.follow != Lane::Follow::None) lane.amount = std::min (lane.amount * *scale, 1.0f);
            times (lane.weights);
            for (auto& v : lane.variants) times (v.weights);
        };
        for (auto& lane : p.percussion.lanes) scaleLane (lane);
        for (auto& m : p.percussion.meters)
            for (auto& lane : m.lanes) scaleLane (lane);
    }
    p.moodPowerBias = std::clamp (p.moodPowerBias + mood.powerBias, -1.0f, 1.0f);
    p.moodDensity *= mood.densityScale;
    p.moodHalfTime = p.moodHalfTime || mood.halfTime;
    p.moodNoCymbals = p.moodNoCymbals || mood.noCymbals;
    if (mood.swellBars > 0) p.moodSwellBars = mood.swellBars;
    if (isStickArticulation (mood.sticks)) p.moodSticks = mood.sticks;
    if (mood.phrase.first)
    {
        p.moodPhrase = mood.phrase;
        p.moodPhraseLimbs = mood.phraseLimbs;
    }
    return std::nullopt;
}

// The fill's named choices: one table each, read and written (fillDefaultsToXml) from it.
constexpr std::pair<const char*, TomDirection> kTomDirections[] = { { "Down", TomDirection::Down },
                                                                    { "Up", TomDirection::Up },
                                                                    { "Random", TomDirection::Random } };
constexpr std::pair<const char*, FillType> kFillTypes[] = {
    { "FreeForm", FillType::FreeForm },         { "Groove", FillType::Groove },
    { "GrooveFree", FillType::GrooveFree },     { "BuildTom", FillType::BuildTom },
    { "BuildTomKick", FillType::BuildTomKick }, { "BuildSnareTom", FillType::BuildSnareTom }
};
constexpr std::pair<const char*, StopMode> kStopModes[] = { { "None", StopMode::None },
                                                            { "Downbeat", StopMode::Downbeat },
                                                            { "LastBeat", StopMode::LastBeat },
                                                            { "LastTwoBeats", StopMode::LastTwoBeats } };
constexpr std::pair<const char*, HihatFoot> kHihatFeet[] = { { "Off", HihatFoot::Off },
                                                             { "Quarter", HihatFoot::Quarter },
                                                             { "Eighth", HihatFoot::Eighth },
                                                             { "Backbeat", HihatFoot::Backbeat } };
constexpr std::pair<const char*, FillPowerProfile> kPowerProfiles[] = {
    { "Constant", FillPowerProfile::Constant }, { "Straight", FillPowerProfile::Straight },
    { "RampDown", FillPowerProfile::RampDown }, { "RampDownHard", FillPowerProfile::RampDownHard },
    { "RampUp", FillPowerProfile::RampUp },     { "Accented", FillPowerProfile::Accented }
};
constexpr std::pair<const char*, EndCymbal> kEndCymbals[] = { { "Any", EndCymbal::Any },
                                                              { "Crash1", EndCymbal::Crash1 },
                                                              { "Crash2", EndCymbal::Crash2 },
                                                              { "China", EndCymbal::China },
                                                              { "Splash", EndCymbal::Splash } };

/**
 * @param table a choice's names.
 * @param v a value.
 * @return its name (the table's first for a value it lacks).
 */
template <typename E, std::size_t N> const char* enumName (const std::pair<const char*, E> (&table)[N], E v)
{
    for (const auto& [name, e] : table)
        if (e == v) return name;
    return table[0].first;
}

/**
 * @param table a choice's names.
 * @param s a name.
 * @return its value, or none for a name the table lacks.
 */
template <typename E, std::size_t N>
std::optional<E> enumValue (const std::pair<const char*, E> (&table)[N], const std::string& s)
{
    for (const auto& [name, e] : table)
        if (s == name) return e;
    return std::nullopt;
}

// Read <FillDefaults> attributes (or a mood's <Fill> patch) over `d`: an attribute that is
// absent leaves its field as it is; a named choice that is no choice is refused.
std::optional<LoadError> readFillDefaults (const Tree& c, FillDials& d)
{
    auto fl = [&c] (const char* k, float& dst) {
        if (auto v = c.get (k))
        {
            auto f = parseFloat (*v);
            if (f) dst = *f;
        }
    };
    fl ("densityScale", d.densityScale);
    fl ("tomFocus", d.tomFocus);
    fl ("snareFocus", d.snareFocus);
    fl ("ghosts", d.ghosts);
    fl ("stEmph", d.stEmph);
    fl ("shuffle", d.shuffle);
    fl ("uniformity", d.uniformity);
    fl ("snareCrash", d.snareCrash);
    fl ("tomRange", d.tomRange);
    fl ("stop", d.stop);
    fl ("lengthVary", d.lengthVary);
    fl ("simplify", d.simplify);
    fl ("doubleStrokes", d.doubleStrokes);
    fl ("kickSingles", d.kickSingles);
    fl ("kickDoubles", d.kickDoubles);
    fl ("kickCymbal", d.kickCymbal);
    fl ("startCrash", d.startCrash);
    fl ("endCrash", d.endCrash);
    fl ("chimes", d.chimes);
    fl ("hatEnding", d.hatEnding);
    fl ("early", d.early);
    fl ("openHatIntro", d.openHatIntro);
    fl ("modulation", d.modulation);
    fl ("styleDrummerBalance", d.styleDrummerBalance);
    fl ("hatFocus", d.hatFocus);
    fl ("openHatOpening", d.openHatOpening);
    if (auto v = c.get ("lengthBeats"))
    {
        // As the song text reads it (0..64): a longer one is no fill length, not one wrapped to another.
        if (const auto n = parseUint (*v, 64)) d.lengthBeats = static_cast<std::uint8_t> (*n);
        d.repetitionLengthBeats = d.lengthBeats; // until it says otherwise: the same length
    }
    if (auto v = c.get ("repetitionLengthBeats"))
        if (const auto n = parseUint (*v, 64)) d.repetitionLengthBeats = static_cast<std::uint8_t> (*n);
    if (auto v = c.get ("noGroove")) d.noGroove = (*v == "true" || *v == "1");
    // A named choice the table does not hold is a typo: refused, as every other enum is.
    std::optional<LoadError> bad;
    const auto choice = [&c, &bad] (const char* key, const auto& table, auto& dst) {
        if (auto v = c.get (key))
        {
            if (const auto e = enumValue (table, *v))
                dst = *e;
            else if (! bad)
                bad = LoadError{ LoadError::Kind::BadEnum, std::string ("Fill.") + key + ": " + *v };
        }
    };
    choice ("tomDirection", kTomDirections, d.tomDirection);
    choice ("fillType", kFillTypes, d.fillType);
    choice ("stopMode", kStopModes, d.stopMode);
    choice ("hihatFoot", kHihatFeet, d.hihatFoot);
    choice ("powerProfile", kPowerProfiles, d.powerProfile);
    choice ("repetitionFillType", kFillTypes, d.repetitionFillType);
    choice ("endCymbal", kEndCymbals, d.endCymbal);
    return bad;
}

} // namespace

LoadResult<PersonaDef> loadPersona (const Tree& t)
{
    if (t.type != "PersonaDef")
        return LoadError{ LoadError::Kind::BadStructure, "expected <PersonaDef>, got <" + t.type + ">" };
    if (auto e = checkVersion (t)) return *e;

    PersonaDef p;
    p.schemaVersion = kCurrentSchemaVersion;
    // A drummer that sets no fill length fills the last two beats (the groove plays before);
    // a whole-bar fill (lengthBeats="0", prog, fusion) has to be asked for.
    p.fillDefaults.lengthBeats = p.fillDefaults.repetitionLengthBeats = 2;
    auto id = t.get ("id");
    if (! id) return missing ("id");
    p.id = *id;
    auto dn = t.get ("displayName");
    if (! dn) return missing ("displayName");
    p.displayName = *dn;
    auto cat = t.get ("category");
    if (! cat) return missing ("category");
    auto cv = categoryFromString (*cat);
    if (! cv) return LoadError{ LoadError::Kind::BadEnum, "unknown Category: " + *cat };
    p.category = *cv;
    if (auto d = t.get ("description")) p.description = *d;
    if (auto m = t.get ("menuDesc")) p.menuDesc = *m;
    if (auto rk = t.get ("recommendedKit")) p.recommendedKit = *rk;
    if (auto ins = t.get ("instruments"))
        for (std::size_t from = 0; from < ins->size();)
        {
            const auto to = std::min (ins->find ('|', from), ins->size());
            if (to > from) p.instruments.push_back (ins->substr (from, to - from));
            from = to + 1;
        }
    if (auto sl = t.get ("soundless")) p.soundless = (*sl == "true" || *sl == "1");
    if (auto role = t.get ("role"))
    {
        if (*role != "percussion") return LoadError{ LoadError::Kind::BadEnum, "unknown role: " + *role };
        p.percussionist = true;
        p.fillDefaults.lengthBeats = p.fillDefaults.repetitionLengthBeats =
            0; // its fill is a whole figure (a mora, a tihai)
    }
    if (auto en = t.get ("energy")) p.energy = std::clamp (parseFloat (*en).value_or (p.energy), 0.0f, 1.0f);

    for (const auto& c : t.children)
    {
        if (c.type == "Percussion") // the rhythm is a percussion style's now: the persona keeps its manner
            return LoadError{ LoadError::Kind::BadStructure,
                              "a percussionist's rhythm is a percussion style (PercussionStyleDef), not <Percussion>" };
        else if (c.type == "PreferredTimeSig")
        {
            auto pts = parseTimeSig (c, "num", "den");
            if (! pts) return LoadError{ LoadError::Kind::BadValue, "PreferredTimeSig" };
            p.preferredTimeSignatures.push_back (*pts);
        }
        else if (c.type == "Element")
        {
            auto r = loadElement (c);
            if (auto* err = std::get_if<LoadError> (&r)) return *err;
            p.personality.push_back (std::get<Element> (r));
        }
        else if (c.type == "Moods") // <Moods><Mood id=".." name=".." section="Chorus" ...>patches</Mood></Moods>
        {
            for (const auto& m : c.children)
            {
                if (m.type != "Mood") continue;
                Mood mood;
                auto mid = m.get ("id");
                if (! mid || mid->empty()) return LoadError{ LoadError::Kind::MissingField, "Mood.id" };
                mood.id = *mid;
                mood.name = m.get ("name").value_or ("");
                if (auto sec = m.get ("section"))
                {
                    auto sk = sectionKindFromString (*sec);
                    if (! sk) return LoadError{ LoadError::Kind::BadEnum, "Mood.section: " + *sec };
                    mood.section = sk;
                }
                if (auto v = m.get ("powerBias"))
                {
                    auto f = parseFloat (*v);
                    if (! f) return LoadError{ LoadError::Kind::BadValue, "Mood.powerBias" };
                    mood.powerBias = std::clamp (*f, -1.0f, 1.0f);
                }
                if (auto v = m.get ("densityScale"))
                {
                    auto f = parseFloat (*v);
                    if (! f || *f < 0.0f) return LoadError{ LoadError::Kind::BadValue, "Mood.densityScale" };
                    mood.densityScale = std::min (*f, 4.0f);
                }
                if (auto v = m.get ("halfTime")) mood.halfTime = (*v == "true" || *v == "1");
                if (auto v = m.get ("cymbals"))
                {
                    if (*v != "none") return LoadError{ LoadError::Kind::BadEnum, "Mood.cymbals: " + *v };
                    mood.noCymbals = true;
                }
                if (auto v = m.get ("swell"))
                {
                    const auto n = parseUint (*v, 16);
                    if (! n || *n < 2)
                        return LoadError{ LoadError::Kind::BadValue, "Mood.swell (2 to 16 bars): " + *v };
                    mood.swellBars = static_cast<std::uint8_t> (*n);
                }
                if (auto v = m.get ("sticks"))
                {
                    const auto a = articulationFromString (*v);
                    if (! a || ! isStickArticulation (*a))
                        return LoadError{ LoadError::Kind::BadEnum, "Mood.sticks: " + *v };
                    mood.sticks = *a;
                }
                if (auto v = m.get ("phrase"))
                {
                    // A meter a bar can be, as a part's phrase: 1..32 over 2, 4, 8 or 16.
                    const auto sl = v->find ('/');
                    const auto n = sl == std::string::npos ? std::nullopt : parseUint (v->substr (0, sl), 255);
                    const auto d = sl == std::string::npos ? std::nullopt : parseUint (v->substr (sl + 1), 255);
                    if (! n || ! d || *n < 1 || *n > 32 || (*d != 2 && *d != 4 && *d != 8 && *d != 16))
                        return LoadError{ LoadError::Kind::BadValue, "Mood.phrase: " + *v };
                    mood.phrase = { (std::uint8_t) *n, (std::uint8_t) *d };
                }
                if (auto v = m.get ("phraseLimbs"))
                {
                    if (*v == "feet")
                        mood.phraseLimbs = PhraseLimbs::Feet;
                    else if (*v == "hands")
                        mood.phraseLimbs = PhraseLimbs::Hands;
                    else if (*v == "all")
                        mood.phraseLimbs = PhraseLimbs::All;
                    else
                        return LoadError{ LoadError::Kind::BadEnum, "Mood.phraseLimbs: " + *v };
                }
                for (const auto& part : m.children)
                {
                    if (part.type == "Element")
                    {
                        if (! part.get ("kind")) return LoadError{ LoadError::Kind::MissingField, "Mood.Element.kind" };
                        mood.elements.push_back (part);
                    }
                    else if (part.type == "Fill")
                        mood.fill = part;
                    else if (part.type == "Percussion")
                        mood.percussion.push_back (part);
                }
                for (const auto& other : p.moods)
                {
                    if (other.id == mood.id)
                        return LoadError{ LoadError::Kind::BadStructure, "two moods with the id " + mood.id };
                    if (other.section && other.section == mood.section)
                        return LoadError{ LoadError::Kind::BadStructure, "two moods for one section" };
                }
                p.moods.push_back (std::move (mood));
            }
        }
        else if (c.type == "IntroDefaults") // <IntroDefaults countIn="Sticks" body="Groove" pickup="Roll"/>
        {
            IntroDials& d = p.introDefaults;
            if (auto v = c.get ("countIn"))
            {
                if (*v == "None")
                    d.countIn = CountIn::None;
                else if (*v == "Sticks")
                    d.countIn = CountIn::Sticks;
                else if (*v == "Hihat")
                    d.countIn = CountIn::Hihat;
                else
                    return LoadError{ LoadError::Kind::BadEnum, "IntroDefaults.countIn: " + *v };
            }
            if (auto v = c.get ("body"))
            {
                if (*v == "Groove")
                    d.body = IntroBody::Groove;
                else if (*v == "Ride")
                    d.body = IntroBody::Ride;
                else
                    return LoadError{ LoadError::Kind::BadEnum, "IntroDefaults.body: " + *v };
            }
            if (auto v = c.get ("rollPickup")) // the former switch: on is the roll
                d.pickup = (*v == "true" || *v == "1") ? IntroPickup::Roll : IntroPickup::None;
            if (auto v = c.get ("pickup"))
            {
                static const std::pair<const char*, IntroPickup> names[] = {
                    { "None", IntroPickup::None }, { "Roll", IntroPickup::Roll }, { "Hit", IntroPickup::Hit },
                    { "Flam", IntroPickup::Flam }, { "Toms", IntroPickup::Toms }, { "OpenHat", IntroPickup::OpenHat }
                };
                const auto* it =
                    std::find_if (std::begin (names), std::end (names), [&v] (const auto& n) { return *v == n.first; });
                if (it == std::end (names)) return LoadError{ LoadError::Kind::BadEnum, "IntroDefaults.pickup: " + *v };
                d.pickup = it->second;
            }
        }
        else if (c.type == "OutroDefaults") // <OutroDefaults ending="Crash" bars="1"/>
        {
            if (auto v = c.get ("ending"))
            {
                static const std::pair<const char*, Ending> names[] = { { "Hit", Ending::Hit },
                                                                        { "Crash", Ending::Crash },
                                                                        { "Stop", Ending::Stop },
                                                                        { "Big", Ending::Big },
                                                                        { "Fade", Ending::Fade } };
                const auto* it =
                    std::find_if (std::begin (names), std::end (names), [&v] (const auto& n) { return *v == n.first; });
                if (it == std::end (names)) return LoadError{ LoadError::Kind::BadEnum, "OutroDefaults.ending: " + *v };
                p.outroDefaults.ending = it->second;
            }
            if (auto v = c.get ("bars"))
            {
                const int n = *v == "1" ? 1 : *v == "2" ? 2 : *v == "3" ? 3 : *v == "4" ? 4 : 0;
                if (n == 0) return LoadError{ LoadError::Kind::BadValue, "OutroDefaults.bars (1 to 4): " + *v };
                p.outroDefaults.bars = (std::uint8_t) n;
            }
        }
        else if (c.type == "FillDefaults") // <FillDefaults densityScale=".." .../>
        {
            if (auto e = readFillDefaults (c, p.fillDefaults)) return *e;
        }
    }
    // Every mood must play on this drummer: a patch is read as the element it changes.
    for (const auto& mood : p.moods)
    {
        PersonaDef trial = p;
        if (auto e = mergeMood (trial, mood)) return *e;
    }
    return p;
}

LoadResult<KitDef> loadKitXml (const std::string& xml)
{
    auto tree = parseXml (xml);
    if (! tree) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    return loadKit (*tree);
}

LoadResult<BridgeDef> loadBridgeXml (const std::string& xml)
{
    auto tree = parseXml (xml);
    if (! tree) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    return loadBridge (*tree);
}

LoadResult<StyleDef> loadStyleXml (const std::string& xml)
{
    auto tree = parseXml (xml);
    if (! tree) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    return loadStyle (*tree);
}

LoadResult<PersonaDef> loadPersonaXml (const std::string& xml)
{
    auto tree = parseXml (xml);
    if (! tree) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    return loadPersona (*tree);
}

LoadResult<ThemeDef> loadTheme (const Tree& t)
{
    if (t.type != "ThemeDef")
        return LoadError{ LoadError::Kind::BadStructure, "expected <ThemeDef>, got <" + t.type + ">" };
    ThemeDef th = ThemeDef::green();         // start from defaults; override named fields
    th.sectionColors.clear();                // a theme file declares its own set
    if (auto n = t.get ("name")) th.name = *n;
    th.glow = t.get ("glow"); // not set: the readouts take the accent, and the ring has no halo
    if (auto c = t.get ("accent")) th.accent = *c;
    if (auto c = t.get ("windowBg")) th.windowBg = *c;
    if (auto c = t.get ("panelBg")) th.panelBg = *c;
    if (auto c = t.get ("text")) th.text = *c;
    if (auto c = t.get ("widgetBg")) th.widgetBg = *c;
    if (auto c = t.get ("widgetHovered")) th.widgetHovered = *c;
    if (auto c = t.get ("widgetActive")) th.widgetActive = *c;
    if (auto c = t.get ("defaultPartColor")) th.defaultPartColor = *c;
    if (auto c = t.get ("padColor")) th.padColor = *c;
    if (auto c = t.get ("padColorOn")) th.padColorOn = *c;
    if (auto c = t.get ("hitLight")) th.hitLight = *c;
    // Not set: derived from the theme's own accent (never the built-in teal under another accent).
    th.percussionAccent = t.get ("percussionAccent");
    if (auto c = t.get ("percussionPadColor")) th.percussionPadColor = *c;
    if (auto c = t.get ("percussionPadColorOn")) th.percussionPadColorOn = *c;
    if (auto c = t.get ("globalBg")) th.globalBg = *c;
    if (auto c = t.get ("partsBg")) th.partsBg = *c;
    if (auto c = t.get ("padsBg")) th.padsBg = *c;
    if (auto fs = t.get ("fontSize"))
    {
        if (const auto v = parseNumber (*fs)) th.fontSize = *v;
    }
    if (auto tc = t.get ("textureCards")) th.textureCards = (*tc == "true" || *tc == "1");
    if (auto sh = t.get ("shade"))
    {
        if (const auto v = parseNumber (*sh)) th.shade = std::clamp ((float) *v, 0.0f, 1.0f);
    }
    for (const auto& c : t.children)
    {
        if (c.type == "Surface" && th.surfaces.size() < 2)
        {
            const auto id = c.get ("id");
            if (! id || ! isSurfaceId (*id)) continue;
            SurfaceLayer layer{ *id };
            if (const auto st = c.get ("strength"))
                if (const auto v = parseNumber (*st)) layer.strength = std::clamp ((float) *v, 0.0f, 1.0f);
            if (const auto an = c.get ("angle"))
                if (const auto v = parseNumber (*an)) layer.angle = std::clamp ((float) *v, -360.0f, 360.0f);
            th.surfaces.push_back (layer);
            continue;
        }
        if (c.type != "SectionColor") continue;
        auto k = c.get ("kind");
        auto col = c.get ("color");
        if (! k || ! col) continue;
        if (auto sk = sectionKindFromString (*k)) th.sectionColors[*sk] = *col;
    }
    // If the file named no section colours, keep the built-in set.
    if (th.sectionColors.empty()) th.sectionColors = ThemeDef::green().sectionColors;
    return th;
}

LoadResult<ThemeDef> loadThemeXml (const std::string& xml)
{
    auto tree = parseXml (xml);
    if (! tree) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    return loadTheme (*tree);
}

std::string fillDefaultsToXml (const FillDials& d)
{
    const auto f2s = [] (float v) {
        return formatNumber (v);
    };
    std::ostringstream x;
    x << "<FillDefaults"
      << " densityScale=\"" << f2s (d.densityScale) << "\" tomFocus=\"" << f2s (d.tomFocus) << "\""
      << " snareFocus=\"" << f2s (d.snareFocus) << "\" ghosts=\"" << f2s (d.ghosts) << "\""
      << " stEmph=\"" << f2s (d.stEmph) << "\" shuffle=\"" << f2s (d.shuffle) << "\""
      << " uniformity=\"" << f2s (d.uniformity) << "\" snareCrash=\"" << f2s (d.snareCrash) << "\""
      << " tomRange=\"" << f2s (d.tomRange) << "\" tomDirection=\"" << enumName (kTomDirections, d.tomDirection) << "\""
      << " stop=\"" << f2s (d.stop) << "\" lengthBeats=\"" << (int) d.lengthBeats << "\""
      << " lengthVary=\"" << f2s (d.lengthVary) << "\" simplify=\"" << f2s (d.simplify) << "\""
      << " doubleStrokes=\"" << f2s (d.doubleStrokes) << "\" kickSingles=\"" << f2s (d.kickSingles) << "\""
      << " kickDoubles=\"" << f2s (d.kickDoubles) << "\" kickCymbal=\"" << f2s (d.kickCymbal) << "\""
      << " startCrash=\"" << f2s (d.startCrash) << "\" endCrash=\"" << f2s (d.endCrash) << "\""
      << " chimes=\"" << f2s (d.chimes) << "\" hatEnding=\"" << f2s (d.hatEnding) << "\""
      << " early=\"" << f2s (d.early) << "\" openHatIntro=\"" << f2s (d.openHatIntro) << "\""
      << " fillType=\"" << enumName (kFillTypes, d.fillType) << "\""
      << " modulation=\"" << f2s (d.modulation) << "\""
      << " stopMode=\"" << enumName (kStopModes, d.stopMode) << "\""
      << " hihatFoot=\"" << enumName (kHihatFeet, d.hihatFoot) << "\""
      << " noGroove=\"" << (d.noGroove ? "true" : "false") << "\""
      << " styleDrummerBalance=\"" << f2s (d.styleDrummerBalance) << "\""
      << " powerProfile=\"" << enumName (kPowerProfiles, d.powerProfile) << "\""
      << " repetitionLengthBeats=\"" << (int) d.repetitionLengthBeats << "\""
      << " repetitionFillType=\"" << enumName (kFillTypes, d.repetitionFillType) << "\""
      << " hatFocus=\"" << f2s (d.hatFocus) << "\" openHatOpening=\"" << f2s (d.openHatOpening) << "\""
      << " endCymbal=\"" << enumName (kEndCymbals, d.endCymbal) << "\"/>";
    return x.str();
}

// Each element's kind="..." name, in PersonaElement's order: the writer's and the mood merge's.
constexpr const char* kElementKinds[] = { "Feel",        "Redirection", "LeadHand",   "AutoCrossStick", "AutoRimshot",
                                          "Reduction",   "GhostLayer",  "TomPattern", "Bias",           "Rudiment",
                                          "TomRedirect", "Flam",        "Accent",     "Linear",         "Cycle",
                                          "Pulse",       "Cross" };
static_assert (std::size (kElementKinds) == std::variant_size_v<PersonaElement>, "one name per kind of element");

// Write one <Element> at indent `ind` (its children one level deeper): the drummer file's
// writer, also used to merge a mood's patch into an element.
static void writeElement (std::ostream& x, const Element& el, const std::string& ind)
{
    const auto f2s = [] (float v) {
        return formatNumber (v);
    };
    auto sv = [] (std::string_view s) {
        return std::string (s);
    };
    const char* b = el.enabled ? "true" : "false";
    const char* fr = el.frozen ? "true" : "false";
    auto open = [&] {
        x << ind << "<Element kind=\"" << kElementKinds[el.element.index()] << "\" enabled=\"" << b << "\" frozen=\""
          << fr << "\"";
    };
    if (const auto* f = std::get_if<FeelElement> (&el.element))
    {
        open();
        x << " timingStdMs=\"" << f2s (f->timingStdMs) << "\" powerVary=\"" << f2s (f->powerVary) << "\"";
        if (f->strengthFactors != std::array<float, 3>{ 1.0f, 1.0f, 1.0f })
            x << " strengthFactors=\"" << f2s (f->strengthFactors[0]) << ',' << f2s (f->strengthFactors[1]) << ','
              << f2s (f->strengthFactors[2]) << "\"";
        if (f->accentuation > 0.0f) x << " accentuation=\"" << f2s (f->accentuation) << "\"";
        if (f->pocketMsPerPiece.empty()) { x << "/>\n"; }
        else
        {
            x << ">\n";
            for (const auto& [pc, ms] : f->pocketMsPerPiece)
                x << ind << "  <Pocket piece=\"" << sv (toString (pc)) << "\" ms=\"" << f2s (ms) << "\"/>\n";
            x << ind << "</Element>\n";
        }
    }
    else if (const auto* ph = std::get_if<LeadHandElement> (&el.element))
    {
        open();
        x << " threshold=\"" << f2s (ph->threshold) << "\" routeTo=\"" << sv (toString (ph->routeTo)) << "\"";
        const char* foot[] = { "Off", "Quarter", "Eighth", "Backbeat" };
        if (ph->foot != HihatFoot::Off) x << " foot=\"" << foot[std::min<int> (3, (int) ph->foot)] << "\"";
        x << "/>\n";
    }
    else if (const auto* r = std::get_if<ReductionElement> (&el.element))
    {
        open();
        x << " curve=\"" << f2s (r->curve) << "\"/>\n";
    }
    else if (const auto* sg = std::get_if<GhostLayerElement> (&el.element))
    {
        open();
        x << " density=\"" << f2s (sg->density) << "\" syncopation=\"" << f2s (sg->syncopation) << "\"";
        if (sg->toms > 0.0f) x << " toms=\"" << f2s (sg->toms) << "\"";
        x << "/>\n";
    }
    else if (const auto* ac = std::get_if<AutoCrossStickElement> (&el.element))
    {
        open();
        x << " threshold=\"" << f2s (ac->threshold) << "\"/>\n";
    }
    else if (const auto* ar = std::get_if<AutoRimshotElement> (&el.element))
    {
        open();
        x << " threshold=\"" << f2s (ar->threshold) << "\" routeTo=\"" << sv (toString (ar->routeTo)) << "\"/>\n";
    }
    else if (const auto* rd = std::get_if<RedirectionElement> (&el.element))
    {
        open();
        x << " from=\"" << sv (toString (rd->from)) << "\" to=\"" << sv (toString (rd->to)) << "\"";
        if (rd->whenPowerAbove) x << " whenPowerAbove=\"" << f2s (*rd->whenPowerAbove) << "\"";
        x << "/>\n";
    }
    else if (const auto* ru = std::get_if<RudimentElement> (&el.element))
    {
        open();
        x << " limb0=\"" << sv (toString (ru->limbs.first)) << "\" limb1=\"" << sv (toString (ru->limbs.second))
          << "\"";
        if (ru->preferred.empty()) { x << "/>\n"; }
        else
        {
            x << ">\n";
            for (auto rk : ru->preferred) x << ind << "  <Preferred name=\"" << sv (toString (rk)) << "\"/>\n";
            x << ind << "</Element>\n";
        }
    }
    else if (const auto* tg = std::get_if<TomPatternElement> (&el.element))
    {
        open();
        x << " priority=\"" << (int) tg->priority << "\"";
        if (tg->roll > 0.0f) x << " roll=\"" << f2s (tg->roll) << "\"";
        if (tg->amount > 0.0f) x << " amount=\"" << f2s (tg->amount) << "\"";
        if (tg->pattern.empty() && tg->altPatterns.empty()) { x << "/>\n"; }
        else
        {
            x << ">\n";
            for (const auto& [tick, pc] : tg->pattern)
                x << ind << "  <Step tick=\"" << (int) tick << "\" piece=\"" << sv (toString (pc)) << "\"/>\n";
            for (const auto& alt : tg->altPatterns)
            {
                x << ind << "  <AltPattern name=\"" << escape (alt.name) << "\">\n";
                for (const auto& [tick, pc] : alt.pattern)
                    x << ind << "    <Step tick=\"" << (int) tick << "\" piece=\"" << sv (toString (pc)) << "\"/>\n";
                x << ind << "  </AltPattern>\n";
            }
            x << ind << "</Element>\n";
        }
    }
    else if (const auto* tr = std::get_if<TomRedirectElement> (&el.element))
    {
        open();
        x << " from=\"" << (tr->from == TomRedirectElement::From::Snare ? "Snare" : "Hat") << "\""
          << " toTom=\"" << sv (toString (tr->toTom)) << "\""
          << " threshold=\"" << f2s (tr->threshold) << "\"/>\n";
    }
    else if (const auto* fl = std::get_if<FlamElement> (&el.element))
    {
        open();
        x << " amount=\"" << f2s (fl->amount) << "\""
          << " minVel=\"" << (int) fl->minVel << "\"/>\n";
    }
    else if (const auto* ac = std::get_if<AccentElement> (&el.element))
    {
        open();
        x << " cymbals=\"" << f2s (ac->cymbals) << "\" openHats=\"" << f2s (ac->openHats) << "\""
          << " extraKicks=\"" << f2s (ac->extraKicks) << "\" trailingToms=\"" << f2s (ac->trailingToms) << "\""
          << " minPower=\"" << f2s (ac->minPower) << "\" rideBell=\"" << f2s (ac->rideBell) << "\""
          << " doubleKick=\"" << f2s (ac->doubleKick) << "\" layers=\"" << f2s (ac->layers) << "\""
          << " hatChatter=\"" << f2s (ac->hatChatter) << "\"";
        if (ac->gallop > 0.0f) x << " gallop=\"" << f2s (ac->gallop) << "\"";
        if (ac->throwIns > 0.0f) x << " throwIns=\"" << f2s (ac->throwIns) << "\"";
        if (ac->leadingHats > 0.0f) x << " leadingHats=\"" << f2s (ac->leadingHats) << "\"";
        x << "/>\n";
    }
    else if (const auto* li = std::get_if<LinearElement> (&el.element))
    {
        open();
        x << " amount=\"" << f2s (li->amount) << "\"/>\n";
    }
    else if (const auto* cy = std::get_if<CycleElement> (&el.element))
    {
        open();
        x << " bars=\"" << (int) cy->bars << "\"/>\n";
    }
    else if (const auto* cr = std::get_if<CrossElement> (&el.element))
    {
        open();
        x << " strokes=\"" << (int) cr->strokes << "\"/>\n";
    }
    else if (const auto* pu = std::get_if<PulseElement> (&el.element))
    {
        static const char* modes[] = { "add", "skip", "keep" };
        static const char* wheres[] = { "beats", "backbeat", "beat3", "offbeats", "all" };
        open();
        x << " piece=\"" << sv (toString (pu->piece)) << "\" mode=\"" << modes[(int) pu->mode] << "\" where=\""
          << wheres[(int) pu->where] << "\"";
        if (pu->velocity != 0.8f) x << " velocity=\"" << f2s (pu->velocity) << "\"";
        x << "/>\n";
    }
    else if (const auto* b = std::get_if<BiasElement> (&el.element))
    {
        open();
        x << " piece=\"" << sv (toString (b->piece)) << "\"";
        if (! b->allowedTicks.empty())
        {
            x << " allowedTicks=\"";
            for (std::size_t i = 0; i < b->allowedTicks.size(); ++i)
            {
                if (i) x << ',';
                x << (b->allowedTicks[i] ? '1' : '0');
            }
            x << "\"";
        }
        x << "/>\n";
    }
}

namespace
{
std::optional<Tree> elementTree (const Element& el)
{
    std::ostringstream x;
    writeElement (x, el, "");
    return parseXml (x.str());
}

std::optional<std::string> elementKindName (const Element& el)
{
    return std::string (kElementKinds[el.element.index()]); // no XML round trip: a mood merges per bar
}
} // namespace

const Mood* findMood (const PersonaDef& p, const std::string& id) noexcept
{
    for (const auto& m : p.moods)
        if (m.id == id) return &m;
    return nullptr;
}

const Mood* sectionMood (const PersonaDef& p, SectionKind section) noexcept
{
    for (const auto& m : p.moods)
        if (m.section == section) return &m;
    return nullptr;
}

PersonaDef withMood (PersonaDef p, const Mood& mood)
{
    PersonaDef out = p;
    if (mergeMood (out, mood)) return p; // checked at load: a mood that does not read changes nothing
    return out;
}

PersonaDef applyMoods (PersonaDef p, const std::string& songMoodId, std::optional<SectionKind> section)
{
    // Copies of the moods: each merge changes the drummer that holds them.
    if (const Mood* song = songMoodId.empty() ? nullptr : findMood (p, songMoodId))
    {
        const Mood m = *song;
        p = withMood (std::move (p), m);
    }
    if (section)
        if (const Mood* sec = sectionMood (p, *section))
        {
            const Mood m = *sec;
            p = withMood (std::move (p), m);
        }
    return p;
}

std::string personaToXml (const PersonaDef& p)
{
    const auto f2s = [] (float v) {
        return formatNumber (v);
    };
    auto sv = [] (std::string_view s) {
        return std::string (s);
    };
    std::ostringstream x;
    x << "<PersonaDef schemaVersion=\"" << p.schemaVersion << "\" id=\"" << escape (p.id) << "\" displayName=\""
      << escape (p.displayName) << "\" category=\"" << sv (toString (p.category)) << "\"";
    if (! p.description.empty()) x << " description=\"" << escape (p.description) << "\"";
    if (! p.menuDesc.empty()) x << " menuDesc=\"" << escape (p.menuDesc) << "\"";
    if (p.recommendedKit) x << " recommendedKit=\"" << escape (*p.recommendedKit) << "\"";
    if (! p.instruments.empty())
    {
        std::string joined;
        for (const auto& i : p.instruments) joined += (joined.empty() ? "" : "|") + i;
        x << " instruments=\"" << escape (joined) << "\"";
    }
    if (p.soundless) x << " soundless=\"true\"";
    if (p.percussionist) x << " role=\"percussion\"";
    x << " energy=\"" << p.energy << "\"";
    x << ">\n";

    for (const auto& ts : p.preferredTimeSignatures)
        x << "  <PreferredTimeSig num=\"" << (int) ts.first << "\" den=\"" << (int) ts.second << "\"/>\n";

    // The drummer's own fill defaults (reuse the existing serializer, indented).
    x << "  " << fillDefaultsToXml (p.fillDefaults) << "\n";
    {
        const char* countIn[] = { "None", "Sticks", "Hihat" };
        const char* body[] = { "Groove", "Ride" };
        const auto& d = p.introDefaults;
        x << "  <IntroDefaults countIn=\"" << countIn[std::min<int> (2, (int) d.countIn)] << "\" body=\""
          << body[std::min<int> (1, (int) d.body)] << "\" pickup=\"" << toString (d.pickup) << "\"/>\n";
        x << "  <OutroDefaults ending=\"" << toString (p.outroDefaults.ending) << "\" bars=\""
          << (int) p.outroDefaults.bars << "\"/>\n";
    }

    for (const auto& el : p.personality) writeElement (x, el, "  ");

    if (! p.moods.empty())
    {
        // The patches are kept as they were read, so the block is written by the Tree writer.
        Tree moods;
        moods.type = "Moods";
        for (const auto& m : p.moods)
        {
            Tree t;
            t.type = "Mood";
            t.props["id"] = m.id;
            if (! m.name.empty()) t.props["name"] = m.name;
            if (m.section) t.props["section"] = sv (toString (*m.section));
            if (m.powerBias != 0.0f) t.props["powerBias"] = f2s (m.powerBias);
            if (m.densityScale != 1.0f) t.props["densityScale"] = f2s (m.densityScale);
            if (m.halfTime) t.props["halfTime"] = "true";
            if (m.noCymbals) t.props["cymbals"] = "none";
            if (m.swellBars > 0) t.props["swell"] = std::to_string ((int) m.swellBars);
            if (isStickArticulation (m.sticks)) t.props["sticks"] = sv (toString (m.sticks));
            if (m.phrase.first)
                t.props["phrase"] = std::to_string (m.phrase.first) + '/' + std::to_string (m.phrase.second);
            if (m.phraseLimbs != PhraseLimbs::All)
                t.props["phraseLimbs"] = m.phraseLimbs == PhraseLimbs::Feet ? "feet" : "hands";
            t.children = m.elements;
            if (m.fill) t.children.push_back (*m.fill);
            t.children.insert (t.children.end(), m.percussion.begin(), m.percussion.end());
            moods.children.push_back (std::move (t));
        }
        std::istringstream lines (toXml (moods));
        for (std::string line; std::getline (lines, line);) x << "  " << line << "\n";
    }

    x << "</PersonaDef>\n";
    return x.str();
}

std::string styleToXml (const StyleDef& s)
{
    const auto f2s = [] (float v) {
        return formatNumber (v);
    };
    std::ostringstream x;
    x << "<StyleDef schemaVersion=\"" << s.schemaVersion << "\" id=\"" << escape (s.id) << "\" displayName=\""
      << escape (s.displayName) << "\" family=\"" << escape (s.family) << "\" tsNum=\"" << (int) s.timeSignature.first
      << "\" tsDen=\"" << (int) s.timeSignature.second << "\" subdivision=\"" << s.subdivision << "\" swing=\""
      << f2s (s.swing) << "\"";
    if (s.swingNote != 8) x << " swingNote=\"" << (int) s.swingNote << "\"";
    if (isStickArticulation (s.sticks)) x << " sticks=\"" << toString (s.sticks) << "\"";
    x << ">\n";
    for (const auto& ts : s.supportedTimeSignatures)
        x << "  <SupportedTimeSig num=\"" << (int) ts.first << "\" den=\"" << (int) ts.second << "\"/>\n";
    if (s.beatGrouping)
    {
        x << "  <BeatGrouping>";
        for (auto g : *s.beatGrouping) x << "<G v=\"" << (int) g << "\"/>";
        x << "</BeatGrouping>\n";
    }
    for (const auto& lane : s.lanes) writeLane (x, lane, "  ");
    x << "  <FillRules lengthBars=\"" << (int) s.fillRules.lengthBars << "\" density=\"" << f2s (s.fillRules.density)
      << "\">\n";
    for (const auto& p : s.fillRules.pieces) x << "    <Piece name=\"" << toString (p) << "\"/>\n";
    x << "  </FillRules>\n";
    if (! s.reach.empty())
    {
        x << "  <Reach>\n";
        for (const auto& p : s.reach) x << "    <Piece name=\"" << toString (p) << "\"/>\n";
        x << "  </Reach>\n";
    }
    if (! s.avoid.empty())
    {
        x << "  <Avoid>\n";
        for (const auto& p : s.avoid) x << "    <Piece name=\"" << toString (p) << "\"/>\n";
        x << "  </Avoid>\n";
    }
    for (const auto& sp : s.suggestedPersonas) x << "  <SuggestedPersona id=\"" << escape (sp) << "\"/>\n";
    for (const auto& p : s.patterns)
        x << "  <Pattern name=\"" << escape (p.name) << "\" weight=\"" << f2s (p.weight) << "\"/>\n";
    for (const auto& o : s.options)
    {
        x << "  <Option name=\"" << escape (o.name) << "\" from=\"" << toString (o.from) << "\"";
        if (o.to) x << " to=\"" << toString (*o.to) << "\"";
        if (! o.cells.empty())
        {
            x << " cells=\"";
            for (std::size_t i = 0; i < o.cells.size(); ++i) x << (i ? "," : "") << o.cells[i];
            x << "\"";
        }
        x << "/>\n";
    }
    x << "</StyleDef>\n";
    return x.str();
}

PersonaDef withPercussionStyle (PersonaDef persona, const PercussionStyleDef& style)
{
    if (persona.percussionist) persona.percussion = style.part;
    return persona;
}

LoadResult<PercussionStyleDef> loadPercussionStyleXml (const std::string& xml)
{
    auto tree = parseXml (xml);
    if (! tree) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    const Tree& t = *tree;
    if (t.type != "PercussionStyleDef")
        return LoadError{ LoadError::Kind::BadStructure, "expected <PercussionStyleDef>, got <" + t.type + ">" };
    if (auto e = checkVersion (t)) return *e;
    PercussionStyleDef s;
    for (const auto& [key, into] :
         { std::pair{ "id", &s.id }, std::pair{ "displayName", &s.displayName }, std::pair{ "family", &s.family } })
    {
        auto v = t.get (key);
        if (! v || v->empty()) return missing (key);
        *into = *v;
    }
    s.description = t.get ("description").value_or ("");
    if (auto spb = t.get ("stepsPerBeat"))
    {
        const auto v = parseUint (*spb, 12);
        if (! v || *v == 0) return LoadError{ LoadError::Kind::BadValue, "stepsPerBeat" };
        s.part.stepsPerBeat = (std::uint8_t) *v;
    }
    const auto readLanes = [] (const Tree& parent, std::vector<Lane>& into) -> std::optional<LoadError> {
        for (const auto& l : parent.children)
        {
            if (l.type != "Lane") continue;
            auto lane = readLane (l);
            if (auto* err = std::get_if<LoadError> (&lane)) return *err;
            into.push_back (std::move (std::get<Lane> (lane)));
        }
        return std::nullopt;
    };
    if (auto e = readLanes (t, s.part.lanes)) return *e;
    for (const auto& c : t.children)
    {
        if (c.type == "Fill")
        {
            if (auto e = readLanes (c, s.part.fill)) return *e;
        }
        else if (c.type == "Meter")
        {
            auto sig = parseTimeSig (c, "num", "den");
            if (! sig) return LoadError{ LoadError::Kind::BadValue, "Meter" };
            PersonaDef::PercussionPart::MeterPart m;
            m.sig = *sig;
            if (auto e = readLanes (c, m.lanes)) return *e;
            s.part.meters.push_back (std::move (m));
        }
        else if (c.type == "SuggestedPersona")
        {
            if (auto pid = c.get ("id")) s.suggestedPersonas.push_back (*pid);
        }
    }
    if (s.part.lanes.empty()) return LoadError{ LoadError::Kind::BadStructure, "a percussion style plays no Lane" };
    return s;
}

std::string percussionStyleToXml (const PercussionStyleDef& s)
{
    std::ostringstream x;
    x << "<PercussionStyleDef schemaVersion=\"" << s.schemaVersion << "\" id=\"" << escape (s.id) << "\" displayName=\""
      << escape (s.displayName) << "\" family=\"" << escape (s.family) << "\"";
    if (! s.description.empty()) x << " description=\"" << escape (s.description) << "\"";
    x << " stepsPerBeat=\"" << (int) s.part.stepsPerBeat << "\">\n";
    for (const auto& lane : s.part.lanes) writeLane (x, lane, "  ");
    for (const auto& m : s.part.meters)
    {
        x << "  <Meter num=\"" << (int) m.sig.first << "\" den=\"" << (int) m.sig.second << "\">\n";
        for (const auto& lane : m.lanes) writeLane (x, lane, "    ");
        x << "  </Meter>\n";
    }
    if (! s.part.fill.empty())
    {
        x << "  <Fill>\n";
        for (const auto& lane : s.part.fill) writeLane (x, lane, "    ");
        x << "  </Fill>\n";
    }
    for (const auto& sp : s.suggestedPersonas) x << "  <SuggestedPersona id=\"" << escape (sp) << "\"/>\n";
    x << "</PercussionStyleDef>\n";
    return x.str();
}

} // namespace dp
