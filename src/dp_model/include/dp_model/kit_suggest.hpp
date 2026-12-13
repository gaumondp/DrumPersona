// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Which kits suit a drummer, among the kits installed and those of the catalogue. A percussionist
// is suited by the share of its hits a kit plays on a pad of its own (each piece weighed by how
// often it plays it), first by a kit whose pads carry the name of an instrument it is written for
// (Nour: "Darbuka"). A drum-set drummer is suited by a drum kit made for the style families of the
// styles that suggest it (a jazz drummer, a bop kit). Pure model, no JUCE.

#include "dp_model/domain.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace dp
{

/** What a drummer asks of a kit. */
struct DrummerNeeds
{
    bool percussionist{ false };
    std::vector<std::pair<Piece, float>> weights; // a percussionist: how often it plays each piece
    std::vector<std::string> families; // a drummer: the family of each style that suggests it (repeated)
    std::vector<std::string> instruments;         // the pad names it is written for ("Darbuka")
};

/** A kit that could be suggested. */
struct KitCandidate
{
    std::string id;       // an installed kit's id, or a catalogue kit's id when not installed
    bool installed{ false };
    bool percussionOnly{ false };
    std::vector<Piece> pieces; // the pieces it plays; empty: not said (a General MIDI drum kit)
    std::vector<std::pair<Piece, std::string>> labels; // its pads' names
    std::vector<std::string> families;                 // the style families it suits
    std::string source; // the file it comes from: one suggestion per source ("": its own)
};

/** A suggested kit. */
struct KitSuggestion
{
    std::string id;
    bool installed{ false };
    float score{ 0.0f }; // higher suits better
};

/** The least share of a percussionist's hits a kit must play to be suggested. */
inline constexpr float kMinSuggestCoverage = 0.5f;

/**
 * The kits that suit a drummer, the best first; at equal score an installed kit comes first, then
 * the order given.
 * @param needs what the drummer asks.
 * @param kits the candidates: sound kits only, each kit once (a catalogue kit already installed is
 *        given as the installed kit).
 * @param most how many to return.
 * @return the suggestions; empty when no kit suits.
 */
std::vector<KitSuggestion> suggestKits (const DrummerNeeds& needs, const std::vector<KitCandidate>& kits,
                                        std::size_t most = 3);

} // namespace dp
