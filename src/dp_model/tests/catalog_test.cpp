// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The kit catalogue (drumpersona-kits-index.xml): read from untrusted text, held to the rules
// (a release asset of drumpersona-kits, an accepted licence, a checksum, a size), merged with
// a newer index, and each kit's state on this computer.

#include "dp_model/catalog.hpp"
#include "dp_model/io.hpp"
#include "dp_model/kit_edit.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <tuple>

using namespace dp;

namespace
{
const std::string kSha = "e0542ec19f2816ef4e0d00aeb087e7aa311e888d6f4805f971688bb267c6d405";
const std::string kUrl =
    "https://github.com/gaumondp/drumpersona-kits/releases/download/avl-drumkits-1.0/Black_Pearl_4_LV2.sf2";

/** A kit element with its attributes overridable (a "" value drops the attribute). */
std::string kit (const std::string& id = "nemfgz5n", const std::string& url = kUrl, const std::string& sha = kSha,
                 const std::string& size = "19448258", const std::string& body = "")
{
    std::string k = "<Kit id=\"" + id + "\" name=\"Black Pearl\" nature=\"drums\"";
    if (! size.empty()) k += " size=\"" + size + "\"";
    if (! sha.empty()) k += " sha256=\"" + sha + "\"";
    if (! url.empty()) k += " url=\"" + url + "\"";
    return k + (body.empty() ? "/>" : ">" + body + "</Kit>");
}

std::string index (const std::string& kits, const std::string& licence = "CC-BY-SA-3.0", int revision = 1,
                   const std::string& schema = "1", const std::string& extra = "")
{
    return "<?xml version=\"1.0\"?><!-- a comment --><KitIndex schemaVersion=\"" + schema + "\" revision=\""
        + std::to_string (revision) + "\" updated=\"2026-11-13\"><Collection id=\"avl-drumkits\" name=\"AVL Drumkits\" "
        + "author=\"Glen MacArthur\" licence=\"" + licence + "\" source=\"https://www.bandshed.net/avldrumkits/\""
        + extra + ">" + kits + "</Collection></KitIndex>";
}

std::string slurp (const std::filesystem::path& p)
{
    std::ifstream f (p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
} // namespace

TEST_CASE ("a kit says which pieces it plays and which style families it suits", "[catalog][suggest]")
{
    const auto with = [] (const std::string& attrs) {
        auto k = kit();
        k.insert (k.find (" nature="), " " + attrs);
        return readCatalog (index (k));
    };
    const auto r = with ("pieces=\"Kick Snare ClosedHat HandDrum1Bass\" families=\"Rock 70s|Jazz &amp; Fusion\"");
    REQUIRE (r.catalog.has_value());
    INFO ((r.refused.empty() ? std::string() : r.refused[0]));
    REQUIRE (r.catalog->kits.size() == 1);
    const auto& k = r.catalog->kits[0];
    CHECK (k.pieces == std::vector<Piece>{ Piece::Kick, Piece::Snare, Piece::ClosedHat, Piece::HandDrum1Bass });
    CHECK (k.families == std::vector<std::string>{ "Rock 70s", "Jazz & Fusion" });

    // Both are optional: a kit without them is read, with nothing said.
    const auto bare = readCatalog (index (kit()));
    REQUIRE (bare.catalog->kits.size() == 1);
    CHECK (bare.catalog->kits[0].pieces.empty());
    CHECK (bare.catalog->kits[0].families.empty());

    // What is not a piece, an empty family or one past 40 characters refuses the kit, as any bad attribute.
    for (const auto& bad : { std::string ("pieces=\"Kick Gong\""), std::string ("families=\"Rock 70s||Metal\""),
                             std::string ("families=\"") + std::string (41, 'x') + "\"" })
    {
        INFO (bad);
        const auto refused = with (bad);
        REQUIRE (refused.catalog.has_value());
        CHECK (refused.catalog->kits.empty());
        CHECK (refused.refused.size() == 1);
    }
}

TEST_CASE ("an index reads its kits, their collection, checksum and key map", "[catalog]")
{
    const auto r =
        readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258",
                                 "<Key piece=\"HighMidTom\" key=\"47\"/><Key piece=\"HighTom\" none=\"true\"/>"),
                            "CC-BY-SA-3.0", 7));
    REQUIRE (r.catalog.has_value());
    CHECK (r.refused.empty());
    CHECK (r.catalog->revision == 7);
    REQUIRE (r.catalog->kits.size() == 1);
    const auto& k = r.catalog->kits[0];
    CHECK (k.id == "nemfgz5n");
    CHECK (k.name == "Black Pearl");
    CHECK (k.collectionId == "avl-drumkits");
    CHECK (k.collectionName == "AVL Drumkits");
    CHECK (k.author == "Glen MacArthur");
    CHECK (k.licence == "CC-BY-SA-3.0");
    CHECK (k.source == "https://www.bandshed.net/avldrumkits/");
    CHECK_FALSE (k.percussion);
    CHECK_FALSE (k.originNotGuaranteed);
    CHECK (k.url == kUrl);
    CHECK (k.sha256 == kSha);
    CHECK (k.size == 19448258u);
    REQUIRE (k.keys.size() == 2);
    CHECK (k.keys[0] == std::make_pair (Piece::HighMidTom, 47));
    CHECK (k.keys[1] == std::make_pair (Piece::HighTom, -1));
    CHECK (readCatalog (index (kit(), "LicenseRef-GeneralUser-GS-2.0", 1, "1", " originNotGuaranteed=\"true\""))
               .catalog->kits[0]
               .originNotGuaranteed);
}

