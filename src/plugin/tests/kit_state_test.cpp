// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The kit editor's processor side, in process (no editor window): the kit in
// effect, the project state, the saved user kits, and the composition that
// follows the kit.

#include "PluginProcessor.h"
#include "Localisation.h"
#include "ProcessorInternal.h"
#include "SampleFiles.h"
#include "dp_model/catalog.hpp"
#include "dp_model/kit_edit.hpp"
#include "dp_model/notes.hpp"
#include "dp_model/patch.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <set>
#include <thread>

using namespace dp::plug;

namespace
{
using Proc = DrumPersonaProcessor;

/**
 * The kit ids the library knows.
 * @return their ids.
 */
juce::StringArray kitIdsNow() { return Proc::kitIds(); }

/**
 * Every piece named in the analysis JSON of the whole song.
 * @param proc the processor.
 * @return the set of piece names played.
 */
std::set<juce::String> piecesPlayed (Proc& proc)
{
    std::set<juce::String> out;
    const auto json = juce::JSON::parse (proc.describeSongJson());
    for (const auto& part : *json["partsData"].getArray())
        for (const auto& bar : *part["barsData"].getArray())
            for (const auto& ev : *bar["events"].getArray()) out.insert (ev["piece"].toString());
    return out;
}

/**
 * Every piece the analysis JSON plays, the song's final hit included.
 * @param proc the processor.
 * @return the set of piece names played.
 */
std::set<juce::String> piecesPlayedWithEnding (Proc& proc)
{
    auto out = piecesPlayed (proc);
    const auto json = juce::JSON::parse (proc.describeSongJson());
    for (const auto& ev : *json["ending"].getArray()) out.insert (ev["piece"].toString());
    return out;
}

/**
 * A processor's project state, as a host would store it.
 * @param p the processor.
 * @return the bytes.
 */
juce::MemoryBlock stateOf (Proc& p)
{
    juce::MemoryBlock block;
    p.getStateInformation (block);
    return block;
}
} // namespace

TEST_CASE ("a fresh processor plays its kit as loaded, unmodified", "[kit][processor]")
{
    Proc proc;
    CHECK_FALSE (proc.kitModified());
    CHECK (dp::sameKitContent (proc.effectiveKit(), proc.baseKit()));
    CHECK (proc.baseKit().id == proc.drums().loadedKit.toStdString());
}

TEST_CASE ("retouching the kit changes what is played and marks it modified", "[kit][processor]")
{
    Proc proc;
    REQUIRE (dp::padState (proc.effectiveKit(), dp::Piece::Kick) == dp::PadState::Active);
    REQUIRE (proc.editKit ([] (dp::KitDef& k) { dp::mutePad (k, dp::Piece::Kick); }));
    CHECK (proc.kitModified());
    CHECK (dp::padState (proc.effectiveKit(), dp::Piece::Kick) == dp::PadState::Muted);
    CHECK_FALSE (proc.kitPieceMask().test (dp::Piece::Kick));

    proc.revertKit();
    CHECK_FALSE (proc.kitModified());
    CHECK (dp::padState (proc.effectiveKit(), dp::Piece::Kick) == dp::PadState::Active);
}

TEST_CASE ("the composition follows the kit, the analysis JSON and the export included", "[kit][processor]")
{
    Proc proc;
    const auto before = piecesPlayed (proc);
    REQUIRE (before.count ("Kick") == 1);

    REQUIRE (proc.editKit ([] (dp::KitDef& k) { dp::mutePad (k, dp::Piece::Kick); }));
    // The worker recomposes asynchronously; the export composes on demand.
    const auto after = piecesPlayed (proc);
    CHECK (after.count ("Kick") == 0);
    CHECK (after.count ("Snare") == 1);

    // The 2nd kick has no pad on the Standard kit: with no route it is the kick's.
    CHECK (after.count ("Kick2") == 0);
}

TEST_CASE ("the pads the song strikes are the pieces the analysis plays, the kit's mutes included",
           "[kit][processor][mixer]")
{
    Proc proc;
    const auto names = [] (const std::bitset<dp::kNumPieces>& pads) {
        std::set<juce::String> out;
        for (int i = 0; i < dp::kNumPieces; ++i)
            if (pads.test ((std::size_t) i)) out.insert (juce::String (std::string (dp::toString ((dp::Piece) i))));
        return out;
    };
    CHECK (names (proc.songPads()) == piecesPlayedWithEnding (proc));
    CHECK (proc.songPads().test ((std::size_t) dp::Piece::Kick));

    REQUIRE (proc.editKit ([] (dp::KitDef& k) { dp::mutePad (k, dp::Piece::Kick); }));
    CHECK_FALSE (proc.songPads().test ((std::size_t) dp::Piece::Kick)); // a muted pad is never struck
    CHECK (names (proc.songPads()) == piecesPlayedWithEnding (proc));
}

TEST_CASE ("a kit cannot be retouched while the host plays", "[kit][processor][transport]")
{
    Proc proc;
    proc.playing_.store (true);
    CHECK_FALSE (proc.editKit ([] (dp::KitDef& k) { dp::mutePad (k, dp::Piece::Kick); }));
    CHECK_FALSE (proc.kitModified());
    // But another kit can be loaded: it plays from the next bars.
    const auto before = proc.drums().loadedKit;
    for (const auto& id : DrumPersonaProcessor::kitIds())
        if (id != before)
        {
            proc.setKit (id);
            break;
        }
    CHECK (proc.drums().loadedKit != before);
    proc.playing_.store (false);
    CHECK (proc.editKit ([] (dp::KitDef& k) { dp::mutePad (k, dp::Piece::Kick); }));
}

TEST_CASE ("the retouches are saved in the project and restored", "[kit][processor][state]")
{
    Proc a;
    REQUIRE (a.editKit ([] (dp::KitDef& k) {
        dp::mutePad (k, dp::Piece::Kick2);
        dp::setPadNote (k, dp::Piece::FloorTom, 90);
        dp::setPadLabel (k, dp::Piece::FloorTom, "Taiko");
        std::vector<dp::Piece> reset;
        dp::redirectPad (k, dp::Piece::HighMidTom, dp::Piece::FloorTom, reset);
    }));
    const auto state = stateOf (a);

    Proc b;
    CHECK_FALSE (b.kitModified());
    b.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (b.kitModified());
    CHECK (dp::sameKitContent (b.effectiveKit(), a.effectiveKit()));
    CHECK (b.drums().loadedKit == a.drums().loadedKit);
    CHECK (dp::padRedirectTarget (b.effectiveKit(), dp::Piece::HighMidTom) == dp::Piece::FloorTom);

    // Loading an unmodified state into a modified instance drops the retouches.
    Proc c;
    const auto clean = stateOf (c);
    b.setStateInformation (clean.getData(), (int) clean.getSize());
    CHECK_FALSE (b.kitModified());
}

TEST_CASE ("a kit's choke groups are saved in the project and restored", "[kit][processor][state][choke]")
{
    Proc a;
    REQUIRE (a.editKit ([] (dp::KitDef& k) {
        const auto g = dp::addChokeGroup (k, dp::Piece::OpenHat);
        dp::setChokeMember (k, *g, dp::Piece::Crash1, true);
        dp::setChokeFade (k, *g, 60.0f);
        dp::setChokeCutsItself (k, *g, true);
    }));
    CHECK (a.kitModified());
    const auto state = stateOf (a);

    Proc b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    const auto groups = b.effectiveKit().chokeGroups;
    REQUIRE (groups.size() == 1);
    CHECK (groups[0].pieces == std::vector<dp::Piece>{ dp::Piece::OpenHat, dp::Piece::Crash1 });
    CHECK (groups[0].fadeMs == Catch::Approx (60.0f));
    CHECK (groups[0].cutsItself);
}

