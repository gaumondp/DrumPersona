// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/kit_suggest.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace dp
{
namespace
{
/** A name as a person reads it: whatever the case (ASCII; "Cajón" keeps its ó). */
std::string folded (std::string s)
{
    std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
    return s;
}

/** Whether a kit plays a piece; one that does not say is a General MIDI kit: every piece but the slots. */
bool plays (const KitCandidate& k, Piece p)
{
    if (k.pieces.empty()) return ! isSlotPiece (p);
    return std::find (k.pieces.begin(), k.pieces.end(), p) != k.pieces.end();
}

/** A percussionist's score: the share of its hits the kit plays, plus 0.25 on its instrument. */
float percussionScore (const DrummerNeeds& n, const KitCandidate& k)
{
    float total = 0.0f, played = 0.0f;
    for (const auto& [piece, w] : n.weights)
    {
        total += w;
        if (plays (k, piece)) played += w;
    }
    if (total <= 0.0f) return 0.0f;
    const float coverage = played / total;
    if (coverage < kMinSuggestCoverage) return 0.0f;
    // Its instrument: a pad it plays named as one of the instruments it is written for.
    std::set<std::string> wanted;
    for (const auto& i : n.instruments) wanted.insert (folded (i));
    bool onItsInstrument = false;
    for (const auto& [piece, label] : k.labels)
        if (wanted.count (folded (label))
            && std::any_of (n.weights.begin(), n.weights.end(),
                            [piece = piece] (const auto& w) { return w.first == piece; }))
            onItsInstrument = true;
    return coverage + (onItsInstrument ? 0.25f : 0.0f);
}

/** A drummer's score: the share of its families the kit suits; 0 for a kit that is not a drum set. */
float drumScore (const DrummerNeeds& n, const KitCandidate& k)
{
    if (k.percussionOnly || n.families.empty()) return 0.0f;
    for (const auto p : { Piece::Kick, Piece::Snare, Piece::ClosedHat }) // a drum set has these
        if (! plays (k, p)) return 0.0f;
    int shared = 0;
    for (const auto& f : n.families)
        if (std::find (k.families.begin(), k.families.end(), f) != k.families.end()) ++shared;
    return (float) shared / (float) n.families.size();
}
} // namespace

std::vector<KitSuggestion> suggestKits (const DrummerNeeds& needs, const std::vector<KitCandidate>& kits,
                                        std::size_t most)
{
    struct Ranked
    {
        KitSuggestion s;
        std::size_t order;
    };
    std::vector<Ranked> ranked;
    std::set<std::string> sources;
    for (std::size_t i = 0; i < kits.size(); ++i)
    {
        const auto& k = kits[i];
        const float score = needs.percussionist ? percussionScore (needs, k) : drumScore (needs, k);
        if (score <= 0.0f) continue;
        if (! k.source.empty() && ! sources.insert (k.source).second) continue; // the file is suggested already
        ranked.push_back ({ { k.id, k.installed, score }, i });
    }
    std::stable_sort (ranked.begin(), ranked.end(), [] (const Ranked& a, const Ranked& b) {
        if (a.s.score != b.s.score) return a.s.score > b.s.score;
        if (a.s.installed != b.s.installed) return a.s.installed;
        return a.order < b.order;
    });
    std::vector<KitSuggestion> out;
    for (std::size_t i = 0; i < ranked.size() && i < most; ++i) out.push_back (ranked[i].s);
    return out;
}

} // namespace dp