TEST_CASE ("an index may put a file's keys on the percussion slots, with the instrument's name", "[catalog][slots]")
{
    const auto r = readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258",
                                            "<Key piece=\"HandDrum1Bass\" key=\"60\" label=\"Darbouka\"/>"
                                            "<Key piece=\"HandDrum1Open\" key=\"61\" label=\"Darbouka\"/>"
                                            "<Key piece=\"Perc1Main\" key=\"70\"/>")));
    REQUIRE (r.catalog.has_value());
    CHECK (r.refused.empty());
    const auto& k = r.catalog->kits[0];
    REQUIRE (k.keys.size() == 3);
    CHECK (k.keys[0] == std::make_pair (Piece::HandDrum1Bass, 60));
    CHECK (k.keys[2] == std::make_pair (Piece::Perc1Main, 70));
    REQUIRE (k.labels.size() == 2);
    CHECK (k.labels[0] == std::make_pair (Piece::HandDrum1Bass, std::string ("Darbouka")));
    CHECK (k.labels[1] == std::make_pair (Piece::HandDrum1Open, std::string ("Darbouka")));

    // A label is a short name, nothing else.
    const std::string longName (41, 'a');
    CHECK (readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258",
                                    "<Key piece=\"HandDrum1Bass\" key=\"60\" label=\"" + longName + "\"/>")))
               .refused.size()
           == 1);
    CHECK (readCatalog (
               index (kit ("nemfgz5n", kUrl, kSha, "19448258", "<Key piece=\"HandDrum1Bass\" key=\"60\" label=\"\"/>")))
               .refused.size()
           == 1);
}

TEST_CASE ("an index may play a piece on a key with a controller set (a half-open hat on CC64)", "[catalog]")
{
    const auto r = readCatalog (
        index (kit ("nemfgz5n", kUrl, kSha, "19448258", "<Key piece=\"HalfOpenHat\" key=\"42\" cc64=\"60\"/>")));
    REQUIRE (r.catalog.has_value());
    CHECK (r.refused.empty());
    const auto& k = r.catalog->kits[0];
    REQUIRE (k.keys.size() == 1);
    CHECK (k.keys[0] == std::make_pair (Piece::HalfOpenHat, 42));
    REQUIRE (k.controllers.size() == 1);
    CHECK (k.controllers[0] == CatalogController{ Piece::HalfOpenHat, 64, 60 });

    // A controller is 0 to 127, its value too.
    for (const auto* bad : { "cc64=\"128\"", "cc128=\"60\"", "cc64=\"x\"", "ccx=\"1\"" })
    {
        INFO (bad);
        CHECK (readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258",
                                        std::string ("<Key piece=\"HalfOpenHat\" key=\"42\" ") + bad + "/>")))
                   .refused.size()
               == 1);
    }
}

