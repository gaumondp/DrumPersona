// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The kit library: opens on the embedded catalogue without touching the network, reads the
// online one only when asked, installs the checked kits one after the other, and says each
// failure in a sentence, with a report link that carries no personal data.

#include "KitLibrary.h"
#include "KitLibraryWindow.h"
#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "../../dp_synth/tests/test_soundfont.hpp"
#include "dp_model/kit_edit.hpp"
#include "dp_synth/wav.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <map>
#include <sstream>
#include <vector>

using namespace dp;
using namespace dp::plug;

namespace
{
/** A scripted network that counts its calls. */
struct Fake final : HttpClient
{
    std::map<juce::String, std::pair<int, juce::MemoryBlock>> answers;
    std::atomic<int> calls{ 0 };
    HttpReply get (const juce::URL& url) override
    {
        ++calls;
        HttpReply r;
        const auto it = answers.find (url.toString (false));
        if (it == answers.end()) return r;
        r.status = it->second.first;
        r.body = std::make_unique<juce::MemoryInputStream> (it->second.second, true);
        return r;
    }
};

/** Run the message loop until the library is idle. */
void settle (const ui::KitLibrary& lib)
{
    for (int i = 0; i < 500 && lib.busy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20); // the done callback
}

const std::string kAsset = "https://github.com/gaumondp/drumpersona-kits/releases/download/test-1/t.sf2";

void clearCatalogState()
{
    userAssetDir ("catalog").deleteRecursively();
    userAssetDir ("downloads").deleteRecursively();
}
} // namespace

TEST_CASE ("the library opens on the embedded catalogue, with no network", "[kitlib]")
{
    clearCatalogState();
    auto fake = std::make_shared<Fake>();
    DrumPersonaProcessor proc;
    ui::KitLibrary lib (fake, proc);
    CHECK (fake->calls == 0);
    const auto rows = lib.rows();
    REQUIRE (rows.size() >= 9);
    CHECK (rows[0].kit.id == "nemfgz5n");
    CHECK (rows[0].state == KitInstallState::NotInstalled);
}

TEST_CASE ("checking online adds the new kits; offline keeps the list and says so", "[kitlib]")
{
    clearCatalogState();
    auto fake = std::make_shared<Fake>();
    DrumPersonaProcessor proc;
    {
        ui::KitLibrary lib (fake, proc);
        const auto before = lib.rows().size();
        bool done = false;
        lib.checkOnline ([&] { done = true; });
        settle (lib);
        CHECK (done);
        CHECK (lib.rows().size() == before);
        CHECK (lib.statusText().contains ("connection"));

        const std::string index =
            "<KitIndex schemaVersion=\"1\" revision=\"999\"><Collection id=\"t\" name=\"Test\" author=\"A\" "
            "licence=\"CC0-1.0\" source=\"https://example.org/\"><Kit id=\"zzzzzzzz\" name=\"Brand New\" "
            "nature=\"drums\" size=\"10\" sha256=\""
            + std::string (64, 'a') + "\" url=\"" + kAsset + "\"/></Collection></KitIndex>";
        fake->answers[kCatalogOnlineUrl] = { 200, juce::MemoryBlock (index.data(), index.size()) };
        lib.checkOnline ([] {});
        settle (lib);
        const auto rows = lib.rows();
        CHECK (std::any_of (rows.begin(), rows.end(), [] (const auto& r) { return r.kit.id == "zzzzzzzz"; }));
    }
    // The result is kept: the next opening shows it, still without the network.
    const int calls = fake->calls;
    ui::KitLibrary again (fake, proc);
    const auto rows = again.rows();
    CHECK (std::any_of (rows.begin(), rows.end(), [] (const auto& r) { return r.kit.id == "zzzzzzzz"; }));
    CHECK (fake->calls == calls);
    clearCatalogState();
}

