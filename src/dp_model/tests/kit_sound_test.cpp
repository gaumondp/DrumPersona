// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A kit that makes its own sound: which pads have a voice, the genre a sound
// kit is filed under, and how the kit picker groups kits. Pure model, no JUCE.

#include "dp_model/io.hpp"
#include "dp_model/kit_edit.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

using namespace dp;

namespace
{
const char* const kSoundKit = "<KitDef schemaVersion=\"1\" id=\"s1\" displayName=\"Snap\" kind=\"DrumOnly\" "
                              "genre=\"Dance\">"
                              "<KitPiece piece=\"Kick\" gmNote=\"36\"><Voice patch=\"k7m2p9x4\"/></KitPiece>"
                              "<KitPiece piece=\"Snare\" gmNote=\"38\"/>"
                              "</KitDef>";

KitDef load (const std::string& xml)
{
    auto r = loadKitXml (xml);
    REQUIRE (std::holds_alternative<KitDef> (r));
    return std::get<KitDef> (r);
}
} // namespace

TEST_CASE ("a pad with a voice makes its kit a sound kit; a pad without stays MIDI only", "[kit][sound]")
{
    const auto kit = load (kSoundKit);
    CHECK (kit.genre == "Dance");
    CHECK (findKitPiece (kit, Piece::Kick)->voicePatch == "k7m2p9x4");
    CHECK (findKitPiece (kit, Piece::Snare)->voicePatch.empty());
    CHECK (kit.hasSound()); // one voice is enough: the snare is MIDI only in this kit

    auto midiOnly = load ("<KitDef schemaVersion=\"1\" id=\"m1\" displayName=\"M\">"
                          "<KitPiece piece=\"Kick\" gmNote=\"36\"/></KitDef>");
    CHECK_FALSE (midiOnly.hasSound());
    CHECK (midiOnly.genre.empty());
}

TEST_CASE ("a sound kit must say its genre; a Voice without a patch id is refused", "[kit][sound]")
{
    auto noGenre =
        loadKitXml ("<KitDef schemaVersion=\"1\" id=\"s2\" displayName=\"S\">"
                    "<KitPiece piece=\"Kick\" gmNote=\"36\"><Voice patch=\"k7m2p9x4\"/></KitPiece></KitDef>");
    REQUIRE (std::holds_alternative<LoadError> (noGenre));
    CHECK (std::get<LoadError> (noGenre).kind == LoadError::Kind::MissingField);

    auto noPatch = loadKitXml ("<KitDef schemaVersion=\"1\" id=\"s3\" displayName=\"S\" genre=\"Dance\">"
                               "<KitPiece piece=\"Kick\" gmNote=\"36\"><Voice/></KitPiece></KitDef>");
    REQUIRE (std::holds_alternative<LoadError> (noPatch));
    CHECK (std::get<LoadError> (noPatch).kind == LoadError::Kind::MissingField);
}

TEST_CASE ("genre and voices survive kitToXml", "[kit][sound]")
{
    const auto kit = load (kSoundKit);
    const auto again = load (kitToXml (kit));
    CHECK (again.genre == "Dance");
    CHECK (findKitPiece (again, Piece::Kick)->voicePatch == "k7m2p9x4");
    CHECK (findKitPiece (again, Piece::Snare)->voicePatch.empty());
}

TEST_CASE ("a pad may play its brush and mallet strokes on a note and a sound of their own", "[kit][articulation]")
{
    const auto kit = load ("<KitDef schemaVersion=\"1\" id=\"a1\" displayName=\"A\" genre=\"Jazz\">"
                           "<KitPiece piece=\"Snare\" gmNote=\"38\"><Voice patch=\"sn\"/>"
                           "<Articulation name=\"Brush\" note=\"70\" patch=\"br\"/></KitPiece>"
                           "<KitPiece piece=\"HighTom\" gmNote=\"50\"><Articulation name=\"Mallet\" note=\"71\"/>"
                           "</KitPiece></KitDef>");
    const auto* snare = findKitPiece (kit, Piece::Snare);
    REQUIRE (snare->articulations.size() == 1);
    CHECK (snare->articulations[0].articulation == Articulation::Brush);
    CHECK (snare->articulations[0].note == 70);
    CHECK (snare->articulations[0].voicePatch == "br");
    CHECK (findKitArticulation (kit, Piece::Snare, Articulation::Brush) == &snare->articulations[0]);
    CHECK (findKitArticulation (kit, Piece::Snare, Articulation::Mallet) == nullptr);
    const auto* mallet = findKitArticulation (kit, Piece::HighTom, Articulation::Mallet);
    REQUIRE (mallet != nullptr);
    CHECK (mallet->voicePatch.empty()); // MIDI only, as a pad can be

    const auto again = load (kitToXml (kit));
    CHECK (findKitArticulation (again, Piece::Snare, Articulation::Brush)->note == 70);
    CHECK (findKitArticulation (again, Piece::Snare, Articulation::Brush)->voicePatch == "br");
    CHECK (findKitPiece (again, Piece::Snare)->voicePatch == "sn");
    CHECK (findKitArticulation (again, Piece::HighTom, Articulation::Mallet)->note == 71);

    // Only the strokes a kit can sound apart: Brush and Mallet, once each, on a note 0 to 127.
    for (const auto* bad : { "<Articulation name=\"Flam\" note=\"70\"/>", "<Articulation name=\"Nope\" note=\"70\"/>",
                             "<Articulation name=\"Brush\" note=\"128\"/>", "<Articulation name=\"Brush\"/>",
                             "<Articulation name=\"Brush\" note=\"70\"/><Articulation name=\"Brush\" note=\"71\"/>" })
    {
        INFO (bad);
        CHECK (std::holds_alternative<LoadError> (loadKitXml (
            std::string (
                "<KitDef schemaVersion=\"1\" id=\"a2\" displayName=\"A\"><KitPiece piece=\"Snare\" gmNote=\"38\">")
            + bad + "</KitPiece></KitDef>")));
    }
}