TEST_CASE ("an index may give a pad's brush or mallet stroke a key of its own", "[catalog][articulation]")
{
    const auto r = readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258",
                                            "<Key piece=\"Snare\" key=\"38\"/>"
                                            "<Key piece=\"Snare\" articulation=\"Brush\" key=\"70\"/>"
                                            "<Key piece=\"HighTom\" articulation=\"Mallet\" key=\"71\"/>")));
    REQUIRE (r.catalog.has_value());
    CHECK (r.refused.empty());
    const auto& k = r.catalog->kits[0];
    REQUIRE (k.keys.size() == 1); // the pads' own keys
    REQUIRE (k.articulations.size() == 2);
    CHECK (k.articulations[0] == CatalogArticulation{ Piece::Snare, Articulation::Brush, 70 });
    CHECK (k.articulations[1] == CatalogArticulation{ Piece::HighTom, Articulation::Mallet, 71 });
    for (const auto* bad : { "articulation=\"Flam\" key=\"70\"", "articulation=\"Brush\" none=\"true\"",
                             "articulation=\"Brush\" key=\"128\"" })
    {
        INFO (bad);
        CHECK (readCatalog (
                   index (kit ("nemfgz5n", kUrl, kSha, "19448258", std::string ("<Key piece=\"Snare\" ") + bad + "/>")))
                   .refused.size()
               == 1);
    }
}

TEST_CASE ("an index may name the presets of a file that become kits", "[catalog]")
{
    const auto r =
        readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258",
                                 "<Preset bank=\"128\" preset=\"0\"/><Preset bank=\"128\" preset=\"25\"/>")));
    REQUIRE (r.catalog.has_value());
    REQUIRE (r.catalog->kits.size() == 1);
    CHECK (r.catalog->kits[0].presets == std::vector<std::pair<int, int>>{ { 128, 0 }, { 128, 25 } });
    CHECK (readCatalog (index (kit())).catalog->kits[0].presets.empty()); // none named: every drum preset
    CHECK (readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258", "<Preset bank=\"128\" preset=\"200\"/>")))
               .refused.size()
           == 1);
}