TEST_CASE ("choosing another kit drops the retouches to the previous one", "[kit][processor]")
{
    Proc proc;
    REQUIRE (proc.editKit ([] (dp::KitDef& k) { dp::mutePad (k, dp::Piece::Kick); }));
    const auto other = [&] {
        for (const auto& id : kitIdsNow())
            if (id != proc.drums().loadedKit) return id;
        return juce::String();
    }();
    REQUIRE (other.isNotEmpty());
    proc.setKit (other);
    CHECK (proc.drums().loadedKit == other);
    CHECK_FALSE (proc.kitModified());
}

TEST_CASE ("a project whose kit is gone plays the default kit and says so once", "[kit][processor][state]")
{
    Proc a;
    auto tree = a.apvts.copyState();
    tree.setProperty ("dp_kit", "zzzzzzzz", nullptr); // no such kit
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), block);

    Proc b;
    const auto defaultKit = b.drums().loadedKit;
    b.setStateInformation (block.getData(), (int) block.getSize());
    CHECK (b.drums().loadedKit == defaultKit);
    CHECK (b.takeLoadNotices().size() == 1);
    CHECK (b.takeLoadNotices().isEmpty()); // once
}

TEST_CASE ("a project whose style, drummer, percussion style or MIDI map is gone says so and keeps their ids",
           "[processor][state]")
{
    Proc a;
    auto tree = a.apvts.copyState();
    tree.setProperty ("dp_style", "zzzzzzz1", nullptr); // none of these exist here
    tree.setProperty ("dp_persona", "zzzzzzz2", nullptr);
    tree.setProperty ("dp_bridge", "zzzzzzz3", nullptr);
    tree.setProperty ("dp_percussionStyle", "zzzzzzz4", nullptr);
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), block);

    Proc b;
    const auto style = b.loadedStyle;
    b.setStateInformation (block.getData(), (int) block.getSize());
    CHECK (b.loadedStyle == style); // something plays
    CHECK (b.takeLoadNotices().size() == 4);

    // Saving keeps the missing ids, so the project finds them once the files are back.
    const auto saved = juce::AudioProcessor::getXmlFromBinary (stateOf (b).getData(), (int) stateOf (b).getSize());
    REQUIRE (saved != nullptr);
    CHECK (saved->getStringAttribute ("dp_style") == "zzzzzzz1");
    CHECK (saved->getStringAttribute ("dp_persona") == "zzzzzzz2");
    CHECK (saved->getStringAttribute ("dp_bridge") == "zzzzzzz3");
    CHECK (saved->getStringAttribute ("dp_percussionStyle") == "zzzzzzz4");

    // Choosing a style lets the missing one go.
    b.setStyle (style);
    const auto after = juce::AudioProcessor::getXmlFromBinary (stateOf (b).getData(), (int) stateOf (b).getSize());
    REQUIRE (after != nullptr);
    CHECK (after->getStringAttribute ("dp_style") == style);
    CHECK (after->getStringAttribute ("dp_persona") == "zzzzzzz2");
}

TEST_CASE ("a state given off the message thread is applied on it, and saved meanwhile", "[processor][state]")
{
    Proc a;
    a.setPartReps (0, 7); // a recognisable song
    const auto block = stateOf (a);

    Proc b;
    REQUIRE (b.structure_.at (0)->reps != 7);
    std::thread host ([&] { b.setStateInformation (block.getData(), (int) block.getSize()); });
    host.join();
    CHECK (b.structure_.at (0)->reps != 7); // not touched from the host's thread
    // A save before it is applied returns the project as given, not the old song.
    const auto pending = juce::AudioProcessor::getXmlFromBinary (stateOf (b).getData(), (int) stateOf (b).getSize());
    REQUIRE (pending != nullptr);
    CHECK (pending->getStringAttribute ("dp_structure") == juce::String (dp::serializeStructure (a.structure_)));

    // Applied by an async message: poll, as a loaded CI runner may take longer than a desktop.
    for (int waited = 0; waited < 3000 && b.structure_.at (0)->reps != 7; waited += 10)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    CHECK (b.structure_.at (0)->reps == 7); // applied on the message thread
}

TEST_CASE ("a save from the host's thread gives the song as the message thread last kept it", "[processor][state]")
{
    Proc a;
    a.noteSongChanges(); // the editor's first look: no change yet
    a.setPartReps (0, 7);
    a.noteSongChanges(); // the change, noticed on the message thread
    a.setPartReps (0, 5); // not noticed yet
    juce::MemoryBlock saved;
    std::thread host ([&] { a.getStateInformation (saved); }); // reads no song from this thread
    host.join();
    const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
    REQUIRE (xml != nullptr);
    a.setPartReps (0, 7);
    CHECK (xml->getStringAttribute ("dp_structure") == juce::String (dp::serializeStructure (a.structure_)));
    CHECK (xml->getStringAttribute ("dp_kit") == a.drums().loadedKit);
}

TEST_CASE ("save as new kit makes a user kit with a fresh id; a shipped kit is never overwritten",
           "[kit][processor][save]")
{
    Proc proc;
    const auto shippedId = proc.drums().loadedKit;
    const auto shippedKits = kitIdsNow();
    CHECK_FALSE (proc.loadedKitIsUser());
    CHECK (proc.saveKit() == Proc::KitSaveResult::NotYourKit); // never over a shipped kit
    CHECK (proc.saveKitAsNew ("   ") == Proc::KitSaveResult::NoName);

    REQUIRE (proc.editKit ([] (dp::KitDef& k) {
        dp::mutePad (k, dp::Piece::Kick2);
        dp::setPadLabel (k, dp::Piece::Snare, "Snare Taiko");
    }));
    REQUIRE (proc.saveKitAsNew ("My Test Kit") == Proc::KitSaveResult::Ok);

    CHECK (proc.drums().loadedKit != shippedId);
    CHECK_FALSE (shippedKits.contains (proc.drums().loadedKit)); // a fresh id
    CHECK (proc.loadedKitIsUser());
    CHECK_FALSE (proc.kitModified());                   // the retouches are now the kit
    CHECK (kitIdsNow().contains (proc.drums().loadedKit));
    CHECK (Proc::kitLabel (proc.drums().loadedKit).startsWith ("My Test Kit"));

    // The shipped kit is untouched.
    auto shipped = dp::loadKitXml (assetXml (shippedId, "kits"));
    REQUIRE (std::holds_alternative<dp::KitDef> (shipped));
    CHECK (dp::findKitPiece (std::get<dp::KitDef> (shipped), dp::Piece::Snare)->label.empty());

    // Edit it again and save over it ("Save"): a fresh processor loads the edit.
    const auto userId = proc.drums().loadedKit;
    REQUIRE (proc.editKit ([] (dp::KitDef& k) { dp::setPadLabel (k, dp::Piece::Snare, "Changed"); }));
    CHECK (proc.saveKit() == Proc::KitSaveResult::Ok);
    CHECK_FALSE (proc.kitModified());
    Proc other;
    other.setKit (userId);
    CHECK (dp::findKitPiece (other.effectiveKit(), dp::Piece::Snare)->label == "Changed");

    // Deleting it falls back to the default kit; a shipped kit has no file to delete.
    CHECK_FALSE (proc.deleteUserKit (shippedId));
    CHECK (proc.deleteUserKit (userId));
    CHECK (proc.drums().loadedKit == shippedId);
    CHECK_FALSE (kitIdsNow().contains (userId));
}