TEST_CASE ("installing downloads, verifies and imports each kit; a failure does not stop the others", "[kitlib]")
{
    clearCatalogState();
    const auto bytes = dp::synth::test::testSoundFont();
    juce::MemoryBlock body (bytes.data(), bytes.size());
    auto fake = std::make_shared<Fake>();
    fake->answers[juce::String (kAsset)] = { 200, body };
    DrumPersonaProcessor proc;
    ui::KitLibrary lib (fake, proc);

    CatalogKit good;
    good.id = "tttttttt";
    good.name = "Good Kit";
    good.licence = "CC0-1.0";
    good.url = kAsset;
    good.size = body.getSize();
    good.sha256 = juce::SHA256 (body).toHexString().toStdString();
    auto bad = good;
    bad.id = "uuuuuuuu";
    bad.name = "Bad Kit";
    bad.sha256 = std::string (64, '0');

    lib.install ({ bad, good }, [] {});
    settle (lib);
    const auto& out = lib.outcomes();
    REQUIRE (out.size() == 2);
    CHECK_FALSE (out[0].ok());
    CHECK (out[0].download.error == DownloadError::ChecksumMismatch);
    REQUIRE (out[1].ok());
    CHECK (out[1].kitIds.size() == 1);
    CHECK (lib.statusText().contains ("1 kit installed"));
    CHECK (lib.statusText().contains ("Bad Kit"));
    CHECK (userAssetDir ("downloads").getNumberOfChildFiles (juce::File::findFiles) == 0); // nothing left behind
    const auto installed = DrumPersonaProcessor::installedCatalogKits();
    CHECK (installStateOf (good, installed) == KitInstallState::Installed);
    for (const auto& id : out[1].kitIds) proc.deleteUserKit (id);
    clearCatalogState();
}

TEST_CASE ("installing a kit whose map changed redoes its map, with no download", "[kitlib][map]")
{
    clearCatalogState();
    const auto bytes = dp::synth::test::testSoundFont(); // samples on keys 36, 38, 40
    juce::MemoryBlock body (bytes.data(), bytes.size());
    auto fake = std::make_shared<Fake>();
    fake->answers[juce::String (kAsset)] = { 200, body };
    DrumPersonaProcessor proc;
    ui::KitLibrary lib (fake, proc);
    CatalogKit kit;
    kit.id = "mmmmmmm2";
    kit.name = "Map Kit";
    kit.licence = "CC0-1.0";
    kit.url = kAsset;
    kit.size = body.getSize();
    kit.sha256 = juce::SHA256 (body).toHexString().toStdString();
    lib.install ({ kit }, [] {});
    settle (lib);
    REQUIRE (lib.outcomes().size() == 1);
    REQUIRE (lib.outcomes()[0].ok());
    const auto id = lib.outcomes()[0].kitIds[0];

    kit.keys = { { Piece::Rototom1, 38 } }; // the catalogue's map gains a pad
    CHECK (installStateOf (kit, DrumPersonaProcessor::installedCatalogKits()) == KitInstallState::MapUpdated);
    const int callsBefore = fake->calls;
    lib.install ({ kit }, [] {});
    settle (lib);
    CHECK (fake->calls == callsBefore); // nothing downloaded
    CHECK (lib.statusText().contains ("1 kit map updated"));
    CHECK (installStateOf (kit, DrumPersonaProcessor::installedCatalogKits()) == KitInstallState::Installed);
    const auto r = loadKitXml (assetXml (id, "kits")); // the same kit, one pad more
    REQUIRE (std::holds_alternative<KitDef> (r));
    CHECK (findKitPiece (std::get<KitDef> (r), Piece::Rototom1) != nullptr);
    CHECK (proc.uninstallCatalogKit (kit.id) == 1);
    clearCatalogState();
}

namespace
{
/**
 * A zip archive in memory.
 * @param entries (path in the archive, content).
 * @return the archive's bytes.
 */
juce::MemoryBlock zipOf (const std::vector<std::pair<juce::String, juce::MemoryBlock>>& entries)
{
    juce::ZipFile::Builder b;
    for (const auto& [path, data] : entries)
        b.addEntry (std::make_unique<juce::MemoryInputStream> (data, true), 6, path, juce::Time::getCurrentTime());
    juce::MemoryOutputStream out;
    b.writeToStream (out, nullptr);
    return out.getMemoryBlock();
}

juce::MemoryBlock textBlock (const std::string& s) { return juce::MemoryBlock (s.data(), s.size()); }

/** A one-second WAV at a flat level. */
juce::MemoryBlock flatWav (float value)
{
    std::ostringstream out;
    dp::synth::writeWav16 (out, std::vector<float> (48000, value), 48000);
    return textBlock (out.str());
}

const std::string kZipAsset = "https://github.com/gaumondp/drumpersona-kits/releases/download/test-1/t.zip";
} // namespace