TEST_CASE ("a kit may have variants: the same file, some pads tuned, redirected or muted", "[catalog][variant]")
{
    const std::string body = "<Variant name=\"Deep toms\"><Key piece=\"HighTom\" tune=\"0.35\"/>"
                             "<Key piece=\"FloorTom\" tune=\"0.3\"/></Variant>"
                             "<Variant name=\"Skins only\"><Key piece=\"ClosedHat\" redirect=\"HighTom\"/>"
                             "<Key piece=\"Crash1\" redirect=\"Gong\"/><Key piece=\"Ride\" none=\"true\"/></Variant>";
    const auto bad = [] (const std::string& v) {
        return readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258", v))).refused.size() == 1;
    };
    CHECK (bad (body)); // Gong is no piece
    const auto good = body.substr (0, body.find ("<Key piece=\"Crash1\""))
        + "<Key piece=\"Crash1\" redirect=\"FloorTom\"/>" + "<Key piece=\"Ride\" none=\"true\"/></Variant>";
    const auto r = readCatalog (index (kit ("nemfgz5n", kUrl, kSha, "19448258", good)));
    REQUIRE (r.refused.empty());
    const auto& k = r.catalog->kits.at (0);
    REQUIRE (k.variants.size() == 2);
    CHECK (k.variants[0].name == "Deep toms");
    CHECK (k.variants[0].tunes
           == std::vector<std::pair<Piece, float>>{ { Piece::HighTom, 0.35f }, { Piece::FloorTom, 0.3f } });
    CHECK (k.variants[1].routes.size() == 3);
    CHECK (bad ("<Variant name=\"\"><Key piece=\"HighTom\" tune=\"0.3\"/></Variant>"));
    CHECK (bad ("<Variant name=\"x\"><Key piece=\"HighTom\" tune=\"1.5\"/></Variant>"));
    CHECK (bad ("<Variant name=\"x\"/>")); // changes nothing
    CHECK (bad ("<Variant name=\"x\"><Key piece=\"Ride\" redirect=\"Ride\"/></Variant>"));

    // The variant kit: the same sounds, its pads tuned, the cymbals on the skins.
    KitDef base;
    base.id = "k7m2p9x4";
    base.displayName = "Black Pearl";
    base.genre = "SFZ"; // a sound kit
    for (const auto p :
         { Piece::Kick, Piece::Snare, Piece::ClosedHat, Piece::HighTom, Piece::FloorTom, Piece::Crash1, Piece::Ride })
    {
        base.pieces.push_back (KitPiece (p, gmNote (p)));
        base.pieces.back().voicePatch = "p" + std::string (toString (p));
    }
    const auto deep = catalogVariantKit (base, k.variants[0]);
    CHECK (deep.displayName == "Black Pearl - Deep toms");
    CHECK (findKitPiece (deep, Piece::HighTom)->tune == 0.35f);
    CHECK (findKitPiece (deep, Piece::HighTom)->voicePatch == "pHighTom"); // the same sound: no copy
    CHECK (findKitPiece (deep, Piece::Snare)->tune == 0.5f);
    const auto skins = catalogVariantKit (base, k.variants[1]);
    CHECK (padState (skins, Piece::ClosedHat) == PadState::Redirect);
    CHECK (padRedirectTarget (skins, Piece::ClosedHat) == Piece::HighTom);
    CHECK (padRedirectTarget (skins, Piece::Crash1) == Piece::FloorTom);
    CHECK (padState (skins, Piece::Ride) == PadState::Muted);
    CHECK_FALSE (kitActivePieces (skins).count (Piece::ClosedHat));

    // A pad's tune is saved with the kit.
    const auto back = loadKitXml (kitToXml (deep));
    const std::string why = std::holds_alternative<LoadError> (back) ? std::get<LoadError> (back).message : "";
    CHECK (why == "");
    REQUIRE (std::holds_alternative<KitDef> (back));
    CHECK (findKitPiece (std::get<KitDef> (back), Piece::FloorTom)->tune == 0.3f);
    CHECK (sameKitContent (std::get<KitDef> (back), deep));
    CHECK_FALSE (sameKitContent (base, deep));
}

TEST_CASE ("a kit that breaks a rule is refused alone, with its reason", "[catalog][robust]")
{
    const auto refusedFor = [] (const std::string& badKit) {
        const auto r = readCatalog (index (kit ("3nqmfnn7") + badKit));
        REQUIRE (r.catalog.has_value());
        CHECK (r.catalog->kits.size() == 1); // the good one stays
        REQUIRE (r.refused.size() == 1);
        return r.refused[0];
    };
    CHECK (refusedFor (kit ("nemfgz5n", "http://github.com/gaumondp/drumpersona-kits/releases/download/x/a.sf2"))
               .find ("url")
           != std::string::npos);
    CHECK (refusedFor (kit ("nemfgz5n", "https://example.com/releases/download/x/a.sf2")).find ("url")
           != std::string::npos);
    CHECK (refusedFor (kit ("nemfgz5n", kUrl, "abc")).find ("sha256") != std::string::npos);
    CHECK (refusedFor (kit ("nemfgz5n", kUrl, kSha, "")).find ("size") != std::string::npos);
    CHECK (refusedFor (kit ("nemfgz5n", kUrl, kSha, "2000000000")).find ("size") != std::string::npos); // over 1 GB
    CHECK (refusedFor (kit ("NOT-AN-ID")).find ("id") != std::string::npos);
    CHECK (refusedFor (kit ("3nqmfnn7")).find ("twice") != std::string::npos);
    CHECK (refusedFor (kit ("nemfgz5n", kUrl, kSha, "19448258", "<Key piece=\"Bagpipe\" key=\"40\"/>")).find ("piece")
           != std::string::npos);
    CHECK (refusedFor (kit ("nemfgz5n", kUrl, kSha, "19448258", "<Key piece=\"Kick\" key=\"200\"/>")).find ("key")
           != std::string::npos);
}