TEST_CASE ("preferences: global by default, in the project on request, project first", "[prefs][processor]")
{
    Proc a;
    CHECK (a.prefsScope() == Proc::PrefsScope::Global);
    CHECK (a.prefs().middleC == dp::MiddleC::C4);

    dp::Prefs p;
    p.middleC = dp::MiddleC::C3;
    p.notation = dp::Notation::Both;
    REQUIRE (a.setPrefs (p, Proc::PrefsScope::Project));
    CHECK (a.prefsScope() == Proc::PrefsScope::Project);
    CHECK (a.prefs().middleC == dp::MiddleC::C3);

    // The project carries them; another instance, without the project, does not.
    const auto state = stateOf (a);
    Proc other;
    CHECK (other.prefs().middleC == dp::MiddleC::C4);
    other.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (other.prefsScope() == Proc::PrefsScope::Project);
    CHECK (other.prefs().notation == dp::Notation::Both);

    // Saving them globally writes the user file, drops the project's copy, and a
    // new instance reads the file.
    p.middleC = dp::MiddleC::C4;
    p.notation = dp::Notation::Solfege;
    REQUIRE (a.setPrefs (p, Proc::PrefsScope::Global));
    CHECK (a.prefsScope() == Proc::PrefsScope::Global);
    Proc fresh;
    CHECK (fresh.prefs().notation == dp::Notation::Solfege);

    dp::Prefs defaults;
    REQUIRE (a.setPrefs (defaults, Proc::PrefsScope::Global)); // leave the shared test folder as found
}

TEST_CASE ("the note list shows the number, the name and the General MIDI name, translated", "[prefs][processor]")
{
    Proc proc;
    dp::Prefs p; // C4, automatic notation
    REQUIRE (proc.setPrefs (p, Proc::PrefsScope::Project));

    proc.langCode_ = "en";
    CHECK (proc.noteLabel (38) == juce::String::fromUTF8 ("38 \xC2\xB7 D2 \xE2\x80\x94 Acoustic Snare"));
    CHECK (proc.noteLabel (90) == juce::String::fromUTF8 ("90 \xC2\xB7 F#6")); // beyond General MIDI: no GM name

    dp::i18n::applyLanguage ("fr");
    proc.langCode_ = "fr"; // automatic notation: solfege
    CHECK (proc.noteLabel (38)
           == juce::String::fromUTF8 ("38 \xC2\xB7 R\xC3\xA9"
                                      "2 \xE2\x80\x94 Caisse claire acoustique"));

    p.notation = dp::Notation::Both;
    p.middleC = dp::MiddleC::C3;
    REQUIRE (proc.setPrefs (p, Proc::PrefsScope::Project));
    CHECK (proc.noteLabel (60).startsWith (juce::String::fromUTF8 ("60 \xC2\xB7 C3 \xC2\xB7 Do3")));
    dp::i18n::applyLanguage ("en");
}

TEST_CASE ("every General MIDI drum name has a French and a Spanish translation", "[prefs][i18n]")
{
    const juce::String fr (dp::i18n::frenchTable());
    const juce::String es (dp::i18n::spanishTable());
    for (int note = 35; note <= 81; ++note)
    {
        const auto key = "\"" + juce::String (std::string (dp::gmDrumName (note))) + "\" = ";
        INFO ("note " << note << " " << key.toStdString());
        CHECK (fr.contains (key));
        CHECK (es.contains (key));
    }
}

TEST_CASE ("a user file over the size limit is not read, the same file within it is", "[processor][robust]")
{
    // A valid style of our own, then the same one padded past 1 MiB (a comment).
    auto xml = assetXml (Proc::styleIds()[0], "styles");
    REQUIRE (! xml.empty());
    const auto setId = [&xml] (const std::string& id) {
        const auto at = xml.find ("id=\"");
        REQUIRE (at != std::string::npos);
        xml.replace (at + 4, xml.find ('"', at + 4) - (at + 4), id);
    };
    auto dir = userAssetDir ("styles");
    dir.createDirectory();
    setId ("szlmt0k1");
    const auto small = dir.getChildFile ("size_ok.xml");
    REQUIRE (small.replaceWithText (xml));
    setId ("szlmt0k2");
    const auto big = dir.getChildFile ("size_big.xml");
    REQUIRE (big.replaceWithText (xml + "<!-- " + std::string (dp::kMaxFileBytes, 'x') + " -->\n"));
    REQUIRE (big.getSize() > (juce::int64) dp::kMaxFileBytes);

    const auto ids = Proc::styleIds();
    CHECK (ids.contains ("szlmt0k1"));
    CHECK_FALSE (ids.contains ("szlmt0k2"));
    CHECK (readUserFile (big).empty());
    small.deleteFile();
    big.deleteFile();
}

TEST_CASE ("a user asset is known by its root's id, not by the first id=\"...\" in the text", "[processor][robust]")
{
    // A comment before the root mentions another id: the asset is still the one its root names.
    auto xml = assetXml (Proc::styleIds()[0], "styles");
    REQUIRE (! xml.empty());
    const auto at = xml.find ("id=\"");
    xml.replace (at + 4, xml.find ('"', at + 4) - (at + 4), "rootid01");
    const auto root = xml.find ("<StyleDef");
    REQUIRE (root != std::string::npos);
    xml.insert (root, "<!-- copied from id=\"wrongid1\" -->\n");
    auto dir = userAssetDir ("styles");
    dir.createDirectory();
    const auto file = dir.getChildFile ("commented.xml");
    REQUIRE (writeUserFile (file, xml));
    const auto ids = Proc::styleIds();
    CHECK (ids.contains ("rootid01"));
    CHECK_FALSE (ids.contains ("wrongid1"));
    CHECK (userFileForId ("rootid01", "styles") == file);
    file.deleteFile();
}

TEST_CASE ("the theme and the language are preferences: per project or global, project first", "[prefs][processor]")
{
    Proc a;
    CHECK (a.themeName_ == "Green");
    CHECK (a.langCode_ == "en");
    dp::Prefs p;
    p.theme = "Amber";
    p.language = "fr";
    REQUIRE (a.setPrefs (p, Proc::PrefsScope::Project));
    CHECK (a.themeName_ == "Amber");
    CHECK (a.langCode_ == "fr");

    // A project restores its own look; another instance without it keeps the global one.
    const auto state = stateOf (a);
    Proc other;
    CHECK (other.langCode_ == "en");
    other.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (other.themeName_ == "Amber");
    CHECK (other.langCode_ == "fr");

    // Kept globally: a new instance opens in it.
    p.language = "es";
    REQUIRE (a.setPrefs (p, Proc::PrefsScope::Global));
    Proc fresh;
    CHECK (fresh.langCode_ == "es");
    CHECK (fresh.themeName_ == "Amber");

    REQUIRE (a.setPrefs (dp::Prefs{}, Proc::PrefsScope::Global)); // leave the shared test folder as found
}

