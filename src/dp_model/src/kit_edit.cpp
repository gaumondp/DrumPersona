// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/kit_edit.hpp"
#include "dp_model/tree.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>
#include <tuple>

namespace dp
{
namespace
{
void dropPad (KitDef& kit, Piece p)
{
    kit.pieces.erase (
        std::remove_if (kit.pieces.begin(), kit.pieces.end(), [&] (const KitPiece& k) { return k.piece == p; }),
        kit.pieces.end());
}

/** Redirects that pointed at `p` (no longer a valid target): erased, listed. */
std::vector<Piece> freeRoutesTo (KitDef& kit, Piece p)
{
    std::vector<Piece> freed;
    for (const auto& r : kit.routes)
        if (r.mode == PadRouteMode::Redirect && r.to == p) freed.push_back (r.piece);
    kit.routes.erase (
        std::remove_if (kit.routes.begin(), kit.routes.end(),
                        [&] (const PadRoute& r) { return r.mode == PadRouteMode::Redirect && r.to == p; }),
        kit.routes.end());
    return freed;
}

using PadKey = std::tuple<int, int, std::string, std::string, std::string, long>;

/** A pad as a comparable tuple: its piece, note, label, sound, its strokes with another stick, its tune. */
PadKey padKey (const KitPiece& k)
{
    std::string arts;
    for (const auto& a : k.articulations)
        arts += std::string (toString (a.articulation)) + ":" + std::to_string (a.note) + ":" + a.voicePatch + ";";
    return { static_cast<int> (k.piece),     static_cast<int> (k.gmNote), k.label, k.voicePatch, arts,
             std::lround (k.tune * 10000.0f) };
}

std::tuple<int, int, int> routeKey (const PadRoute& r)
{
    return { static_cast<int> (r.piece), static_cast<int> (r.mode),
             r.mode == PadRouteMode::Redirect ? static_cast<int> (r.to) : 0 };
}
} // namespace

const KitPiece* findKitPiece (const KitDef& kit, Piece p)
{
    for (const auto& k : kit.pieces)
        if (k.piece == p) return &k;
    return nullptr;
}

const KitArticulation* findKitArticulation (const KitDef& kit, Piece p, Articulation a)
{
    if (const auto* pad = findKitPiece (kit, p))
        for (const auto& k : pad->articulations)
            if (k.articulation == a) return &k;
    return nullptr;
}

std::set<Piece> kitActivePieces (const KitDef& kit)
{
    std::set<Piece> out;
    for (const auto& k : kit.pieces) out.insert (k.piece);
    return out;
}

PadState padState (const KitDef& kit, Piece p)
{
    if (findKitPiece (kit, p) != nullptr) return PadState::Active;
    for (const auto& r : kit.routes)
        if (r.piece == p) return r.mode == PadRouteMode::Muted ? PadState::Muted : PadState::Redirect;
    return PadState::Auto;
}

std::optional<Piece> padRedirectTarget (const KitDef& kit, Piece p)
{
    for (const auto& r : kit.routes)
        if (r.piece == p && r.mode == PadRouteMode::Redirect) return r.to;
    return std::nullopt;
}

std::vector<Piece> activatePad (KitDef& kit, Piece p)
{
    kit.routes.erase (
        std::remove_if (kit.routes.begin(), kit.routes.end(), [&] (const PadRoute& r) { return r.piece == p; }),
        kit.routes.end());
    if (findKitPiece (kit, p) == nullptr) kit.pieces.push_back (KitPiece (p, gmNote (p)));
    return {};
}

std::vector<Piece> removePad (KitDef& kit, Piece p)
{
    dropPad (kit, p);
    kit.routes.erase (
        std::remove_if (kit.routes.begin(), kit.routes.end(), [&] (const PadRoute& r) { return r.piece == p; }),
        kit.routes.end());
    return freeRoutesTo (kit, p);
}

std::vector<Piece> mutePad (KitDef& kit, Piece p)
{
    auto freed = removePad (kit, p);
    kit.routes.push_back ({ p, PadRouteMode::Muted, p });
    return freed;
}

bool redirectPad (KitDef& kit, Piece from, Piece to, std::vector<Piece>& reset)
{
    if (from == to || findKitPiece (kit, to) == nullptr) return false;
    reset = removePad (kit, from);
    kit.routes.push_back ({ from, PadRouteMode::Redirect, to });
    return true;
}

void setPadNote (KitDef& kit, Piece p, int note)
{
    for (auto& k : kit.pieces)
        if (k.piece == p) k.gmNote = static_cast<std::uint8_t> (std::clamp (note, 0, 127));
}

void setPadLabel (KitDef& kit, Piece p, std::string label)
{
    if (label.size() > kMaxPadLabel) label.resize (kMaxPadLabel);
    for (auto& k : kit.pieces)
        if (k.piece == p)
        {
            k.label = std::move (label);
            break; // one pad per piece
        }
}

std::optional<std::size_t> addChokeGroup (KitDef& kit, Piece first)
{
    if (kit.chokeGroups.size() >= kMaxKitChokeGroups) return std::nullopt;
    kit.chokeGroups.push_back (KitChokeGroup{ { first }, false, kDefaultChokeFadeMs });
    return kit.chokeGroups.size() - 1;
}

void setChokeMember (KitDef& kit, std::size_t group, Piece p, bool member)
{
    if (group >= kit.chokeGroups.size()) return;
    auto& ps = kit.chokeGroups[group].pieces;
    ps.erase (std::remove (ps.begin(), ps.end(), p), ps.end());
    if (member) ps.push_back (p);
}

std::vector<std::size_t> chokeGroupsOf (const KitDef& kit, Piece p)
{
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < kit.chokeGroups.size(); ++i)
    {
        const auto& ps = kit.chokeGroups[i].pieces;
        if (std::find (ps.begin(), ps.end(), p) != ps.end()) out.push_back (i);
    }
    return out;
}