TEST_CASE ("an index that breaks a rule as a whole is refused whole", "[catalog][robust]")
{
    CHECK_FALSE (readCatalog ("").catalog.has_value());
    CHECK_FALSE (readCatalog ("<html>not an index</html>").catalog.has_value());
    CHECK_FALSE (readCatalog ("<KitIndex schemaVersion=\"1\" revision=\"1\"><Collection").catalog.has_value());
    const auto newer = readCatalog (index (kit(), "CC-BY-SA-3.0", 1, "2"));
    CHECK_FALSE (newer.catalog.has_value());
    CHECK (newer.error == "newer"); // made for a newer DrumPersona
    // A collection under a licence not accepted: all its kits go.
    const auto nc = readCatalog (index (kit(), "CC-BY-NC-4.0"));
    REQUIRE (nc.catalog.has_value());
    CHECK (nc.catalog->kits.empty());
    CHECK (nc.refused.size() == 1);
}

TEST_CASE ("a newer index wins, adds kits, and leaves a kit it lacks as withdrawn", "[catalog]")
{
    const auto embedded = *readCatalog (index (kit ("nemfgz5n") + kit ("3nqmfnn7"), "CC-BY-SA-3.0", 1)).catalog;
    const std::string newSha (64, 'a');
    const auto online =
        *readCatalog (index (kit ("nemfgz5n", kUrl, newSha) + kit ("x87v6yec"), "CC-BY-SA-3.0", 2)).catalog;
    const auto merged = mergeCatalogs (embedded, online);
    REQUIRE (merged.kits.size() == 3);
    CHECK (merged.revision == 2);
    CHECK (merged.kits[0].id == "nemfgz5n");
    CHECK (merged.kits[0].sha256 == newSha); // the newer index's version
    CHECK (merged.kits[1].id == "x87v6yec"); // a kit only online is added (decision 4a)
    CHECK (merged.kits[2].id == "3nqmfnn7");
    CHECK (merged.kits[2].withdrawn);
    // An online index older than the embedded one changes nothing it has.
    const auto old = mergeCatalogs (online, embedded);
    CHECK (old.kits[0].sha256 == newSha);
}

TEST_CASE ("a kit is installed, not installed, or a new version of the file it was installed from", "[catalog]")
{
    const auto k = readCatalog (index (kit())).catalog->kits[0];
    CHECK (installStateOf (k, {}) == KitInstallState::NotInstalled);
    CHECK (installStateOf (k, { { "nemfgz5n", kSha } }) == KitInstallState::Installed);
    CHECK (installStateOf (k, { { "nemfgz5n", std::string (64, 'b') } }) == KitInstallState::NewVersion);
    CHECK (installStateOf (k, { { "nemfgz5n", std::string (64, 'b') }, { "nemfgz5n", kSha } })
           == KitInstallState::Installed);
}