TEST_CASE ("a MIDI file over 5 MB is refused before it is read", "[processor][robust][import]")
{
    Proc proc;
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp_too_big.mid");
    {
        juce::FileOutputStream out (f);
        REQUIRE (out.openedOk());
        out.setPosition (0);
        out.truncate();
        out.write ("MThd", 4); // looks like a MIDI file, then far too much of it
        const std::vector<char> pad (1u << 20, 0);
        for (int i = 0; i < 6; ++i) out.write (pad.data(), pad.size());
    }
    REQUIRE (f.getSize() > (juce::int64) dp::kMaxMidiBytes);
    CHECK (proc.importMidiFile (f).contains ("too big"));
    juce::Array<juce::File> files{ f };
    const auto outcome = Proc::createPersonaFromMidi (files, "Big");
    CHECK_FALSE (outcome.ok);
    f.deleteFile();
}

namespace
{
/**
 * Write a one-bar drum clip (kick, snare, hats) as a Standard MIDI File.
 * @param file where to write it.
 * @return whether it was written.
 */
bool drumClip (const juce::File& file)
{
    juce::MidiMessageSequence seq;
    for (int i = 0; i < 16; i += 2) seq.addEvent (juce::MidiMessage::noteOn (10, 42, (juce::uint8) 80), i * 240.0);
    seq.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100), 0.0);
    seq.addEvent (juce::MidiMessage::noteOn (10, 38, (juce::uint8) 100), 960.0);
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (960);
    mf.addTrack (seq);
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && mf.writeTo (out);
}
} // namespace

TEST_CASE ("importing a clip to a part gives the part the new style, and says so in the language",
           "[processor][import]")
{
    Proc proc;
    const auto clip = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp_part_clip.mid");
    REQUIRE (drumClip (clip));
    const auto before = Proc::styleIds();

    dp::i18n::applyLanguage ("fr");
    const auto msg = proc.importMidiToPart (0, clip);
    dp::i18n::applyLanguage ("en");
    juce::String newId;
    for (const auto& id : Proc::styleIds())
        if (! before.contains (id)) newId = id;
    REQUIRE (newId.isNotEmpty());
    // The part plays the style just made (its id, not its file name).
    const auto* head = proc.structure_.at (proc.structure_.groupHead (0));
    REQUIRE (head != nullptr);
    CHECK (juce::String (head->styleOverride) == newId);
    CHECK (msg.contains (juce::String::fromUTF8 ("importé et attribué à la partie 1")));

    // A failure is in the language too.
    dp::i18n::applyLanguage ("es");
    const auto bad = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp_not_midi.mid");
    REQUIRE (bad.replaceWithText ("not a midi file"));
    CHECK (proc.importMidiFile (bad) == juce::String::fromUTF8 ("No es un archivo MIDI válido."));
    dp::i18n::applyLanguage ("en");

    clip.deleteFile();
    bad.deleteFile();
    if (auto f = userFileForId (newId, "styles"); f.existsAsFile()) f.deleteFile();
}

TEST_CASE ("a drummer renamed on this computer shows its new name; the project keeps its id", "[names][processor]")
{
    const juce::String proggy ("v2fvs0d7"), terry ("7x5b7bf7");
    const auto mine = juce::String::fromUTF8 ("B\xC3\xA9"
                                              "atrice");
    const auto namesFile = dataRoot().getChildFile ("names.xml");

    REQUIRE (Proc::renamePersona (proggy, "  " + mine + "  ") == Proc::RenameResult::Renamed);
    CHECK (Proc::personaName (proggy) == mine);
    CHECK (Proc::personaLabel (proggy).startsWith (mine + " "));
    CHECK (Proc::originalPersonaName (proggy) == "Proggy");
    CHECK (Proc::originalPersonaName (terry).isEmpty()); // not renamed: nothing to recall
    CHECK (Proc::loadPersonaDef (proggy)->displayName == "Proggy"); // the shipped drummer is untouched
    CHECK (namesFile.existsAsFile());

    // The project stores the id only: another computer shows its own name.
    Proc a;
    a.setPersona (proggy);
    const auto state = stateOf (a);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    REQUIRE (xml != nullptr);
    CHECK_FALSE (xml->toString().contains (mine));
    Proc b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (b.drums().loadedPersona == proggy);

    // Two drummers never show the same name (case aside); a long one is capped.
    CHECK (Proc::renamePersona (terry, "tony") == Proc::RenameResult::Taken);
    CHECK (Proc::renamePersona (terry, mine.toUpperCase()) == Proc::RenameResult::Taken);
    CHECK (Proc::personaName (terry) == "Terry");
    REQUIRE (Proc::renamePersona (terry, juce::String::repeatedString ("x", 80)) == Proc::RenameResult::Renamed);
    CHECK (Proc::personaName (terry).length() == 60);

    // A name written by another instance (another process) is read back.
    REQUIRE (namesFile.replaceWithText ("<Names><Name id=\"v2fvs0d7\" name=\"Zed\"/></Names>"));
    CHECK (Proc::personaName (proggy) == "Zed");
    CHECK (Proc::personaName (terry) == "Terry");

    // A hand-broken file is set aside in the trash, never overwritten.
    REQUIRE (namesFile.replaceWithText ("not xml"));
    REQUIRE (Proc::renamePersona (terry, "Tee") == Proc::RenameResult::Renamed);
    juce::Array<juce::File> trashed;
    dataRoot().getChildFile ("trash").findChildFiles (trashed, juce::File::findFiles, true, "names.xml");
    CHECK (trashed.size() == 1);

    // An empty name, or the shipped one, goes back to the shipped name.
    CHECK (Proc::renamePersona (terry, " ") == Proc::RenameResult::Restored);
    CHECK (Proc::renamePersona (proggy, "Proggy") == Proc::RenameResult::Restored);
    CHECK (Proc::personaName (proggy) == "Proggy");
    CHECK (Proc::originalPersonaName (proggy).isEmpty());

    // A custom drummer is the user's own file: the name is written in it.
    auto custom = *Proc::loadPersonaDef (proggy);
    custom.id = "zz9names";
    custom.displayName = "Mine";
    custom.category = dp::Category::Custom;
    REQUIRE (Proc::saveUserPersona (custom));
    CHECK (Proc::renamePersona ("zz9names", "Ours") == Proc::RenameResult::Renamed);
    CHECK (Proc::loadPersonaDef ("zz9names")->displayName == "Ours");
    CHECK (Proc::originalPersonaName ("zz9names").isEmpty());
    CHECK (Proc::renamePersona ("zz9names", "") == Proc::RenameResult::Failed); // it has no other name
    CHECK (Proc::personaName ("zz9names") == "Ours");
    CHECK (Proc::renamePersona ("nosuchid", "X") == Proc::RenameResult::Failed);

    REQUIRE (Proc::trashUserPersona ("zz9names")); // leave the shared test folder as found
    // One trash for everything, at the root of the data folder: the file lands there, and the
    // user folder has no trash of its own.
    {
        juce::Array<juce::File> moved;
        dataRoot().getChildFile ("trash").findChildFiles (moved, juce::File::findFiles, true, "*.xml");
        bool found = false;
        for (const auto& f : moved) found = found || f.getFileName().contains ("zz9names");
        CHECK (found);
        CHECK_FALSE (dataRoot().getChildFile ("user").getChildFile ("trash").exists());
    }
    namesFile.deleteFile();
}

TEST_CASE ("the data folder is the one dp::dataRootPath names for this system", "[processor][dataroot]")
{
    // The tests point DP_DATA_DIR at a temp folder; the default, without it, is what ships.
    const auto root = defaultDataRoot();
    CHECK (root.getFileName() == "DrumPersona");
    {
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
        const auto expected = dp::dataRootPath (
#if JUCE_MAC
            dp::Os::Mac,
#elif JUCE_WINDOWS
            dp::Os::Windows,
#else
            dp::Os::Linux,
#endif
            { home.toStdString(), juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {}).toStdString(),
              juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {}).toStdString() });
        CHECK (root.getFullPathName().toStdString() == expected);
    }
    // The override still wins (the plug-in tests rely on it), and it is the folder in use here.
    CHECK (dataRoot().getFullPathName()
           == juce::File (juce::SystemStats::getEnvironmentVariable ("DP_DATA_DIR", root.getFullPathName()))
                  .getFullPathName());
}