void setChokeCutter (KitDef& kit, std::size_t group, Piece p, bool cutter)
{
    if (group >= kit.chokeGroups.size()) return;
    auto& ps = kit.chokeGroups[group].cutBy;
    ps.erase (std::remove (ps.begin(), ps.end(), p), ps.end());
    if (cutter) ps.push_back (p);
}

void setChokeFade (KitDef& kit, std::size_t group, float fadeMs)
{
    if (group >= kit.chokeGroups.size()) return;
    kit.chokeGroups[group].fadeMs =
        std::isfinite (fadeMs) ? std::clamp (fadeMs, kMinChokeFadeMs, kMaxChokeFadeMs) : kDefaultChokeFadeMs;
}

void setChokeCutsItself (KitDef& kit, std::size_t group, bool cutsItself)
{
    if (group < kit.chokeGroups.size()) kit.chokeGroups[group].cutsItself = cutsItself;
}

void removeChokeGroup (KitDef& kit, std::size_t group)
{
    if (group < kit.chokeGroups.size()) kit.chokeGroups.erase (kit.chokeGroups.begin() + (std::ptrdiff_t) group);
}

std::vector<Piece> sanitizeKit (KitDef& kit)
{
    std::vector<KitPiece> pads;
    for (auto k : kit.pieces)
    {
        if (std::any_of (pads.begin(), pads.end(), [&] (const KitPiece& q) { return q.piece == k.piece; })) continue;
        k.gmNote = std::min<std::uint8_t> (k.gmNote, 127);
        if (k.label.size() > kMaxPadLabel) k.label.resize (kMaxPadLabel);
        pads.push_back (std::move (k));
    }
    kit.pieces = std::move (pads);

    std::vector<PadRoute> routes;
    std::vector<Piece> dropped;
    for (const auto& r : kit.routes)
    {
        const bool dup =
            std::any_of (routes.begin(), routes.end(), [&] (const PadRoute& q) { return q.piece == r.piece; });
        const bool onActive = findKitPiece (kit, r.piece) != nullptr;
        const bool badTarget =
            r.mode == PadRouteMode::Redirect && (r.to == r.piece || findKitPiece (kit, r.to) == nullptr);
        if (dup || onActive || badTarget)
            dropped.push_back (r.piece);
        else
            routes.push_back (r);
    }
    kit.routes = std::move (routes);

    // A choke group names each piece once, fades within range, and cuts something.
    std::vector<KitChokeGroup> groups;
    const auto onceEach = [] (std::vector<Piece>& ps) {
        std::vector<Piece> once;
        for (const auto p : ps)
            if (std::find (once.begin(), once.end(), p) == once.end()) once.push_back (p);
        ps = std::move (once);
    };
    for (auto g : kit.chokeGroups)
    {
        onceEach (g.pieces);
        onceEach (g.cutBy);
        g.fadeMs =
            std::isfinite (g.fadeMs) ? std::clamp (g.fadeMs, kMinChokeFadeMs, kMaxChokeFadeMs) : kDefaultChokeFadeMs;
        // A group of one is kept: the editor builds a group a piece at a time.
        if (groups.size() < kMaxKitChokeGroups && ! g.pieces.empty()) groups.push_back (std::move (g));
    }
    kit.chokeGroups = std::move (groups);
    return dropped;
}

