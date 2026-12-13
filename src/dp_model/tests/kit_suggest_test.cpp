// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Which kits suit a drummer: a percussionist by the pieces it plays and the instruments it is
// written for, a drummer by the style families of the styles that suggest it.

#include "dp_model/kit_suggest.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace dp;

namespace
{
std::vector<std::string> idsOf (const std::vector<KitSuggestion>& s)
{
    std::vector<std::string> out;
    for (const auto& k : s) out.push_back (k.id);
    return out;
}

/** A darbuka player: the doum and the tek on hand drum 1, a riq on the tambourine. */
DrummerNeeds nour()
{
    DrummerNeeds n;
    n.percussionist = true;
    n.weights = { { Piece::HandDrum1Bass, 5.0f }, { Piece::HandDrum1Open, 8.0f }, { Piece::Tambourine, 5.0f } };
    n.instruments = { "Darbuka" };
    return n;
}

KitCandidate perc (const std::string& id, bool installed, std::vector<Piece> pieces, const std::string& hd1Label)
{
    KitCandidate k;
    k.id = id;
    k.installed = installed;
    k.percussionOnly = true;
    k.pieces = std::move (pieces);
    if (! hd1Label.empty()) k.labels = { { Piece::HandDrum1Bass, hd1Label }, { Piece::HandDrum1Open, hd1Label } };
    return k;
}

KitCandidate drums (const std::string& id, bool installed, std::vector<std::string> families,
                    const std::string& source = "")
{
    KitCandidate k;
    k.id = id;
    k.installed = installed;
    k.families = std::move (families);
    k.source = source;
    return k;
}
} // namespace

TEST_CASE ("a percussionist's kits: the share of its hits they play, the instrument it is written for first",
           "[suggest]")
{
    const std::vector<Piece> hd1Tamb{ Piece::HandDrum1Bass, Piece::HandDrum1Open, Piece::Tambourine };
    const std::vector<KitCandidate> kits{
        perc ("tabla", true, { Piece::HandDrum1Bass, Piece::HandDrum1Open }, "Tun"), // no tambourine: 13 of 18
        perc ("busk", true, hd1Tamb, "Cajón"),                                       // all of it, not a darbuka
        perc ("world", true, hd1Tamb, "Darbuka"),                                    // all of it, on a darbuka
        perc ("bells", true, { Piece::Tambourine }, ""),                             // 5 of 18: too little
    };
    const auto s = suggestKits (nour(), kits);
    CHECK (idsOf (s) == std::vector<std::string>{ "world", "busk", "tabla" });
    CHECK (s[0].installed);
    CHECK (s[0].score > s[1].score);
    CHECK (s[1].score > s[2].score);

    // The name is matched as a person reads it: whatever the case.
    auto lower = kits;
    lower[2].labels = { { Piece::HandDrum1Bass, "darbuka" } };
    CHECK (suggestKits (nour(), lower)[0].id == "world");
}

TEST_CASE ("a kit not installed is suggested when it suits better, and an installed one wins a tie", "[suggest]")
{
    const std::vector<Piece> hd1Tamb{ Piece::HandDrum1Bass, Piece::HandDrum1Open, Piece::Tambourine };
    const auto s = suggestKits (nour(),
                                { perc ("busk", true, hd1Tamb, "Cajón"), perc ("world-cat", false, hd1Tamb, "Darbuka"),
                                  perc ("busk-other", false, hd1Tamb, "Cajón") });
    REQUIRE (s.size() == 3);
    CHECK (s[0].id == "world-cat"); // the darbuka, to install
    CHECK_FALSE (s[0].installed);
    CHECK (s[1].id == "busk"); // the same score as busk-other: the installed one first
    CHECK (s[2].id == "busk-other");
}

TEST_CASE ("a drummer's kits: the families of its styles, drum kits only, one per source file", "[suggest]")
{
    DrummerNeeds jazz;
    jazz.families = { "Jazz & Fusion", "Blues & Roots" };
    auto noSnare = drums ("noSnare", true, { "Jazz & Fusion" });
    noSnare.pieces = { Piece::Kick, Piece::ClosedHat, Piece::Ride };
    auto handDrums = drums ("handDrums", true, { "Jazz & Fusion" });
    handDrums.percussionOnly = true;
    const std::vector<KitCandidate> kits{
        drums ("metal", true, { "Metal" }),
        drums ("gm-standard", true, { "Jazz & Fusion" }, "generaluser"),
        drums ("gm-jazz", true, { "Jazz & Fusion" }, "generaluser"), // the same file: one of them is enough
        drums ("bop", false, { "Jazz & Fusion", "Blues & Roots" }),  // both families: first, to install
        noSnare,
        handDrums,
    };
    const auto s = suggestKits (jazz, kits);
    CHECK (idsOf (s) == std::vector<std::string>{ "bop", "gm-standard" });

    DrummerNeeds metal;
    metal.families = { "Polyrhythms" };
    CHECK (suggestKits (metal, kits).empty()); // nothing suits: the caller keeps its own suggestion

    // A family is there once per style that suggests the drummer: the one it plays most weighs most.
    DrummerNeeds mostlyJazz;
    mostlyJazz.families = { "Jazz & Fusion", "Jazz & Fusion", "Jazz & Fusion", "Rock 70s", "Blues & Roots" };
    const auto s2 = suggestKits (
        mostlyJazz,
        { drums ("rock", true, { "Rock 70s", "Blues & Roots" }), drums ("bop", true, { "Jazz & Fusion" }) });
    CHECK (idsOf (s2) == std::vector<std::string>{ "bop", "rock" }); // 3 of 5 against 2 of 5
}

TEST_CASE ("a kit that does not say its pieces is a General MIDI kit: all of General MIDI's, no slot", "[suggest]")
{
    DrummerNeeds bia; // the pandeiro on the tambourine, an agogô, a triangle
    bia.percussionist = true;
    bia.weights = { { Piece::Tambourine, 5.0f }, { Piece::Agogo, 3.0f }, { Piece::Triangle, 2.0f } };
    auto gm = drums ("gm", false, {});
    const auto s = suggestKits (bia, { gm });
    REQUIRE (s.size() == 1);
    CHECK (s[0].score == 1.0f);
    CHECK (suggestKits (nour(), { gm }).empty()); // no hand drum slot in a General MIDI kit
}

TEST_CASE ("at most three suggestions, the best first", "[suggest]")
{
    DrummerNeeds rock;
    rock.families = { "Rock 70s" };
    std::vector<KitCandidate> kits;
    for (const char* id : { "a", "b", "c", "d", "e" }) kits.push_back (drums (id, true, { "Rock 70s" }));
    CHECK (idsOf (suggestKits (rock, kits)) == std::vector<std::string>{ "a", "b", "c" }); // a tie keeps the order
    CHECK (suggestKits (rock, kits, 1).size() == 1);
}