TEST_CASE ("half time is set on a part's link group, saved with the project, refused on a locked part",
           "[processor][halftime]")
{
    Proc a;
    REQUIRE (a.structure_.size() >= 3);
    a.setPartHalfTime (1, true);
    CHECK (a.structure_.at (a.structure_.groupHead (1))->halfTime);
    CHECK_FALSE (a.structure_.at (0)->halfTime);

    const auto state = stateOf (a);
    Proc b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (b.structure_.at (b.structure_.groupHead (1))->halfTime);

    a.setPartLocked (2, true);
    a.setPartHalfTime (2, true); // a locked part keeps its notes
    CHECK_FALSE (a.structure_.at (a.structure_.groupHead (2))->halfTime);
}

TEST_CASE ("moods: the song's and each part's are set, listed, saved with the project, refused on a locked part",
           "[processor][mood]")
{
    // A user drummer with a song mood and a section mood.
    auto pe = *Proc::loadPersonaDef (Proc::personaIds()[0]);
    pe.id = "zz9moods";
    pe.displayName = "Moody";
    pe.category = dp::Category::Custom;
    pe.moods.clear();
    dp::Mood lift;
    lift.id = "m1ftm1ft";
    lift.name = "Fills"; // a shipped word: shown translated
    lift.densityScale = 1.2f;
    dp::Mood chorus;
    chorus.id = "chchchch";
    chorus.section = dp::SectionKind::Chorus;
    chorus.powerBias = 0.1f;
    pe.moods = { lift, chorus };
    REQUIRE (Proc::saveUserPersona (pe));

    Proc a;
    a.setPersona ("zz9moods");
    REQUIRE (a.drums().loadedPersona == "zz9moods");
    // Only the song moods are listed: a section mood plays by itself.
    const auto choices = a.songMoodChoices();
    REQUIRE (choices.size() == 1);
    CHECK (choices[0].id == "m1ftm1ft");
    CHECK (choices[0].label == juce::translate ("Fills"));
    CHECK (a.partMoodChoices (0).size() == 1);

    a.setSongMood ("m1ftm1ft");
    CHECK (a.songMood() == "m1ftm1ft");
    REQUIRE (a.structure_.size() >= 3);
    a.setPartMood (1, juce::String (dp::kNoMood));
    a.setPartSectionMood (1, false);
    const auto* head = a.structure_.at (a.structure_.groupHead (1));
    CHECK (head->moodOverride == dp::kNoMood);
    CHECK_FALSE (head->sectionMood);

    const auto state = stateOf (a);
    Proc b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (b.drums().loadedPersona == "zz9moods");
    CHECK (b.songMood() == "m1ftm1ft");
    CHECK (b.structure_.at (b.structure_.groupHead (1))->moodOverride == dp::kNoMood);
    CHECK_FALSE (b.structure_.at (b.structure_.groupHead (1))->sectionMood);

    a.setPartLocked (2, true);
    a.setPartMood (2, "m1ftm1ft"); // a locked part keeps its notes
    a.setPartSectionMood (2, false);
    CHECK (a.structure_.at (a.structure_.groupHead (2))->moodOverride.empty());
    CHECK (a.structure_.at (a.structure_.groupHead (2))->sectionMood);

    // A project without a song mood plays Normal.
    Proc c;
    CHECK (c.songMood().isEmpty());
    REQUIRE (Proc::trashUserPersona ("zz9moods")); // leave the shared test folder as found
}

TEST_CASE ("a part's power is set on its link group, saved, bounded, refused on a locked part",
           "[processor][partpower]")
{
    Proc a;
    REQUIRE (a.structure_.size() >= 3);
    a.setPartPowerOffset (1, 0.2f);
    CHECK (a.structure_.at (a.structure_.groupHead (1))->powerOffset == Catch::Approx (0.2f));
    a.setPartPowerOffset (0, -3.0f);
    CHECK (a.structure_.at (0)->powerOffset == Catch::Approx (-0.5f));

    const auto state = stateOf (a);
    Proc b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (b.structure_.at (b.structure_.groupHead (1))->powerOffset == Catch::Approx (0.2f));

    a.setPartLocked (2, true);
    a.setPartPowerOffset (2, 0.4f); // a locked part keeps its notes
    CHECK (a.structure_.at (a.structure_.groupHead (2))->powerOffset == Catch::Approx (0.0f));
}

TEST_CASE ("a user patch file joins the library by its id, like any other asset", "[patch][processor]")
{
    auto dir = userAssetDir ("patches");
    REQUIRE (dir.createDirectory());
    const auto file = dir.getChildFile ("my-kick.xml"); // the file name is free; the id is the identity
    REQUIRE (file.replaceWithText ("<PatchDef schemaVersion=\"1\" id=\"zz9patch\" displayName=\"Mine\" "
                                   "engine=\"fm\" model=\"dx7\" category=\"Kick\"/>"));

    CHECK (assetIds ("patches").contains ("zz9patch"));
    auto r = dp::loadPatchXml (assetXml ("zz9patch", "patches"));
    REQUIRE (std::holds_alternative<dp::PatchDef> (r));
    CHECK (std::get<dp::PatchDef> (r).displayName == "Mine");

    CHECK (file.deleteFile());
    CHECK_FALSE (assetIds ("patches").contains ("zz9patch")); // gone with its file
}

TEST_CASE ("a song's MIDI imports its drums only, in the meter it plays in, not a pickup bar's", "[processor][import]")
{
    // A whole song: a bass on channel 1 (notes 40-60 would read as toms and congas), the drums on
    // channel 10, a 1/4 pickup bar before eight bars of 4/4.
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (1, 4), 0.0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 480.0);
    for (int bar = 0; bar < 8; ++bar)
    {
        const double t = 480.0 + bar * 1920.0;
        seq.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100), t);
        seq.addEvent (juce::MidiMessage::noteOn (10, 38, (juce::uint8) 100), t + 960.0);
        for (int n = 0; n < 4; ++n)
            seq.addEvent (juce::MidiMessage::noteOn (1, 45 + n * 3, (juce::uint8) 90), t + n * 480.0);
    }
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (480);
    mf.addTrack (seq);
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp_song.mid");
    {
        f.deleteFile();
        juce::FileOutputStream out (f);
        REQUIRE (mf.writeTo (out));
    }
    const auto r = Proc::importMidiStyle (f);
    REQUIRE (r.id.isNotEmpty());
    auto loaded = dp::loadStyleXml (dp::plug::assetXml (r.id, "styles"));
    REQUIRE (std::holds_alternative<dp::StyleDef> (loaded));
    const auto& s = std::get<dp::StyleDef> (loaded);
    CHECK (s.timeSignature == std::make_pair (std::uint8_t (4), std::uint8_t (4)));
    for (const auto& lane : s.lanes)
    {
        INFO (dp::toString (lane.piece));
        CHECK ((lane.piece == dp::Piece::Kick || lane.piece == dp::Piece::Snare)); // no bass note read as a drum
    }
    dp::plug::userFileForId (r.id, "styles").deleteFile();
    f.deleteFile();
}