bool sameKitContent (const KitDef& a, const KitDef& b)
{
    std::vector<PadKey> pa, pb;
    for (const auto& k : a.pieces) pa.push_back (padKey (k));
    for (const auto& k : b.pieces) pb.push_back (padKey (k));
    std::sort (pa.begin(), pa.end());
    std::sort (pb.begin(), pb.end());
    if (pa != pb) return false;

    std::vector<std::tuple<int, int, int>> ra, rb;
    for (const auto& r : a.routes) ra.push_back (routeKey (r));
    for (const auto& r : b.routes) rb.push_back (routeKey (r));
    std::sort (ra.begin(), ra.end());
    std::sort (rb.begin(), rb.end());
    if (ra != rb) return false;

    // Choke groups, whatever their order or the order of their pieces.
    const auto groupKeys = [] (const KitDef& k) {
        const auto sorted = [] (const std::vector<Piece>& in) {
            std::vector<int> ps;
            ps.reserve (in.size());
            for (const auto p : in) ps.push_back (static_cast<int> (p));
            std::sort (ps.begin(), ps.end());
            return ps;
        };
        std::vector<std::tuple<std::vector<int>, std::vector<int>, bool, float>> keys;
        keys.reserve (k.chokeGroups.size());
        for (const auto& g : k.chokeGroups)
            keys.emplace_back (sorted (g.pieces), sorted (g.cutBy), g.cutsItself, g.fadeMs);
        std::sort (keys.begin(), keys.end());
        return keys;
    };
    return groupKeys (a) == groupKeys (b);
}