TEST_CASE ("an SFZ kit installs from its archive: unpacked, imported, nothing left behind", "[kitlib][sfz]")
{
    clearCatalogState();
    const auto archive = zipOf ({ { "Tabla/Tabla.sfz",
                                    textBlock ("<control> default_path=Samples/\n"
                                               "<region> key=36 sample=dayan.wav\n") },
                                  { "Tabla/Samples/dayan.wav", flatWav (0.3f) } });
    auto fake = std::make_shared<Fake>();
    fake->answers[juce::String (kZipAsset)] = { 200, archive };
    DrumPersonaProcessor proc;
    ui::KitLibrary lib (fake, proc);
    CatalogKit kit;
    kit.id = "t4b1a5zz";
    kit.name = "Tabla";
    kit.licence = "CC0-1.0";
    kit.format = CatalogFormat::Sfz;
    kit.sfzPath = "Tabla/Tabla.sfz";
    kit.url = kZipAsset;
    kit.size = archive.getSize();
    kit.sha256 = juce::SHA256 (archive).toHexString().toStdString();
    lib.install ({ kit }, [] {});
    settle (lib);
    REQUIRE (lib.outcomes().size() == 1);
    INFO (lib.outcomes()[0].importError);
    REQUIRE (lib.outcomes()[0].ok());
    CHECK (lib.statusText().contains (TRANS (dp::kPercussionSamplesKitGroup))); // where the kit list files it
    CHECK (userAssetDir ("downloads").getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
    const auto installed = DrumPersonaProcessor::installedCatalogKits();
    CHECK (installStateOf (kit, installed) == KitInstallState::Installed);
    CHECK (proc.uninstallCatalogKit (kit.id) == 1);
    clearCatalogState();
}

TEST_CASE ("a cancelled unpack stops between files: a window closing waits for no whole archive", "[kitlib][sfz]")
{
    const auto archive = zipOf ({ { "Kit/kit.sfz", textBlock ("<region> key=36 sample=a.wav\n") },
                                  { "Kit/a.wav", flatWav (0.3f) },
                                  { "Kit/b.wav", flatWav (0.2f) } });
    const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
    const auto zip = tmp.getChildFile ("dp-test-cancel.zip");
    REQUIRE (zip.replaceWithData (archive.getData(), archive.getSize()));
    const auto dest = tmp.getChildFile ("dp-test-cancel");
    dest.deleteRecursively();
    std::atomic<bool> cancel{ true };
    CHECK_FALSE (dp::plug::extractKitArchive (zip, dest, &cancel).isEmpty());
    CHECK (dest.findChildFiles (juce::File::findFiles, true).isEmpty()); // nothing unpacked
    cancel = false;
    CHECK (dp::plug::extractKitArchive (zip, dest, &cancel).isEmpty());
    CHECK (dest.getChildFile ("Kit/b.wav").existsAsFile());
    dest.deleteRecursively();
    zip.deleteFile();
}

TEST_CASE ("an archive that reaches out of its folder is refused whole", "[kitlib][sfz]")
{
    clearCatalogState();
    const auto archive = zipOf ({ { "Kit/kit.sfz", textBlock ("<region> key=36 sample=../../evil.wav\n") },
                                  { "../evil.wav", flatWav (0.3f) } });
    auto fake = std::make_shared<Fake>();
    fake->answers[juce::String (kZipAsset)] = { 200, archive };
    DrumPersonaProcessor proc;
    ui::KitLibrary lib (fake, proc);
    CatalogKit kit;
    kit.id = "evi1zzzz";
    kit.name = "Evil";
    kit.licence = "CC0-1.0";
    kit.format = CatalogFormat::Sfz;
    kit.sfzPath = "Kit/kit.sfz";
    kit.url = kZipAsset;
    kit.size = archive.getSize();
    kit.sha256 = juce::SHA256 (archive).toHexString().toStdString();
    lib.install ({ kit }, [] {});
    settle (lib);
    REQUIRE (lib.outcomes().size() == 1);
    CHECK_FALSE (lib.outcomes()[0].ok());
    CHECK (lib.outcomes()[0].importError.contains ("unpack safely"));
    CHECK_FALSE (userAssetDir ("evil.wav").exists());
    CHECK_FALSE (userAssetDir ("downloads").getParentDirectory().getChildFile ("evil.wav").exists());
    CHECK (userAssetDir ("downloads").getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
    clearCatalogState();
}

TEST_CASE ("uninstalling a catalogue kit trashes its kits, their sounds and the file, and no other kit", "[kitlib]")
{
    clearCatalogState();
    const auto bytes = dp::synth::test::testSoundFont();
    juce::MemoryBlock body (bytes.data(), bytes.size());
    auto fake = std::make_shared<Fake>();
    fake->answers[juce::String (kAsset)] = { 200, body };
    DrumPersonaProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    ui::KitLibrary lib (fake, proc);
    CatalogKit a;
    a.id = "aaaaaaa1";
    a.name = "Kit A";
    a.licence = "CC0-1.0";
    a.url = kAsset;
    a.size = body.getSize();
    a.sha256 = juce::SHA256 (body).toHexString().toStdString();
    auto b = a;
    b.id = "bbbbbbb1";
    b.name = "Kit B";
    lib.install ({ a, b }, [] {});
    settle (lib);
    REQUIRE (lib.outcomes().size() == 2);
    REQUIRE (lib.outcomes()[0].ok());
    REQUIRE (lib.outcomes()[1].ok());
    const auto kitA = lib.outcomes()[0].kitIds[0], kitB = lib.outcomes()[1].kitIds[0];
    proc.setKit (kitA);
    const auto sounds = userAssetDir ("soundfonts").getNumberOfChildFiles (juce::File::findFiles);
    const auto patches = userAssetDir ("patches").getNumberOfChildFiles (juce::File::findFiles);

    CHECK (proc.uninstallCatalogKit (a.id) == 1);
    const auto installed = DrumPersonaProcessor::installedCatalogKits();
    CHECK (std::none_of (installed.begin(), installed.end(), [&] (const auto& p) { return p.id == a.id; }));
    CHECK (std::any_of (installed.begin(), installed.end(), [&] (const auto& p) { return p.id == b.id; }));
    CHECK_FALSE (userFileForId (kitA, "kits").existsAsFile());
    CHECK (userFileForId (kitB, "kits").existsAsFile());
    CHECK (proc.drums().loadedKit != kitA); // the kit in use falls back to the default one
    CHECK (userAssetDir ("soundfonts").getNumberOfChildFiles (juce::File::findFiles) == sounds - 1);
    CHECK (userAssetDir ("patches").getNumberOfChildFiles (juce::File::findFiles) < patches);
    for (const auto& r : lib.rows())
        if (r.kit.id == a.id) CHECK (r.state == KitInstallState::NotInstalled);
    CHECK (proc.uninstallCatalogKit (a.id) == 0); // nothing left to remove

    lib.uninstall ({ b });
    CHECK (lib.statusText().contains ("1 kit uninstalled"));
    CHECK_FALSE (userFileForId (kitB, "kits").existsAsFile());
    clearCatalogState();
}

TEST_CASE ("each failure is a sentence that says what to do", "[kitlib]")
{
    using E = DownloadError;
    for (auto e : { E::CannotConnect, E::HttpStatus, E::RedirectRefused, E::TooManyRedirects, E::TooLarge, E::Truncated,
                    E::ChecksumMismatch, E::CannotWrite })
    {
        ui::KitLibrary::Outcome o;
        o.download.error = e;
        o.download.status = 503;
        const auto s = ui::KitLibrary::failureSentence (o);
        CHECK (s.endsWithChar ('.'));
        CHECK (s.length() > 30);
    }
    ui::KitLibrary::Outcome o;
    o.download.error = E::CannotConnect;
    CHECK (ui::KitLibrary::failureSentence (o).contains ("Import .sf2"));
}

TEST_CASE ("the report link names the kit and the failure, and nothing personal", "[kitlib]")
{
    ui::KitLibrary::Outcome o;
    o.kit.id = "nemfgz5n";
    o.kit.name = "Black Pearl";
    o.download.error = DownloadError::ChecksumMismatch;
    o.download.host = "release-assets.githubusercontent.com";
    const auto url = ui::KitLibrary::reportUrl (o);
    CHECK (url.startsWith ("https://github.com/gaumondp/drumpersona-kits/issues/new?"));
    CHECK (url.contains ("Black"));
    CHECK (url.contains ("nemfgz5n"));
    CHECK_FALSE (url.contains (juce::SystemStats::getLogonName()));
    CHECK_FALSE (url.contains (juce::URL::addEscapeChars (
        juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName(), true)));
}

TEST_CASE ("a percussionist with nothing installed is suggested the catalogue's kits, its instrument first",
           "[kitlib][suggest]")
{
    clearCatalogState();
    // Nour plays the darbuka on hand drum 1: World Percussion names its hand drum 1 so.
    const juce::String nour ("52q5qyq1");
    const auto s = DrumPersonaProcessor::kitSuggestionsFor (nour);
    REQUIRE (s.size() >= 2);
    CHECK (s[0].id == "1vw3x27z"); // World Percussion, a catalogue id: not installed
    CHECK (s[0].name == "World Percussion");
    for (const auto& k : s) CHECK_FALSE (k.installed);
    // Nothing installed suits it: the kit its file names stays its suggestion (the star).
    CHECK (DrumPersonaProcessor::suggestedKitOf (nour) == "zfq1qh92");

    // Spanol plays the cajón on hand drum 1: Buskmans Holiday names its hand drum 1 so.
    const auto spanol = DrumPersonaProcessor::kitSuggestionsFor ("tcmvektd");
    REQUIRE_FALSE (spanol.empty());
    CHECK (spanol[0].name == "Buskmans Holiday");
}

TEST_CASE ("a drummer is suggested the catalogue's kits of its styles' families", "[kitlib][suggest]")
{
    clearCatalogState();
    // The drummer the jazz styles suggest the most: a jazz kit first.
    std::map<juce::String, int> byJazz;
    for (const auto& styleId : DrumPersonaProcessor::styleIds())
        if (DrumPersonaProcessor::styleLabel (styleId).contains ("Jazz"))
            for (const auto& p : DrumPersonaProcessor::suggestedPersonasOf (styleId)) ++byJazz[p];
    REQUIRE_FALSE (byJazz.empty());
    const auto jazzman = std::max_element (byJazz.begin(), byJazz.end(), [] (const auto& a, const auto& b) {
                             return a.second < b.second;
                         })->first;
    const auto s = DrumPersonaProcessor::kitSuggestionsFor (jazzman);
    INFO (DrumPersonaProcessor::personaName (jazzman));
    REQUIRE_FALSE (s.empty());
    CHECK (s[0].name.startsWith ("Blonde Bop"));
}

TEST_CASE ("every drummer's suggested kits, for a person to read", "[.suggest-dump]")
{
    clearCatalogState();
    for (const auto& id : DrumPersonaProcessor::personaIds())
    {
        juce::StringArray names;
        for (const auto& k : DrumPersonaProcessor::kitSuggestionsFor (id))
            names.add (k.name + (k.installed ? "" : " (not installed)"));
        const auto own = DrumPersonaProcessor::suggestedKitOf (id); // nothing installed: the kit its file names
        std::cout << DrumPersonaProcessor::personaName (id) << ": " << names.joinIntoString (", ") << " | "
                  << (own.isEmpty() ? juce::String ("-") : DrumPersonaProcessor::kitName (own)) << "\n";
    }
}

namespace
{
/** Point DP_DATA_DIR at another folder (as main.cpp does, on every system). */
void setDataDirTo (const juce::String& path)
{
#if JUCE_WINDOWS
    _putenv_s ("DP_DATA_DIR", path.toRawUTF8());
#else
    setenv ("DP_DATA_DIR", path.toRawUTF8(), 1);
#endif
}
} // namespace

TEST_CASE ("the drummer picker's labels and the kit suggestions, timed on a real data folder", "[.suggest-timing]")
{
    // Hidden: DP_REAL_DATA_DIR names a data folder to read (nothing is written).
    const auto real = juce::SystemStats::getEnvironmentVariable ("DP_REAL_DATA_DIR", {});
    if (real.isEmpty()) SKIP ("set DP_REAL_DATA_DIR");
    const auto saved = juce::SystemStats::getEnvironmentVariable ("DP_DATA_DIR", {});
    setDataDirTo (real);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto ids = DrumPersonaProcessor::personaIds();
    for (const auto& id : ids) (void) DrumPersonaProcessor::personaLabel (id);
    const auto t1 = juce::Time::getMillisecondCounterHiRes();
    for (const auto& id : ids) (void) DrumPersonaProcessor::personaLabel (id);
    const auto t2 = juce::Time::getMillisecondCounterHiRes();
    std::cout << ids.size() << " drummer labels: " << (t1 - t0) << " ms the first time, " << (t2 - t1) << " ms again\n";
    for (const auto& k : DrumPersonaProcessor::kitSuggestionsFor ("52q5qyq1"))
        std::cout << "  Nour: " << k.name << (k.installed ? "" : " (not installed)") << "\n";
    setDataDirTo (saved);
}

TEST_CASE ("a finished install leaves the progress bar full and green until the next job", "[kitlib][progress]")
{
    clearCatalogState();
    const auto bytes = dp::synth::test::testSoundFont();
    juce::MemoryBlock body (bytes.data(), bytes.size());
    const auto sha = juce::SHA256 (body).toHexString();
    // The catalogue as read online: one kit, the test SoundFont.
    const auto index =
        "<?xml version=\"1.0\"?><KitIndex schemaVersion=\"1\" revision=\"999\" updated=\"2026-12-06\">"
        "<Collection id=\"test-coll\" name=\"Test\" author=\"A\" licence=\"CC0-1.0\" "
        "source=\"https://example.org/\"><Kit id=\"gr33nbar\" name=\"Green Kit\" nature=\"drums\" size=\""
        + juce::String ((juce::int64) body.getSize()) + "\" sha256=\"" + sha + "\" url=\"" + juce::String (kAsset)
        + "\"/></Collection></KitIndex>";
    const auto saved = DrumPersonaProcessor::savedCatalogFile();
    saved.getParentDirectory().createDirectory();
    REQUIRE (saved.replaceWithText (index));
    auto fake = std::make_shared<Fake>();
    fake->answers[juce::String (kAsset)] = { 200, body };
    DrumPersonaProcessor proc;
    ui::KitLibraryPanel panel (proc, fake, {});
    panel.setSize (600, 500);
    panel.confirmLicences = [] (const std::vector<CatalogKit>&, const std::function<void (bool)>& answer) {
        answer (true);
    };
    auto* box = panel.toggleFor ("gr33nbar");
    REQUIRE (box != nullptr);
    box->setToggleState (true, juce::sendNotificationSync);
    juce::ProgressBar* bar = nullptr;
    juce::TextButton* install = nullptr;
    for (auto* c : panel.getChildren())
    {
        if (auto* p = dynamic_cast<juce::ProgressBar*> (c)) bar = p;
        if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getComponentID() == "kitlib.install")
            install = b;
    }
    REQUIRE (bar != nullptr);
    REQUIRE (install != nullptr);
    install->triggerClick();
    for (int i = 0; i < 300 && ! panel.statusText().contains ("1 kit installed"); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    CHECK (panel.statusText().contains ("1 kit installed"));
    CHECK (bar->isVisible()); // done: it stays, full
    CHECK (bar->findColour (juce::ProgressBar::foregroundColourId) == ui::KitLibraryPanel::kDoneColour);
    CHECK (bar->getHeight() >= ui::KitLibraryPanel::kBarHeight);
    CHECK (proc.uninstallCatalogKit ("gr33nbar") == 1);
    clearCatalogState();
}

TEST_CASE ("the install bar reaches 100% only when the last kit is written, not at its last byte", "[kitlib][progress]")
{
    using L = dp::ui::KitLibrary;
    CHECK (L::jobFraction (0, 1, 0, 100) == 0.0);
    CHECK (L::jobFraction (0, 1, 100, 100) < 1.0); // every byte received: still verifying and writing
    CHECK (L::jobFraction (1, 2, 100, 100) < 1.0);
    CHECK (L::jobFraction (1, 2, 100, 100) > L::jobFraction (0, 2, 100, 100));
    CHECK (ui::KitLibraryPanel::kBusyColour != ui::KitLibraryPanel::kDoneColour);
}

TEST_CASE ("uninstalling shows a busy bar that moves kit by kit and leaves the message loop free", "[kitlib][progress]")
{
    clearCatalogState();
    const auto bytes = dp::synth::test::testSoundFont();
    juce::MemoryBlock body (bytes.data(), bytes.size());
    auto fake = std::make_shared<Fake>();
    fake->answers[juce::String (kAsset)] = { 200, body };
    DrumPersonaProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    ui::KitLibrary lib (fake, proc);
    CatalogKit a;
    a.id = "aaaaaaa2";
    a.name = "Kit A";
    a.licence = "CC0-1.0";
    a.url = kAsset;
    a.size = body.getSize();
    a.sha256 = juce::SHA256 (body).toHexString().toStdString();
    auto b = a;
    b.id = "bbbbbbb2";
    b.name = "Kit B";
    lib.install ({ a, b }, [] {});
    settle (lib);
    REQUIRE (lib.outcomes().size() == 2);
    REQUIRE (lib.outcomes()[0].ok());
    REQUIRE (lib.outcomes()[1].ok());
    const auto kitA = lib.outcomes()[0].kitIds[0];

    bool done = false;
    REQUIRE (lib.uninstallAsync ({ a, b }, [&done] { done = true; }));
    CHECK (lib.busy()); // the bar can show at once: nothing is removed yet
    CHECK (userFileForId (kitA, "kits").existsAsFile());
    CHECK (lib.currentName() == "Kit A");
    CHECK (lib.fraction() == 0.0);
    double last = 0.0;
    for (int i = 0; i < 300 && ! done; ++i)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
        if (! done) CHECK (lib.fraction() < 1.0); // full only once the job is over
        if (! done) CHECK (lib.fraction() >= last);
        if (! done) last = lib.fraction();
    }
    REQUIRE (done);
    CHECK_FALSE (lib.busy());
    CHECK (lib.statusText().contains ("2 kits uninstalled"));
    CHECK_FALSE (userFileForId (kitA, "kits").existsAsFile());
    clearCatalogState();
}

TEST_CASE ("uninstalling a kit reads each sound file a few times, not once per pad", "[kitlib][progress]")
{
    clearCatalogState();
    const auto bytes = dp::synth::test::testSoundFont();
    juce::MemoryBlock body (bytes.data(), bytes.size());
    auto fake = std::make_shared<Fake>();
    fake->answers[juce::String (kAsset)] = { 200, body };
    DrumPersonaProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    ui::KitLibrary lib (fake, proc);
    CatalogKit a;
    a.id = "aaaaaaa3";
    a.name = "Kit A";
    a.licence = "CC0-1.0";
    a.url = kAsset;
    a.size = body.getSize();
    a.sha256 = juce::SHA256 (body).toHexString().toStdString();
    lib.install ({ a }, [] {});
    settle (lib);
    REQUIRE (lib.outcomes().size() == 1);
    REQUIRE (lib.outcomes()[0].ok());
    const auto files = (long) (userAssetDir ("patches").getNumberOfChildFiles (juce::File::findFiles)
                               + userAssetDir ("kits").getNumberOfChildFiles (juce::File::findFiles));
    REQUIRE (files > 3);
    const auto before = userFileReads.load();
    CHECK (proc.uninstallCatalogKit (a.id) == 1);
    const auto reads = userFileReads.load() - before;
    std::cout << "uninstall: " << reads << " reads for " << files << " user files\n";
    CHECK (reads <= 4 * files); // a pass over the folders, not one per pad (the freeze of 730 sounds)
    clearCatalogState();
}

TEST_CASE ("importing a SoundFont reads the sound folder a few times, not once per new sound", "[kitlib][progress]")
{
    clearCatalogState();
    const auto bytes = dp::synth::test::testSoundFont();
    juce::TemporaryFile tmp (".sf2");
    REQUIRE (tmp.getFile().replaceWithData (bytes.data(), bytes.size()));
    DrumPersonaProcessor proc;
    const auto first = proc.importSoundFont (tmp.getFile(), nullptr); // a library with sounds in it
    REQUIRE (first.error.isEmpty());
    const auto patchesBefore = (long) userAssetDir ("patches").getNumberOfChildFiles (juce::File::findFiles);
    REQUIRE (patchesBefore > 3);
    const auto before = userFileReads.load();
    const auto second = proc.importSoundFont (tmp.getFile(), nullptr);
    REQUIRE (second.error.isEmpty());
    const auto reads = userFileReads.load() - before;
    const auto made = (long) userAssetDir ("patches").getNumberOfChildFiles (juce::File::findFiles) - patchesBefore;
    std::cout << "import: " << reads << " reads for " << made << " new sounds over " << patchesBefore << "\n";
    CHECK (reads <= 2 * (patchesBefore + made)); // GeneralUser GS made ~500 sounds over 730: it froze
    clearCatalogState();
}