TEST_CASE ("the analysis report names the kit the song plays through", "[kit][processor]")
{
    Proc proc;
    const auto json = juce::JSON::parse (proc.describeSongJson());
    const auto kit = proc.effectiveKit();
    CHECK (json["kit"].toString() == juce::String::fromUTF8 (kit.displayName.c_str()));
    CHECK (json["kitId"].toString() == proc.drums().loadedKit);
    CHECK ((bool) json["kitModified"] == proc.kitModified());
    // The styles by their names, as a person reads them, next to their ids.
    proc.setStyle ("ensbgk7x"); // Gospel Shout
    const auto again = juce::JSON::parse (proc.describeSongJson());
    CHECK (again["globalStyleName"].toString() == "Gospel Shout");
    for (const auto& part : *again["partsData"].getArray())
    {
        CHECK (part["styleName"].toString().isNotEmpty());
        CHECK (part["styleFamily"].toString().isNotEmpty());
    }
}

TEST_CASE ("Nour plays a full part through Buskmans Holiday as the catalogue installs it",
           "[kit][processor][slots][.soundfont-file]")
{
    // Hidden: needs the real file (DP_BUSKMANS_SF2), the way the Kit Library installs it.
    const auto path = juce::SystemStats::getEnvironmentVariable ("DP_BUSKMANS_SF2", {});
    if (path.isEmpty()) SKIP ("set DP_BUSKMANS_SF2 to Buskmans_Holiday.sf2");
    std::string idx (BinaryData::drumpersonakitsindex_xml, (std::size_t) BinaryData::drumpersonakitsindex_xmlSize);
    const auto cat = dp::readCatalog (idx);
    REQUIRE (cat.catalog.has_value());
    const auto it = std::find_if (cat.catalog->kits.begin(), cat.catalog->kits.end(),
                                  [] (const auto& k) { return k.id == "f7sdamnv"; });
    REQUIRE (it != cat.catalog->kits.end());
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    const auto r = proc.importSoundFont (juce::File (path), &*it);
    REQUIRE (r.kitIds.size() == 1);
    proc.setKit (r.kitIds[0]);
    proc.setPersona ("52q5qyq1"); // Nour
    proc.setStyle ("ensbgk7x");   // Gospel Shout
    const auto played = piecesPlayed (proc);
    CHECK (played.count ("HandDrum1Bass") == 1); // the doum on the cajón
    CHECK (played.count ("HandDrum1Open") == 1); // the tek
    CHECK (played.count ("Tambourine") == 1);
    CHECK (played.count ("Kick") == 0);
    proc.deleteUserKit (r.kitIds[0]);
}

TEST_CASE ("a part's own percussion style plays there instead of the song's; the project keeps it",
           "[processor][percussion][parts]")
{
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    proc.setKit ("yjd6rmv6");     // Full GM
    proc.setStyle ("ensbgk7x");   // Gospel Shout
    proc.setPersona ("vbn8y052"); // Percu: the song plays its son clave
    REQUIRE (piecesPlayed (proc).count ("Claves") == 1);
    for (std::size_t i = 0; i < proc.structure_.size(); ++i) proc.setPartPercussionStyle (i, "d7wk4n1h"); // Maqsum
    auto played = piecesPlayed (proc);
    CHECK (played.count ("Tambourine") == 1);
    CHECK (played.count ("Claves") == 0);

    const auto saved = stateOf (proc);
    Proc reopened;
    reopened.setStateInformation (saved.getData(), (int) saved.getSize());
    REQUIRE (reopened.structure_.size() > 0);
    CHECK (reopened.structure_.resolvePercussionStyleOverride (0) == "d7wk4n1h");
    reopened.setKit ("yjd6rmv6");
    CHECK (piecesPlayed (reopened).count ("Claves") == 0);
}

TEST_CASE ("a percussionist plays the percussion style chosen apart from the drum style; the project keeps it",
           "[processor][percussion]")
{
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    proc.setKit ("yjd6rmv6");     // Full GM: every General MIDI piece has a pad
    proc.setStyle ("ensbgk7x");   // Gospel Shout: the drum style it plays along with
    proc.setPersona ("vbn8y052"); // Percu
    // None chosen: the style that stars it plays (its son clave), and the choice stays open.
    CHECK (proc.drums().loadedPercussionStyle.isEmpty());
    CHECK (proc.effectivePercussionStyle() == "c5mq2t8z");
    auto played = piecesPlayed (proc);
    CHECK (played.count ("Claves") == 1);
    CHECK (played.count ("Kick") == 0);

    // Another rhythm, same player: the darbuka's.
    proc.setPercussionStyle ("d7wk4n1h"); // Maqsum and Baladi
    CHECK (proc.effectivePercussionStyle() == "d7wk4n1h");
    played = piecesPlayed (proc);
    CHECK (played.count ("Tambourine") == 1); // its riq (the darbuka has no pad on this kit: congas)
    CHECK (played.count ("Claves") == 0);

    // A reopened project plays it again.
    const auto saved = stateOf (proc);
    Proc reopened;
    reopened.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK (reopened.drums().loadedPercussionStyle == "d7wk4n1h");
    reopened.setKit ("yjd6rmv6");
    const auto again = piecesPlayed (reopened);
    CHECK (again.count ("Claves") == 0); // the darbuka's rhythm, not the son's
    CHECK (again.count ("Tambourine") == 1);

    // A drummer has no percussion style.
    proc.setPersona ("7wgvytbq"); // Marge
    CHECK (proc.effectivePercussionStyle().isEmpty());

    // The picker: grouped by family, each style labelled with its family, stars for its players.
    bool found = false;
    for (const auto& [family, ids] : DrumPersonaProcessor::percussionStyleGroups())
        if (ids.contains ("d7wk4n1h"))
        {
            CHECK (family == "Middle Eastern");
            found = true;
        }
    CHECK (found);
    CHECK (DrumPersonaProcessor::percussionStyleLabel ("d7wk4n1h").startsWith ("Maqsum and Baladi"));
    CHECK (DrumPersonaProcessor::percussionistsOf ("d7wk4n1h").contains ("52q5qyq1")); // Nour
}

TEST_CASE ("the Bar Lab's view holds the sticks the song plays: brushes in a brush style",
           "[processor][barlab][sticks]")
{
    Proc proc;
    proc.setStyle ("a4dx8gvt"); // Brush Swing
    bool snare = false;
    for (const auto& view : proc.barsForView (LayerId::Drums, 0, 4))
        for (const auto& e : view.bar.groove)
            if (e.piece == dp::Piece::Snare && e.articulation != dp::Articulation::Grace)
            {
                snare = true;
                // The kit has no brush sound: the plain stroke, as the song plays it (same velocity).
                CHECK (e.articulation == dp::Articulation::Single);
            }
    CHECK (snare);
    // Through a kit that sounds its brush apart, the view keeps the brush, as playback does.
    REQUIRE (proc.editKit ([] (dp::KitDef& k) {
        for (auto& pad : k.pieces)
            if (pad.piece == dp::Piece::Snare) pad.articulations = { { dp::Articulation::Brush, 70, {} } };
    }));
    bool brushed = false;
    for (const auto& view : proc.barsForView (LayerId::Drums, 0, 4))
        for (const auto& e : view.bar.groove)
            brushed = brushed || (e.piece == dp::Piece::Snare && e.articulation == dp::Articulation::Brush);
    CHECK (brushed);
}