std::vector<KitGroup> groupKits (const std::vector<KitEntry>& entries)
{
    std::map<std::string, std::vector<std::string>> byGenre;
    // By source file, SoundFont and SFZ together: drums, then percussion only.
    // shortcut: a .sf2 and an .sfz of the same file name share one sub-menu; tell them apart if it happens.
    std::map<std::string, std::vector<std::string>> drums, percussion;
    std::vector<std::string> custom, midiOnly;
    for (const auto& e : entries)
    {
        if (e.isUser)
        {
            if (e.kit->genre == kSoundFontGenre || e.kit->genre == kSfzGenre)
                (e.kit->kind == KitKind::PercussionOnly ? percussion : drums)[e.kit->origin.file].push_back (e.id);
            else
                custom.push_back (e.id);
        }
        else if (! e.kit->hasSound())
            midiOnly.push_back (e.id);
        else
            byGenre[e.kit->genre].push_back (e.id);
    }
    std::vector<KitGroup> out;
    out.reserve (drums.size() + percussion.size() + byGenre.size() + 2);
    for (const auto& [parent, files] :
         { std::pair{ kDrumSamplesKitGroup, &drums }, std::pair{ kPercussionSamplesKitGroup, &percussion } })
        for (auto& [file, ids] : *files)
            out.push_back ({ file.empty() ? std::string (parent) : std::string (parent) + kKitSubGroupSeparator + file,
                             std::move (ids) });
    for (auto& [genre, ids] : byGenre) out.push_back ({ genre, std::move (ids) });
    if (! custom.empty()) out.push_back ({ kUserKitGroup, std::move (custom) });
    if (! midiOnly.empty()) out.push_back ({ kMidiOnlyKitGroup, std::move (midiOnly) });
    return out;
}

std::string kitToXml (const KitDef& kit)
{
    std::ostringstream x;
    x << "<KitDef schemaVersion=\"" << kit.schemaVersion << "\" id=\"" << escape (kit.id) << "\" displayName=\""
      << escape (kit.displayName) << "\" kind=\"" << toString (kit.kind) << "\"";
    if (! kit.genre.empty()) x << " genre=\"" << escape (kit.genre) << "\"";
    const auto& o = kit.origin;
    for (const auto& [name, value] :
         { std::pair{ "catalogId", &o.catalogId }, std::pair{ "author", &o.author }, std::pair{ "licence", &o.licence },
           std::pair{ "source", &o.source }, std::pair{ "sha256", &o.sha256 }, std::pair{ "file", &o.file },
           std::pair{ "map", &o.map } })
        if (! value->empty()) x << " " << name << "=\"" << escape (*value) << "\"";
    x << ">\n";
    for (const auto& k : kit.pieces)
    {
        x << "  <KitPiece piece=\"" << toString (k.piece) << "\" gmNote=\"" << static_cast<int> (k.gmNote) << "\"";
        if (! k.label.empty()) x << " label=\"" << escape (k.label) << "\"";
        if (std::abs (k.tune - 0.5f) > 1e-4f) x << " tune=\"" << k.tune << "\"";
        if (k.voicePatch.empty() && k.articulations.empty())
        {
            x << "/>\n";
            continue;
        }
        x << ">";
        if (! k.voicePatch.empty()) x << "<Voice patch=\"" << escape (k.voicePatch) << "\"/>";
        for (const auto& a : k.articulations)
        {
            x << "<Articulation name=\"" << toString (a.articulation) << "\" note=\"" << static_cast<int> (a.note)
              << "\"";
            if (! a.voicePatch.empty()) x << " patch=\"" << escape (a.voicePatch) << "\"";
            x << "/>";
        }
        x << "</KitPiece>\n";
    }
    for (const auto& r : kit.routes)
    {
        x << "  <PadRoute piece=\"" << toString (r.piece) << "\" mode=\""
          << (r.mode == PadRouteMode::Muted ? "Muted" : "Redirect") << "\"";
        if (r.mode == PadRouteMode::Redirect) x << " to=\"" << toString (r.to) << "\"";
        x << "/>\n";
    }
    for (const auto& g : kit.chokeGroups)
    {
        x << "  <ChokeGroup";
        if (g.cutsItself) x << " cutsItself=\"true\"";
        if (std::abs (g.fadeMs - kDefaultChokeFadeMs) > 1e-3f) x << " fadeMs=\"" << g.fadeMs << "\"";
        x << ">";
        for (const auto p : g.pieces) x << "<Piece name=\"" << toString (p) << "\"/>";
        for (const auto p : g.cutBy) x << "<CutBy name=\"" << toString (p) << "\"/>";
        x << "</ChokeGroup>\n";
    }
    x << "</KitDef>\n";
    return x.str();
}

} // namespace dp