TEST_CASE ("a kit installed from the same file under an older map is a map update", "[catalog][map]")
{
    auto k = readCatalog (index (kit())).catalog->kits[0];
    k.keys = { { Piece::HalfOpenHat, 44 } };
    k.controllers = { { Piece::HalfOpenHat, 64, 60 } };
    const auto mapA = catalogMapText (k);
    CHECK_FALSE (mapA.empty());
    CHECK (installStateOf (k, { { "nemfgz5n", kSha, mapA } }) == KitInstallState::Installed);

    k.keys.push_back ({ Piece::Ride2, 59 }); // the index names one more pad
    k.articulations = { { Piece::Snare, Articulation::Brush, 70 } };
    CHECK (installStateOf (k, { { "nemfgz5n", kSha, mapA } }) == KitInstallState::MapUpdated);
    CHECK (installStateOf (k, { { "nemfgz5n", kSha, "" } }) == KitInstallState::MapUpdated); // kept no map yet
    CHECK (installStateOf (k, { { "nemfgz5n", std::string (64, 'b'), mapA } }) == KitInstallState::NewVersion);

    // What the new map names that the old one did not: the pads a refresh may add.
    const auto added = catalogMapAdded (k, mapA);
    CHECK (added.keys == std::vector<std::pair<Piece, int>>{ { Piece::Ride2, 59 } });
    CHECK (added.articulations == std::vector<CatalogArticulation>{ { Piece::Snare, Articulation::Brush, 70 } });
    // A key moved is a new entry too; one the old map had is not.
    k.keys[0].second = 45;
    CHECK (catalogMapAdded (k, mapA).keys.size() == 2);
}