TEST_CASE ("a real SFZ kit installs as the Kit Library installs it: every piece the index names plays",
           "[kit][processor][sfz][.sfz-file]")
{
    // Hidden: needs a real kit. DP_SFZ_KIT_ZIP: its release archive; DP_SFZ_KIT_INDEX: the index that
    // names it; DP_SFZ_KIT_ID: its id in that index. Unpacked and imported as the Kit Library does.
    const auto zip = juce::SystemStats::getEnvironmentVariable ("DP_SFZ_KIT_ZIP", {});
    const auto index = juce::SystemStats::getEnvironmentVariable ("DP_SFZ_KIT_INDEX", {});
    const auto id = juce::SystemStats::getEnvironmentVariable ("DP_SFZ_KIT_ID", {}).toStdString();
    if (zip.isEmpty() || index.isEmpty() || id.empty()) SKIP ("set DP_SFZ_KIT_ZIP, DP_SFZ_KIT_INDEX and DP_SFZ_KIT_ID");
    const auto cat = dp::readCatalog (juce::File (index).loadFileAsString().toStdString());
    REQUIRE (cat.catalog.has_value());
    const auto it =
        std::find_if (cat.catalog->kits.begin(), cat.catalog->kits.end(), [&id] (const auto& k) { return k.id == id; });
    REQUIRE (it != cat.catalog->kits.end());
    REQUIRE (it->format == dp::CatalogFormat::Sfz);
    const auto unpacked = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-real-sfz");
    unpacked.deleteRecursively();
    REQUIRE (dp::plug::extractKitArchive (juce::File (zip), unpacked).isEmpty());
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    const auto r = proc.importSfz (unpacked.getChildFile (juce::String::fromUTF8 (it->sfzPath.c_str())), &*it);
    unpacked.deleteRecursively();
    INFO (r.error);
    REQUIRE (r.kitIds.size() == 1);
    for (const auto& w : r.warnings) UNSCOPED_INFO ("not played: " << w);
    proc.setKit (r.kitIds[0]);
    const auto kit = proc.effectiveKit();
    CHECK (kit.kind == (it->percussion ? dp::KitKind::PercussionOnly : dp::KitKind::DrumPerc));
    for (const auto& [piece, key] : it->keys)
    {
        INFO (dp::toString (piece) << " on key " << key);
        const auto* pad = dp::findKitPiece (kit, piece);
        if (key < 0)
        {
            CHECK (pad == nullptr); // the index says this piece has no sound here
            continue;
        }
        REQUIRE (pad != nullptr);
        CHECK_FALSE (pad->voicePatch.empty());
        for (const auto& [p, label] : it->labels)
            if (p == piece) CHECK (pad->label == label);
        // Struck alone in a fresh processor: it sounds.
        Proc one;
        one.prepareToPlay (48000.0, 512);
        one.setKit (r.kitIds[0]);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        one.auditionPiece ((int) piece);
        one.processBlock (audio, midi);
        CHECK (audio.getMagnitude (0, 0, 512) > 0.0f);
    }
    proc.deleteUserKit (r.kitIds[0]);
}

TEST_CASE ("the Bar Lab sees what plays: the bar of the song, in its meter, with its fills", "[processor][barlab]")
{
    Proc proc;
    const auto total = proc.structure_.totalBars();
    REQUIRE (total > 4);
    const auto view = proc.barsForView (LayerId::Drums, 0, total);
    REQUIRE (view.size() == total);
    bool fill = false;
    for (std::uint64_t b = 0; b < total; ++b)
    {
        const auto& v = view[(std::size_t) b];
        CHECK (v.sigNum == 4);
        CHECK (v.sigDen == 4);
        CHECK (v.ticksPerBar == 16);
        // A bar is the same seen alone or in a run: the view never depends on its window.
        const auto alone = proc.barsForView (LayerId::Drums, b, 1);
        REQUIRE (alone.size() == 1);
        REQUIRE (alone[0].bar.groove.size() == v.bar.groove.size());
        for (std::size_t k = 0; k < v.bar.groove.size(); ++k)
        {
            CHECK (alone[0].bar.groove[k].tick == v.bar.groove[k].tick);
            CHECK (alone[0].bar.groove[k].piece == v.bar.groove[k].piece);
            CHECK (alone[0].bar.groove[k].velocity == v.bar.groove[k].velocity);
        }
        if (v.bar.isFill)
        {
            fill = true;
            CHECK (std::any_of (v.bar.groove.begin(), v.bar.groove.end(),
                                [] (const dp::Event& e) { return e.origin == dp::NoteOrigin::Fill; }));
        }
    }
    CHECK (fill); // the old preview never showed a fill
    CHECK (proc.barsForView (LayerId::Drums, total + 8, 1).size() == 1); // past the song: the ending, then silence
}

TEST_CASE ("the user's notes play where the Bar Lab shows them, undo and redo, and save with the project",
           "[processor][barlab][edits]")
{
    Proc proc;
    const auto key = *dp::editKey (proc.structure_, 3, dp::EditScope::Bar);
    const auto mine = [] (const Proc& p, std::uint64_t bar) {
        const auto view = p.barsForView (LayerId::Drums, bar, 1);
        return std::count_if (view.front().bar.locked.begin(), view.front().bar.locked.end(), [] (const dp::Event& e) {
            return e.tick == 5 && e.piece == dp::Piece::Snare && e.velocity == 77;
        });
    };
    proc.editBarNotes (LayerId::Drums, "Add a note",
                       [&] (dp::BarEdits& e) { dp::setNoteEdit (e, key, dp::NoteEdit{ 5, dp::Piece::Snare, 77 }); });
    CHECK (mine (proc, 3) == 1);
    CHECK (mine (proc, 2) == 0);
    CHECK (proc.canUndoBarNotes());
    CHECK (proc.barNotesUndoText() == "Add a note");
    proc.editBarNotes (LayerId::Drums, "Nothing", [] (dp::BarEdits&) {}); // no change: nothing kept
    CHECK (proc.barNotesUndoText() == "Add a note");

    proc.undoBarNotes();
    CHECK (mine (proc, 3) == 0);
    CHECK (proc.canRedoBarNotes());
    proc.redoBarNotes();
    CHECK (mine (proc, 3) == 1);
    CHECK (proc.barEdits (LayerId::Percussion).empty()); // the drums' notes only

    juce::MemoryBlock state;
    proc.getStateInformation (state);
    Proc other;
    other.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (other.barEdits (LayerId::Drums) == proc.barEdits (LayerId::Drums));
    CHECK (mine (other, 3) == 1);
    CHECK_FALSE (other.canUndoBarNotes()); // a project starts its own history
}