namespace
{
KitDef sound (const char* genre)
{
    KitDef k;
    k.genre = genre;
    k.pieces = { KitPiece (Piece::Kick, 36) };
    k.pieces[0].voicePatch = "p";
    return k;
}
} // namespace

TEST_CASE ("the picker groups by what a kit is: drum samples, percussion samples, the shipped genres, the user's "
           "own kits, then MIDI only",
           "[kit][sound][groups]")
{
    const KitDef dance = sound ("Dance"), hip = sound ("Hip-hop"), midi, mine = sound ("Dance");
    KitDef sf2 = sound ("SoundFont"), sf2b = sound ("SoundFont");
    sf2.origin.file = "Big Kits";
    sf2b.origin.file = "Another File";
    KitDef sf2Perc = sound ("SoundFont");
    sf2Perc.kind = KitKind::PercussionOnly;
    sf2Perc.origin.file = "Hand Drums";
    const std::vector<KitEntry> entries = { { "a", &hip, false },    { "b", &midi, false },  { "c", &dance, false },
                                            { "d", &mine, true },    { "e", &dance, false }, { "f", &sf2, true },
                                            { "g", &sf2Perc, true }, { "h", &sf2b, true },   { "i", &sf2, true } };
    const auto groups = groupKits (entries);

    const std::string sep (kKitSubGroupSeparator);
    REQUIRE (groups.size() == 7);
    // One sub-menu per sample file, by its name: two files that both have a "Standard" kit stay apart.
    CHECK (groups[0].title == kDrumSamplesKitGroup + sep + "Another File");
    CHECK (groups[0].ids == std::vector<std::string>{ "h" });
    CHECK (groups[1].title == kDrumSamplesKitGroup + sep + "Big Kits");
    CHECK (groups[1].ids == std::vector<std::string>{ "f", "i" }); // the caller's order is kept
    CHECK (groups[2].title == kPercussionSamplesKitGroup + sep + "Hand Drums"); // only percussion
    CHECK (groups[2].ids == std::vector<std::string>{ "g" });
    CHECK (groups[3].title == "Dance"); // the shipped sound kits, by genre
    CHECK (groups[3].ids == std::vector<std::string>{ "c", "e" });
    CHECK (groups[4].title == "Hip-hop");
    CHECK (groups[5].title == kUserKitGroup); // any other user kit, whatever it holds
    CHECK (groups[5].ids == std::vector<std::string>{ "d" });
    CHECK (groups[6].title == kMidiOnlyKitGroup);
    CHECK (groups[6].ids == std::vector<std::string>{ "b" });
}

TEST_CASE ("SoundFont and SFZ kits share the sample groups: by what they hold, not by their format",
           "[kit][sound][groups]")
{
    KitDef sf2 = sound ("SoundFont"), sfz = sound ("SFZ"), tabla = sound ("SFZ"), world = sound ("SoundFont");
    sf2.origin.file = "GeneralUser";
    sfz.origin.file = "Black Pearl";
    tabla.origin.file = "Tabla";
    tabla.kind = KitKind::PercussionOnly;
    world.origin.file = "Hand Drums";
    world.kind = KitKind::PercussionOnly;
    const auto groups =
        groupKits ({ { "t", &tabla, true }, { "s", &sfz, true }, { "f", &sf2, true }, { "w", &world, true } });
    const std::string sep (kKitSubGroupSeparator);
    REQUIRE (groups.size() == 4);
    CHECK (groups[0].title == kDrumSamplesKitGroup + sep + "Black Pearl"); // the files in name order
    CHECK (groups[1].title == kDrumSamplesKitGroup + sep + "GeneralUser");
    CHECK (groups[2].title == kPercussionSamplesKitGroup + sep + "Hand Drums");
    CHECK (groups[3].title == kPercussionSamplesKitGroup + sep + "Tabla");
    CHECK (groups[3].ids == std::vector<std::string>{ "t" });
}

TEST_CASE ("an empty group is not shown", "[kit][sound][groups]")
{
    const KitDef midi;
    const auto groups = groupKits ({ { "b", &midi, false } });
    REQUIRE (groups.size() == 1);
    CHECK (groups[0].title == kMidiOnlyKitGroup);
}

TEST_CASE ("shipped kits: a genre holds at least 2 kits, a sound kit has a genre, a MIDI-only kit has none",
           "[kit][sound][assets]")
{
    std::map<std::string, int> perGenre;
    int seen = 0;
    for (const auto& entry : std::filesystem::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/kits"))
    {
        std::ifstream f (entry.path());
        std::ostringstream s;
        s << f.rdbuf();
        const auto kit = load (s.str());
        ++seen;
        INFO ("kit " << entry.path().filename().string());
        CHECK (kit.hasSound() == ! kit.genre.empty());
        if (kit.hasSound()) ++perGenre[kit.genre];
    }
    CHECK (seen >= 9); // the library is found
    for (const auto& [genre, count] : perGenre)
    {
        INFO ("genre " << genre);
        CHECK (count >= 2); // a sub-menu of one kit is a detour
    }
}