TEST_CASE ("the embedded index passes every rule", "[catalog][assets]")
{
    const auto r = readCatalog (slurp (std::string (DP_ASSETS_XML_DIR) + "/catalog/drumpersona-kits-index.xml"));
    REQUIRE (r.catalog.has_value());
    for (const auto& why : r.refused) FAIL_CHECK ("refused: " << why);
    CHECK (r.catalog->kits.size() >= 9);
    for (const auto& k : r.catalog->kits)
        if (k.id == "e2ny61n9") CHECK (k.presets.size() == 8); // MuseScore General: its eight main kits
    // World Percussion puts its instruments outside General MIDI on the slots, named.
    const auto world = std::find_if (r.catalog->kits.begin(), r.catalog->kits.end(),
                                     [] (const auto& k) { return k.id == "1vw3x27z"; });
    REQUIRE (world != r.catalog->kits.end());
    const auto keyOf = [&] (Piece p) {
        for (const auto& [piece, key] : world->keys)
            if (piece == p) return key;
        return -2;
    };
    const auto labelOf = [&] (Piece p) {
        for (const auto& [piece, label] : world->labels)
            if (piece == p) return label;
        return std::string();
    };
    CHECK (world->format == CatalogFormat::Sfz); // the authors' SFZ, on its own keys
    const auto tabla = std::find_if (r.catalog->kits.begin(), r.catalog->kits.end(),
                                     [] (const auto& k) { return k.id == "5v7fqkpe"; });
    REQUIRE (tabla != r.catalog->kits.end()); // built from its recordings by dp_kit_build
    CHECK (tabla->format == CatalogFormat::Sfz);
    CHECK (tabla->percussion);
    CHECK (tabla->keys.size() == 8); // the dayan and the bayan, four strokes each
    // The Salamander Drumkit, far from General MIDI: the author's main kick and snare on Kick and Snare.
    const auto salamander = std::find_if (r.catalog->kits.begin(), r.catalog->kits.end(),
                                          [] (const auto& k) { return k.id == "4qkz8w2d"; });
    REQUIRE (salamander != r.catalog->kits.end());
    CHECK (salamander->format == CatalogFormat::Sfz);
    const auto salKey = [&] (Piece p) {
        for (const auto& [piece, key] : salamander->keys)
            if (piece == p) return key;
        return -2;
    };
    CHECK (salKey (Piece::Kick) == 35);
    CHECK (salKey (Piece::Snare) == 40);
    CHECK (salKey (Piece::Snare2) == 38); // named: General MIDI 40 is also SnareRimshot's
    CHECK (salKey (Piece::SnareRimshot) == -1);
    CHECK (salKey (Piece::Ride) == 52);

    // A kit's families are shipped styles' families: a misspelt one would match no drummer.
    std::set<std::string> families;
    for (const auto& entry : std::filesystem::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/styles"))
        if (auto s = loadStyleXml (slurp (entry.path())); auto* style = std::get_if<StyleDef> (&s))
            families.insert (style->family);
    for (const auto& k : r.catalog->kits)
    {
        INFO (k.name);
        if (! k.percussion) CHECK_FALSE (k.families.empty()); // a drum kit says the styles it suits
        for (const auto& f : k.families) CHECK (families.count (f) == 1);
    }
    CHECK (keyOf (Piece::HandDrum1Bass) == 69); // darbuka doom
    CHECK (labelOf (Piece::HandDrum1Bass) == "Darbuka");
    CHECK (labelOf (Piece::HandDrum2Slap) == "Cajón");
    CHECK (keyOf (Piece::HandDrum3Mute) == 51); // the muted bongo
    CHECK (labelOf (Piece::Perc1Main) == "Egg shaker");

    // Buskmans Holiday is hand percussion on its own keys: its samples, not drum pieces.
    const auto busk = std::find_if (r.catalog->kits.begin(), r.catalog->kits.end(),
                                    [] (const auto& k) { return k.id == "f7sdamnv"; });
    REQUIRE (busk != r.catalog->kits.end());
    const auto buskKey = [&] (Piece p) {
        for (const auto& [piece, key] : busk->keys)
            if (piece == p) return key;
        return -2;
    };
    CHECK (buskKey (Piece::CongaLow) == 41);
    CHECK (buskKey (Piece::CongaHigh) == 45);
    CHECK (buskKey (Piece::HandDrum1Bass) == 36); // the cajón
    CHECK (buskKey (Piece::Tambourine) == 44);
    for (const auto drum : { Piece::Kick, Piece::Snare, Piece::ClosedHat, Piece::FloorTom, Piece::LowTom })
        CHECK (buskKey (drum) == -1); // no drum kit hides under the General MIDI keys
}

TEST_CASE ("an SFZ kit is a .zip archive and names its .sfz in it", "[catalog][sfz]")
{
    const std::string zip = "https://github.com/gaumondp/drumpersona-kits/releases/download/tabla-1.0/Tabla.zip";
    const auto sfzKit = [&] (const std::string& attrs, const std::string& url) {
        return "<Kit id=\"t4b1a5zz\" name=\"Tabla\" nature=\"percussion\" size=\"10\" sha256=\"" + kSha + "\" url=\""
            + url + "\"" + attrs + "/>";
    };
    const auto r = readCatalog (index (sfzKit (" format=\"sfz\" sfz=\"Tabla/Tabla.sfz\"", zip)));
    REQUIRE (r.catalog.has_value());
    INFO ((r.refused.empty() ? std::string() : r.refused[0]));
    REQUIRE (r.catalog->kits.size() == 1);
    CHECK (r.catalog->kits[0].format == CatalogFormat::Sfz);
    CHECK (r.catalog->kits[0].sfzPath == "Tabla/Tabla.sfz");
    CHECK (readCatalog (index (kit())).catalog->kits.at (0).format == CatalogFormat::Sf2); // the default

    for (const auto& [attrs, url, why] :
         { std::tuple{ std::string (" format=\"sfz\""), zip, "no .sfz named" },
           std::tuple{ std::string (" format=\"sfz\" sfz=\"../x.sfz\""), zip, "leaves the archive" },
           std::tuple{ std::string (" format=\"sfz\" sfz=\"/x.sfz\""), zip, "absolute" },
           std::tuple{ std::string (" format=\"sfz\" sfz=\"x.wav\""), zip, "not an .sfz" },
           std::tuple{ std::string (" format=\"sfz\" sfz=\"x.sfz\""), kUrl, "an .sf2 asset for an SFZ kit" },
           std::tuple{ std::string (""), zip, "a .zip asset for an .sf2 kit" },
           std::tuple{ std::string (" format=\"wav\""), zip, "an unknown format" } })
    {
        INFO (why);
        const auto refused = readCatalog (index (sfzKit (attrs, url)));
        REQUIRE (refused.catalog.has_value());
        CHECK (refused.catalog->kits.empty());
        CHECK (refused.refused.size() == 1);
    }
}