TEST_CASE ("a drummer's label and suggested kit are the same cached or not, and follow the library",
           "[processor][persona][cache]")
{
    const auto ids = Proc::personaIds();
    REQUIRE (ids.size() > 20);
    for (const auto& id : ids)
    {
        INFO (id);
        const auto fresh = Proc::computeKitSuggestions (id); // read from the files, no cache
        const auto cached = Proc::kitSuggestionsFor (id);
        REQUIRE (cached.size() == fresh.size());
        juce::String expected;
        for (std::size_t i = 0; i < fresh.size(); ++i)
        {
            CHECK (cached[i].id == fresh[i].id);
            CHECK (cached[i].installed == fresh[i].installed);
            CHECK (cached[i].name == fresh[i].name);
            if (expected.isEmpty() && fresh[i].installed) expected = fresh[i].id;
        }
        if (expected.isEmpty())
            if (const auto def = Proc::loadPersonaDef (id); def && def->recommendedKit)
                expected = juce::String (*def->recommendedKit);
        CHECK (Proc::suggestedKitOf (id) == expected);
        CHECK (Proc::personaLabel (id) == Proc::personaLabel (id)); // asking twice changes nothing
    }

    // A drummer added, changed and taken out: the labels follow, never an old answer.
    auto mine = *Proc::loadPersonaDef (ids[0]);
    mine.id = "zz9cache";
    mine.displayName = "Cachey";
    mine.category = dp::Category::Custom;
    mine.menuDesc = "first words";
    REQUIRE (Proc::saveUserPersona (mine));
    CHECK (Proc::personaIds().contains ("zz9cache"));
    CHECK (Proc::personaLabel ("zz9cache").contains ("first words"));
    mine.menuDesc = "second words, a little longer";
    REQUIRE (Proc::saveUserPersona (mine));
    CHECK (Proc::personaLabel ("zz9cache").contains ("second words"));
    CHECK_FALSE (Proc::personaLabel ("zz9cache").contains ("first words"));
    REQUIRE (Proc::trashUserPersona ("zz9cache")); // leave the shared test folder as found
    CHECK_FALSE (Proc::personaIds().contains ("zz9cache"));
    CHECK (Proc::personaLabel ("zz9cache") == "zz9cache"); // gone: its id, as for any unknown one
    CHECK (Proc::kitSuggestionsFor ("zz9cache").empty());
}

TEST_CASE ("a drummer's suggestions are read from the files once, until the library changes",
           "[processor][persona][cache]")
{
    const auto ids = Proc::personaIds();
    for (const auto& id : ids) (void) Proc::personaLabel (id); // fills the cache
    const int reads = Proc::kitSuggestionReads();
    for (int again = 0; again < 3; ++again)
        for (const auto& id : ids)
        {
            (void) Proc::personaLabel (id);
            (void) Proc::suggestedKitOf (id);
            (void) Proc::kitSuggestionsFor (id);
        }
    CHECK (Proc::kitSuggestionReads() == reads); // nothing read again

    // A drummer saved: the library changed, so the suggestions are read again (and only then).
    auto mine = *Proc::loadPersonaDef (ids[0]);
    mine.id = "zz9reads";
    mine.displayName = "Reads";
    mine.category = dp::Category::Custom;
    REQUIRE (Proc::saveUserPersona (mine));
    (void) Proc::personaLabel (ids[0]);
    CHECK (Proc::kitSuggestionReads() == reads + 1);
    (void) Proc::personaLabel (ids[1]);
    CHECK (Proc::kitSuggestionReads() == reads + 2); // each drummer on its first ask
    (void) Proc::personaLabel (ids[0]);
    CHECK (Proc::kitSuggestionReads() == reads + 2);
    REQUIRE (Proc::trashUserPersona ("zz9reads")); // leave the shared test folder as found
}

namespace
{
/** Every label of the five categories the pickers list, read once each. */
juce::StringArray allLabels()
{
    juce::StringArray out;
    for (const auto& id : assetIds ("styles")) out.add (Proc::styleLabel (id));
    for (const auto& id : assetIds ("kits")) out.add (Proc::kitLabel (id));
    for (const auto& id : assetIds ("bridges")) out.add (Proc::bridgeLabel (id));
    for (const auto& id : assetIds ("percussion")) out.add (Proc::percussionStyleLabel (id));
    for (const auto& id : assetIds ("layouts")) out.add (Proc::layoutLabel (id));
    for (const auto& id : assetIds ("personas")) out.add (Proc::personaLabel (id));
    return out;
}
} // namespace

TEST_CASE ("sorting a list by label looks at each folder a few times, not once per item", "[processor][labels][cache]")
{
    const auto ids = Proc::personaIds();
    REQUIRE (ids.size() > 20);
    for (const auto& id : ids) (void) Proc::personaLabel (id); // the cache is full: what is left is the folders
    const int scans = assetScanCount().load();
    (void) Proc::personaIds();
    (void) Proc::styleIds();
    (void) Proc::personaGroups();
    const int used = assetScanCount().load() - scans;
    INFO (used << " folder scans for " << ids.size() << " drummers");
    CHECK (used < 40); // six folders at most per call; it was six or more for every label

    // A scope ends with its call: a file saved afterwards is seen at once.
    auto mine = *Proc::loadPersonaDef (ids[0]);
    mine.id = "zz9scan";
    mine.displayName = "Scan";
    mine.category = dp::Category::Custom;
    REQUIRE (Proc::saveUserPersona (mine));
    CHECK (Proc::personaIds().contains ("zz9scan"));
    REQUIRE (Proc::trashUserPersona ("zz9scan"));
    CHECK_FALSE (Proc::personaIds().contains ("zz9scan"));
}

TEST_CASE ("a label is the same cached or not, and the files are read once until they change",
           "[processor][labels][cache]")
{
    // The cache answers what the file says: the style's and the bridge's labels, rebuilt here from the parse.
    for (const auto& id : assetIds ("styles"))
    {
        INFO (id);
        auto r = dp::loadStyleXml (assetXml (id, "styles"));
        const auto* s = std::get_if<dp::StyleDef> (&r);
        REQUIRE (s != nullptr);
        const juce::String name = s->displayName.empty() ? id : juce::String (s->displayName);
        CHECK (Proc::styleLabel (id)
               == (s->family.empty() ? name
                                     : name + juce::String::fromUTF8 (" \xE2\x80\x94 ") + juce::String (s->family)));
    }
    for (const auto& id : assetIds ("bridges"))
    {
        auto r = dp::loadBridgeXml (assetXml (id, "bridges"));
        const auto* b = std::get_if<dp::BridgeDef> (&r);
        REQUIRE (b != nullptr);
        CHECK (Proc::bridgeLabel (id) == (b->displayName.empty() ? id : juce::String (b->displayName)));
    }

    const auto first = allLabels();
    REQUIRE (first.size() > 100);
    const int parses = assetParseCount().load();
    for (int again = 0; again < 3; ++again) CHECK (allLabels() == first);
    CHECK (assetParseCount().load() == parses); // nothing parsed again
    for (const auto& id : assetIds ("styles")) (void) Proc::styleGroups(), (void) Proc::styleLabel (id);
    CHECK (assetParseCount().load() == parses); // the groups ask for no file either

    // A style of the user's, changed and taken out: the label follows the file.
    auto mine = dp::loadStyleXml (assetXml (assetIds ("styles")[0], "styles"));
    REQUIRE (std::holds_alternative<dp::StyleDef> (mine));
    auto def = std::get<dp::StyleDef> (mine);
    def.id = "zz9labels";
    def.displayName = "Alpha";
    def.family.clear();
    const auto file = userAssetDir ("styles").getChildFile ("zz9labels.xml");
    userAssetDir ("styles").createDirectory();
    REQUIRE (writeUserFile (file, dp::styleToXml (def)));
    CHECK (Proc::styleLabel ("zz9labels") == "Alpha");
    const int afterFirst = assetParseCount().load();
    CHECK (Proc::styleLabel ("zz9labels") == "Alpha");
    CHECK (assetParseCount().load() == afterFirst);
    def.displayName = "Beta, a little longer";
    REQUIRE (writeUserFile (file, dp::styleToXml (def)));
    CHECK (Proc::styleLabel ("zz9labels") == "Beta, a little longer");
    CHECK (assetParseCount().load() == afterFirst + 1); // that one file, and only it
    REQUIRE (file.deleteFile()); // leave the shared test folder as found
    CHECK (Proc::styleLabel ("zz9labels") == "zz9labels"); // gone: its id
}
