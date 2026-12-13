// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_model/io.hpp"
#include "dp_model/song_structure.hpp"
#include "dp_model/tree.hpp"

#include <fstream>
#include <sstream>

using namespace dp;

TEST_CASE ("XML round-trips through dp::Tree", "[tree]")
{
    const std::string xml = "<KitDef schemaVersion=\"1\" id=\"full_gm\" displayName=\"Full GM\">\n"
                            "  <KitPiece gmNote=\"36\" piece=\"Kick\"/>\n"
                            "  <KitPiece gmNote=\"38\" piece=\"Snare\"/>\n"
                            "</KitDef>\n";
    auto t = parseXml (xml);
    REQUIRE (t.has_value());
    REQUIRE (t->type == "KitDef");
    REQUIRE (*t->get ("id") == "full_gm");
    REQUIRE (t->children.size() == 2);
    REQUIRE (*t->children[0].get ("piece") == "Kick");
    // Re-serialize and re-parse: structure is stable.
    auto again = parseXml (toXml (*t));
    REQUIRE (again.has_value());
    REQUIRE (again->children.size() == 2);
}

TEST_CASE ("parseXml rejects malformed input", "[tree]")
{
    REQUIRE_FALSE (parseXml ("<Unclosed>").has_value());
    REQUIRE_FALSE (parseXml ("<A></B>").has_value());
    REQUIRE_FALSE (parseXml ("not xml at all").has_value());
    REQUIRE_FALSE (parseXml ("<A a=unquoted/>").has_value());
}

TEST_CASE ("attribute entities unescape", "[tree]")
{
    auto t = parseXml ("<D name=\"a &amp; b &lt; c\"/>");
    REQUIRE (t.has_value());
    REQUIRE (*t->get ("name") == "a & b < c");
}

TEST_CASE ("loadKit parses a valid kit", "[io]")
{
    const std::string xml = "<KitDef schemaVersion=\"1\" id=\"full_gm\" displayName=\"Full GM\" kind=\"DrumPerc\">"
                            "<KitPiece piece=\"Kick\" gmNote=\"36\"/>"
                            "<KitPiece piece=\"Snare\" gmNote=\"38\"/>"
                            "</KitDef>";
    auto r = loadKitXml (xml);
    auto* kit = std::get_if<KitDef> (&r);
    REQUIRE (kit != nullptr);
    REQUIRE (kit->id == "full_gm");
    REQUIRE (kit->kind == KitKind::DrumPerc);
    REQUIRE (kit->pieces.size() == 2);
    REQUIRE (kit->pieces[0].piece == Piece::Kick);
    REQUIRE (kit->pieces[0].gmNote == 36);
}

TEST_CASE ("loadKit refuses a future schema version", "[io]")
{
    const std::string xml = "<KitDef schemaVersion=\"999\" id=\"x\" displayName=\"X\"/>";
    auto r = loadKitXml (xml);
    auto* err = std::get_if<LoadError> (&r);
    REQUIRE (err != nullptr);
    REQUIRE (err->kind == LoadError::Kind::FutureVersion);
}

TEST_CASE ("loadKit rejects an unknown Piece enum", "[io]")
{
    const std::string xml = "<KitDef schemaVersion=\"1\" id=\"x\" displayName=\"X\">"
                            "<KitPiece piece=\"Trombone\" gmNote=\"36\"/></KitDef>";
    auto r = loadKitXml (xml);
    auto* err = std::get_if<LoadError> (&r);
    REQUIRE (err != nullptr);
    REQUIRE (err->kind == LoadError::Kind::BadEnum);
}

TEST_CASE ("loadKit reports a missing required field", "[io]")
{
    const std::string xml = "<KitDef schemaVersion=\"1\" displayName=\"X\"/>"; // no id
    auto r = loadKitXml (xml);
    auto* err = std::get_if<LoadError> (&r);
    REQUIRE (err != nullptr);
    REQUIRE (err->kind == LoadError::Kind::MissingField);
}

TEST_CASE ("loadBridge parses GM-identity bridge with a choke group", "[io]")
{
    const std::string xml = "<BridgeDef schemaVersion=\"1\" id=\"mt_power\" displayName=\"MT-Power\" "
                            "channel=\"10\" chokeStrategy=\"NoteOff\" hihatUseCc=\"false\" hihatCc=\"4\">"
                            "<ChokeGroup><Piece name=\"OpenHat\"/><Piece name=\"ClosedHat\"/>"
                            "<Piece name=\"PedalHat\"/></ChokeGroup>"
                            "</BridgeDef>";
    auto r = loadBridgeXml (xml);
    auto* b = std::get_if<BridgeDef> (&r);
    REQUIRE (b != nullptr);
    REQUIRE (b->id == "mt_power");
    REQUIRE (b->channel == 10);
    REQUIRE (b->chokeStrategy.kind == ChokeStrategy::Kind::NoteOff);
    REQUIRE (b->noteMap.empty());
    REQUIRE (b->chokeGroups.size() == 1);
    REQUIRE (b->chokeGroups[0].size() == 3);
    REQUIRE (b->chokeGroups[0][0] == Piece::OpenHat);
    REQUIRE (b->hihatUseCc == false);
}

TEST_CASE ("loadBridge parses a note remap and ChokeCc", "[io]")
{
    const std::string xml = "<BridgeDef schemaVersion=\"1\" id=\"x\" displayName=\"X\" channel=\"10\" "
                            "chokeStrategy=\"ChokeCc\" chokeCc=\"4\">"
                            "<Note from=\"36\" to=\"60\"/>"
                            "</BridgeDef>";
    auto r = loadBridgeXml (xml);
    auto* b = std::get_if<BridgeDef> (&r);
    REQUIRE (b != nullptr);
    REQUIRE (b->chokeStrategy.kind == ChokeStrategy::Kind::ChokeCc);
    REQUIRE (b->chokeStrategy.cc == 4);
    REQUIRE (b->noteMap.at (36) == 60);
}

TEST_CASE ("styleToXml round-trips through loadStyleXml", "[io]")
{
    StyleDef s;
    s.id = "imp";
    s.displayName = "Imported";
    s.family = "Imported";
    s.timeSignature = { 4, 4 };
    s.supportedTimeSignatures = { { 4, 4 } };
    s.subdivision = 16;
    s.swing = 0.0f;
    Lane k;
    k.piece = Piece::Kick;
    k.limb = Limb::RightFoot;
    k.weights = std::vector<float> (16, 0.0f);
    k.weights[0] = 1.0f;
    k.weights[8] = 1.0f;
    k.velocity = { 90, 110 };
    k.velJitter = 0.2f;
    k.velProfile = std::vector<float> (16, 0.85f);
    k.velProfile[0] = 1.0f;
    k.variants = { { "Latin", 3.0f, std::vector<float> (16, 0.0f) }, { "FotF", 1.0f, std::vector<float> (16, 1.0f) } };
    s.lanes.push_back (k);
    s.fillRules.lengthBars = 1;
    s.fillRules.density = 0.5f;
    s.fillRules.pieces = { Piece::Snare, Piece::HighTom };
    s.swing = 0.4f;
    s.swingNote = 16;
    s.sticks = Articulation::Brush;
    s.patterns = { { "Latin", 3.0f }, { "FotF", 1.0f } };
    StyleDef::Option drive;
    drive.name = "Floor-tom drive";
    drive.from = Piece::ClosedHat;
    drive.to = Piece::FloorTom;
    StyleDef::Option skip;
    skip.name = "No hat on 1 and 3";
    skip.from = Piece::ClosedHat;
    skip.cells = { 0, 8 };
    s.options = { drive, skip };

    auto r = loadStyleXml (styleToXml (s));
    auto* back = std::get_if<StyleDef> (&r);
    REQUIRE (back != nullptr);
    CHECK (back->swing == 0.4f);
    CHECK (back->swingNote == 16);
    CHECK (back->sticks == Articulation::Brush); // a style played with brushes
    CHECK (styleToXml (s).find ("sticks=\"Brush\"") != std::string::npos);
    s.sticks = Articulation::Single; // sticks: not written, read back as sticks
    CHECK (styleToXml (s).find ("sticks=") == std::string::npos);
    CHECK (std::get<StyleDef> (loadStyleXml (styleToXml (s))).sticks == Articulation::Single);
    s.sticks = Articulation::Brush;
    REQUIRE (back->patterns.size() == 2);
    CHECK (back->patterns[0].name == "Latin");
    CHECK (back->patterns[0].weight == 3.0f);
    REQUIRE (back->options.size() == 2);
    CHECK (back->options[0].name == "Floor-tom drive");
    CHECK (back->options[0].from == Piece::ClosedHat);
    CHECK (back->options[0].to == Piece::FloorTom);
    CHECK (back->options[0].cells.empty());
    CHECK_FALSE (back->options[1].to.has_value()); // the stroke is dropped
    CHECK (back->options[1].cells == std::vector<std::uint16_t>{ 0, 8 });
    REQUIRE (back->id == "imp");
    REQUIRE (back->timeSignature == std::make_pair<std::uint8_t, std::uint8_t> (4, 4));
    REQUIRE (back->lanes.size() == 1);
    REQUIRE (back->lanes[0].piece == Piece::Kick);
    REQUIRE (back->lanes[0].weights.size() == 16);
    REQUIRE (back->lanes[0].weights[0] == 1.0f);
    REQUIRE (back->lanes[0].velJitter == 0.2f);
    REQUIRE (back->lanes[0].velProfile.size() == 16);
    REQUIRE (back->lanes[0].velProfile[0] == 1.0f);
    REQUIRE (back->lanes[0].variants.size() == 2);
    REQUIRE (back->lanes[0].variants[0].name == "Latin");
    REQUIRE (back->lanes[0].variants[0].weight == 3.0f);
    REQUIRE (back->lanes[0].variants[1].weights.size() == 16);
    REQUIRE (back->fillRules.pieces.size() == 2);
    // A variant's name is the user's text: it survives the characters XML reserves.
    s.lanes[0].variants[0].name = "Rock & \"Roll\" <2>";
    const auto again = loadStyleXml (styleToXml (s));
    REQUIRE (std::holds_alternative<StyleDef> (again));
    CHECK (std::get<StyleDef> (again).lanes[0].variants[0].name == "Rock & \"Roll\" <2>");
}

TEST_CASE ("loadPersona parses FillDefaults into the drummer (defaults own fill)", "[io]")
{
    // A drummer carries its own fill starting point. A Jazz-like drummer never
    // double-kicks: kickDoubles=0 and the Groove fill type, high shuffle.
    const std::string xml = "<PersonaDef schemaVersion=\"1\" id=\"jazzcat\" displayName=\"Jazz Cat\" "
                            "category=\"Generic\" description=\"\" menuDesc=\"\">"
                            "  <PreferredTimeSig num=\"4\" den=\"4\"/>"
                            "  <FillDefaults densityScale=\"0.8\" shuffle=\"0.7\" ghosts=\"0.4\" "
                            "kickDoubles=\"0.0\" doubleStrokes=\"0.1\" fillType=\"Groove\" "
                            "tomDirection=\"Up\" stopMode=\"LastBeat\" hihatFoot=\"Quarter\" "
                            "styleDrummerBalance=\"0.6\" endCrash=\"0.5\"/>"
                            "</PersonaDef>";
    auto r = loadPersonaXml (xml);
    auto* p = std::get_if<PersonaDef> (&r);
    REQUIRE (p != nullptr);
    const FillDials& fd = p->fillDefaults;
    REQUIRE (fd.densityScale == 0.8f);
    REQUIRE (fd.shuffle == 0.7f);
    REQUIRE (fd.ghosts == 0.4f);
    REQUIRE (fd.kickDoubles == 0.0f);
    REQUIRE (fd.doubleStrokes == 0.1f);
    REQUIRE (fd.fillType == FillType::Groove);
    REQUIRE (fd.tomDirection == TomDirection::Up);
    REQUIRE (fd.stopMode == StopMode::LastBeat);
    REQUIRE (fd.hihatFoot == HihatFoot::Quarter);
    REQUIRE (fd.styleDrummerBalance == 0.6f);
    REQUIRE (fd.endCrash == 0.5f);
    // Unspecified dials keep neutral defaults.
    REQUIRE (fd.tomFocus == 0.0f);
    REQUIRE (fd.lengthBeats == 2); // a drummer's default: the last two beats
}

TEST_CASE ("a fill's named choices round-trip, and a misspelt one is refused, not another choice", "[io]")
{
    const auto load = [] (const std::string& attrs) {
        return loadPersonaXml ("<PersonaDef schemaVersion=\"1\" id=\"e\" displayName=\"E\" category=\"Generic\">"
                               "<FillDefaults "
                               + attrs + "/></PersonaDef>");
    };
    for (const char* bad : { "fillType=\"Groov\"", "stopMode=\"Never\"", "hihatFoot=\"Half\"", "tomDirection=\"Left\"",
                             "powerProfile=\"Ramp\"" })
    {
        INFO (bad);
        const auto r = load (bad);
        REQUIRE (std::holds_alternative<LoadError> (r));
        CHECK (std::get<LoadError> (r).kind == LoadError::Kind::BadEnum);
    }
    PersonaDef p;
    p.id = "e";
    p.displayName = "E";
    for (int i = 0; i < 6; ++i)
    {
        p.fillDefaults.fillType = (FillType) i;
        p.fillDefaults.powerProfile = (FillPowerProfile) i;
        p.fillDefaults.stopMode = (StopMode) (i % 4);
        p.fillDefaults.hihatFoot = (HihatFoot) (i % 4);
        p.fillDefaults.tomDirection = (TomDirection) (i % 3);
        const auto back = loadPersonaXml (personaToXml (p));
        REQUIRE (std::holds_alternative<PersonaDef> (back));
        const auto& d = std::get<PersonaDef> (back).fillDefaults;
        CHECK (d.fillType == p.fillDefaults.fillType);
        CHECK (d.powerProfile == p.fillDefaults.powerProfile);
        CHECK (d.stopMode == p.fillDefaults.stopMode);
        CHECK (d.hihatFoot == p.fillDefaults.hihatFoot);
        CHECK (d.tomDirection == p.fillDefaults.tomDirection);
    }
}

TEST_CASE ("the repetition fill's own length and type, the hat focus and opening, the end cymbal: read, saved",
           "[io][fill]")
{
    const auto load = [] (const std::string& attrs) {
        return std::get<PersonaDef> (loadPersonaXml ("<PersonaDef schemaVersion=\"1\" id=\"f\" displayName=\"F\" "
                                                     "category=\"Generic\"><FillDefaults "
                                                     + attrs + "/></PersonaDef>"))
            .fillDefaults;
    };
    const auto d = load ("lengthBeats=\"3\" repetitionLengthBeats=\"1\" repetitionFillType=\"BuildTom\" "
                         "hatFocus=\"0.4\" openHatOpening=\"0.7\" endCymbal=\"China\"");
    CHECK (d.lengthBeats == 3);
    CHECK (d.repetitionLengthBeats == 1);
    CHECK (d.repetitionFillType == FillType::BuildTom);
    CHECK (d.hatFocus == 0.4f);
    CHECK (d.openHatOpening == 0.7f);
    CHECK (d.endCymbal == EndCymbal::China);
    // Unsaid: the repetition fill as long as the transition's, a groove fill; the style's crash.
    const auto plain = load ("lengthBeats=\"3\"");
    CHECK (plain.repetitionLengthBeats == 3);
    CHECK (plain.repetitionFillType == FillType::Groove);
    CHECK (plain.endCymbal == EndCymbal::Any);
    CHECK (std::holds_alternative<LoadError> (
        loadPersonaXml ("<PersonaDef schemaVersion=\"1\" id=\"f\" displayName=\"F\" category=\"Generic\"><FillDefaults "
                        "endCymbal=\"Gong\"/></PersonaDef>")));

    // Saved with the drummer, and with a part's own fill.
    PersonaDef p;
    p.id = "f";
    p.displayName = "F";
    p.fillDefaults = d;
    CHECK (std::get<PersonaDef> (loadPersonaXml (personaToXml (p))).fillDefaults.endCymbal == EndCymbal::China);
    Part part;
    part.fillOverride = d;
    const auto back = parseStructure (serializeStructure (SongStructure ({ part }))).parts()[0].fillOverride;
    REQUIRE (back.has_value());
    CHECK (back->repetitionLengthBeats == 1);
    CHECK (back->repetitionFillType == FillType::BuildTom);
    CHECK (back->hatFocus == 0.4f);
    CHECK (back->openHatOpening == 0.7f);
    CHECK (back->endCymbal == EndCymbal::China);
}

TEST_CASE ("a fill length past any bar is ignored, never wrapped to another length", "[io]")
{
    const auto lengthOf = [] (const char* v) {
        const auto r = loadPersonaXml (std::string ("<PersonaDef schemaVersion=\"1\" id=\"l\" displayName=\"L\" "
                                                    "category=\"Generic\"><FillDefaults lengthBeats=\"")
                                       + v + "\"/></PersonaDef>");
        REQUIRE (std::holds_alternative<PersonaDef> (r));
        return (int) std::get<PersonaDef> (r).fillDefaults.lengthBeats;
    };
    CHECK (lengthOf ("3") == 3);
    CHECK (lengthOf ("257") == 2); // the default, not 1
    CHECK (lengthOf ("256") == 2);
    CHECK (lengthOf ("-1") == 2); // not 255
}

TEST_CASE ("a persona with no FillDefaults gets neutral defaults", "[io]")
{
    const std::string xml = "<PersonaDef schemaVersion=\"1\" id=\"plain\" displayName=\"Plain\" "
                            "category=\"Generic\" description=\"\" menuDesc=\"\">"
                            "  <PreferredTimeSig num=\"4\" den=\"4\"/>"
                            "</PersonaDef>";
    auto r = loadPersonaXml (xml);
    auto* p = std::get_if<PersonaDef> (&r);
    REQUIRE (p != nullptr);
    REQUIRE (p->fillDefaults.endCrash == 1.0f);
    REQUIRE (p->fillDefaults.kickDoubles == 0.0f);
    REQUIRE (p->fillDefaults.fillType == FillType::FreeForm);
    // A drummer that says nothing fills the last two beats, the groove before them; 0 (the whole
    // bar) has to be asked for.
    CHECK (p->fillDefaults.lengthBeats == 2);
    const std::string whole = "<PersonaDef schemaVersion=\"1\" id=\"prog\" displayName=\"Prog\" category=\"Generic\">"
                              "<FillDefaults lengthBeats=\"0\"/></PersonaDef>";
    CHECK (std::get<PersonaDef> (loadPersonaXml (whole)).fillDefaults.lengthBeats == 0);
    const std::string silent = "<PersonaDef schemaVersion=\"1\" id=\"pop\" displayName=\"Pop\" category=\"Generic\">"
                               "<FillDefaults densityScale=\"0.6\"/></PersonaDef>";
    CHECK (std::get<PersonaDef> (loadPersonaXml (silent)).fillDefaults.lengthBeats == 2);
}

TEST_CASE ("shipped personas carry genre-appropriate fill defaults", "[io]")
{
    auto load = [] (const char* id) {
        std::ifstream f (std::string (DP_ASSETS_XML_DIR) + "/personas/" + id + ".xml");
        std::ostringstream s;
        s << f.rdbuf();
        auto r = loadPersonaXml (s.str());
        return std::get<PersonaDef> (r);
    };

    // Acoustic / jazz / funk drummers NEVER double-kick (0 == never).
    for (const char* id :
         { "wes", "elvin", "tony", "buddy", "clyde", "cleo", "nyx", "quest", "stew", "simply", "marge" })
        REQUIRE (load (id).fillDefaults.kickDoubles == 0.0f);

    // The metal drummer does double-kick; DnB uses a little.
    REQUIRE (load ("rex").fillDefaults.kickDoubles > 0.5f);
    REQUIRE (load ("jojo").fillDefaults.kickDoubles > 0.0f);

    // Swing/blues drummers shuffle; a straight punk does not.
    REQUIRE (load ("sue").fillDefaults.shuffle > 0.5f);
    REQUIRE (load ("wes").fillDefaults.shuffle > 0.0f);
    REQUIRE (load ("bolt").fillDefaults.shuffle == 0.0f);

    // Tom-centric players focus toms; the machine is inert.
    REQUIRE (load ("jerry").fillDefaults.tomFocus > 0.5f);
    REQUIRE (load ("grid").fillDefaults.densityScale == 0.0f);
    REQUIRE (load ("grid").fillDefaults.endCrash == 0.0f);
}

TEST_CASE ("fillDefaultsToXml round-trips through loadPersona", "[io]")
{
    FillDials d;
    d.densityScale = 1.1f;
    d.shuffle = 0.6f;
    d.kickDoubles = 0.0f;
    d.doubleStrokes = 0.3f;
    d.fillType = FillType::Groove;
    d.tomDirection = TomDirection::Random;
    d.stopMode = StopMode::Downbeat;
    d.hihatFoot = HihatFoot::Eighth;
    d.noGroove = true;
    d.endCrash = 0.4f;
    d.lengthBeats = 3;
    d.styleDrummerBalance = 0.7f;
    d.powerProfile = FillPowerProfile::RampUp;

    const std::string xml = "<PersonaDef schemaVersion=\"1\" id=\"rt\" displayName=\"RT\" category=\"Generic\" "
                            "description=\"\" menuDesc=\"\">"
        + fillDefaultsToXml (d) + "</PersonaDef>";
    auto r = loadPersonaXml (xml);
    auto* p = std::get_if<PersonaDef> (&r);
    REQUIRE (p != nullptr);
    const FillDials& b = p->fillDefaults;
    REQUIRE (b.densityScale == 1.1f);
    REQUIRE (b.shuffle == 0.6f);
    REQUIRE (b.doubleStrokes == 0.3f);
    REQUIRE (b.fillType == FillType::Groove);
    REQUIRE (b.tomDirection == TomDirection::Random);
    REQUIRE (b.stopMode == StopMode::Downbeat);
    REQUIRE (b.hihatFoot == HihatFoot::Eighth);
    REQUIRE (b.noGroove == true);
    REQUIRE (b.endCrash == 0.4f);
    REQUIRE (b.lengthBeats == 3);
    REQUIRE (b.powerProfile == FillPowerProfile::RampUp);
    REQUIRE (b.styleDrummerBalance == 0.7f);
}

TEST_CASE ("a percussionist says so in its file, and an unknown role is refused", "[io][percussion]")
{
    const auto make = [] (const std::string& role) {
        return "<PersonaDef schemaVersion=\"1\" id=\"pc1\" displayName=\"P\" category=\"Generic\"" + role + "/>";
    };
    auto drummer = loadPersonaXml (make (""));
    REQUIRE (std::holds_alternative<PersonaDef> (drummer));
    CHECK_FALSE (std::get<PersonaDef> (drummer).percussionist);
    CHECK (personaToXml (std::get<PersonaDef> (drummer)).find ("role") == std::string::npos);
    auto percu = loadPersonaXml (make (" role=\"percussion\""));
    REQUIRE (std::holds_alternative<PersonaDef> (percu));
    CHECK (std::get<PersonaDef> (percu).percussionist);
    auto again = loadPersonaXml (personaToXml (std::get<PersonaDef> (percu)));
    REQUIRE (std::holds_alternative<PersonaDef> (again));
    CHECK (std::get<PersonaDef> (again).percussionist);
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (make (" role=\"bagpiper\""))));
}

TEST_CASE ("a percussion style's lanes and fill round-trip; the percussionist plays them in its manner",
           "[io][percussion]")
{
    const std::string xml =
        "<PercussionStyleDef schemaVersion=\"1\" id=\"ps1\" displayName=\"Son\" family=\"Afro-Cuban\" "
        "description=\"A clave &amp; its bell\" stepsPerBeat=\"4\">"
        "<Lane piece=\"Claves\" limb=\"RightHand\" velMin=\"70\" velMax=\"95\" weights=\"1,0,0,1\" velJitter=\"0.2\">"
        "<Variant name=\"Two-three\" weight=\"2\" weights=\"0,0,1,0\"/></Lane>"
        "<Fill><Lane piece=\"CongaHigh\" limb=\"LeftHand\" velMin=\"60\" velMax=\"110\" weights=\"0,0,0.5,1\"/></Fill>"
        "<SuggestedPersona id=\"vbn8y052\"/></PercussionStyleDef>";
    auto r = loadPercussionStyleXml (xml);
    REQUIRE (std::holds_alternative<PercussionStyleDef> (r));
    const auto& s = std::get<PercussionStyleDef> (r);
    CHECK (s.displayName == "Son");
    CHECK (s.family == "Afro-Cuban");
    CHECK (s.description == "A clave & its bell");
    CHECK (s.suggestedPersonas == std::vector<std::string>{ "vbn8y052" });
    const auto& p = s.part;
    CHECK (p.stepsPerBeat == 4);
    REQUIRE (p.lanes.size() == 1);
    CHECK (p.lanes[0].piece == Piece::Claves);
    CHECK (p.lanes[0].weights == std::vector<float>{ 1, 0, 0, 1 });
    REQUIRE (p.lanes[0].variants.size() == 1);
    REQUIRE (p.fill.size() == 1);
    CHECK (p.fill[0].piece == Piece::CongaHigh);
    auto again = loadPercussionStyleXml (percussionStyleToXml (s));
    REQUIRE (std::holds_alternative<PercussionStyleDef> (again));
    const auto& q = std::get<PercussionStyleDef> (again);
    CHECK (q.description == s.description);
    CHECK (q.suggestedPersonas == s.suggestedPersonas);
    CHECK (q.part.lanes.size() == 1);
    CHECK (q.part.lanes[0].variants.size() == 1);
    CHECK (q.part.fill.size() == 1);
    CHECK (q.part.fill[0].weights == std::vector<float>{ 0, 0, 0.5f, 1 });

    // A percussionist plays the style; a drummer does not take it.
    PersonaDef perc;
    perc.percussionist = true;
    CHECK (withPercussionStyle (perc, s).percussion.lanes.size() == 1);
    CHECK (withPercussionStyle (PersonaDef{}, s).percussion.lanes.empty());

    // A style plays something, and says what it is.
    CHECK (std::holds_alternative<LoadError> (loadPercussionStyleXml (
        "<PercussionStyleDef schemaVersion=\"1\" id=\"ps2\" displayName=\"E\" family=\"F\"/>")));
    CHECK (std::holds_alternative<LoadError> (loadPercussionStyleXml (
        "<PercussionStyleDef schemaVersion=\"1\" id=\"ps3\" displayName=\"E\"><Lane piece=\"Claves\" "
        "limb=\"Percussion\" velMin=\"70\" velMax=\"95\" weights=\"1\"/></PercussionStyleDef>")));
    // A persona no longer carries a rhythm of its own.
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (
        "<PersonaDef schemaVersion=\"1\" id=\"pc2\" displayName=\"P\" category=\"Generic\" role=\"percussion\">"
        "<Percussion stepsPerBeat=\"4\"/></PersonaDef>")));
}

TEST_CASE ("a percussion style's lanes for one meter round-trip in their own Meter block", "[io][percussion][meter]")
{
    const std::string xml =
        "<PercussionStyleDef schemaVersion=\"1\" id=\"ps4\" displayName=\"P\" family=\"F\" stepsPerBeat=\"4\">"
        "<Lane piece=\"HandDrum1Bass\" limb=\"Percussion\" velMin=\"70\" velMax=\"95\" weights=\"1,0,0,0\"/>"
        "<Meter num=\"9\" den=\"8\">"
        "<Lane piece=\"HandDrum1Bass\" limb=\"Percussion\" velMin=\"80\" velMax=\"100\" weights=\"1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0\"/>"
        "<Lane piece=\"HandDrum1Open\" limb=\"Percussion\" velMin=\"60\" velMax=\"90\" weights=\"0,0,0,0,0,0,0,0,1,0,0,0,0,0,1,0,0,0\"/>"
        "</Meter></PercussionStyleDef>";
    auto r = loadPercussionStyleXml (xml);
    REQUIRE (std::holds_alternative<PercussionStyleDef> (r));
    const auto& p = std::get<PercussionStyleDef> (r).part;
    REQUIRE (p.lanes.size() == 1);
    REQUIRE (p.meters.size() == 1);
    CHECK (p.meters[0].sig == std::make_pair<std::uint8_t, std::uint8_t> (9, 8));
    REQUIRE (p.meters[0].lanes.size() == 2);
    CHECK (p.meters[0].lanes[1].piece == Piece::HandDrum1Open);
    CHECK (p.meters[0].lanes[0].weights.size() == 18);

    auto again = loadPercussionStyleXml (percussionStyleToXml (std::get<PercussionStyleDef> (r)));
    REQUIRE (std::holds_alternative<PercussionStyleDef> (again));
    const auto& q = std::get<PercussionStyleDef> (again).part;
    REQUIRE (q.meters.size() == 1);
    CHECK (q.meters[0].sig == p.meters[0].sig);
    CHECK (q.meters[0].lanes.size() == 2);
    CHECK (q.meters[0].lanes[1].weights == p.meters[0].lanes[1].weights);

    // A Meter block needs a real meter.
    auto bad = xml;
    bad.replace (bad.find ("num=\"9\""), 7, "num=\"0\"");
    CHECK (std::holds_alternative<LoadError> (loadPercussionStyleXml (bad)));
}

TEST_CASE ("personaToXml round-trips a drummer through loadPersonaXml", "[io]")
{
    // A rich inline persona (no file dependency): Feel w/ pocket, LeadHand,
    // Rudiment w/ preferred, a section mood, and fill defaults.
    const std::string src =
        "<PersonaDef schemaVersion=\"1\" id=\"zz9x\" displayName=\"RT\" category=\"Generic\" "
        "description=\"a & b < c\" menuDesc=\"desc\" recommendedKit=\"kk1\" instruments=\"Darbuka|Riq\">"
        "<PreferredTimeSig num=\"7\" den=\"8\"/>"
        "<FillDefaults simplify=\"0.7\" startCrash=\"0.4\"/>"
        "<Element kind=\"Feel\" enabled=\"true\" frozen=\"false\" timingStdMs=\"5\" powerVary=\"0.17\">"
        "<Pocket piece=\"Snare\" ms=\"-5\"/><Pocket piece=\"Kick\" ms=\"-4\"/></Element>"
        "<Element kind=\"LeadHand\" enabled=\"true\" frozen=\"false\" threshold=\"0.85\" routeTo=\"Crash1\"/>"
        "<Element kind=\"Rudiment\" enabled=\"true\" frozen=\"false\" limb0=\"RightHand\" limb1=\"LeftHand\">"
        "<Preferred name=\"SingleStrokeRoll\"/></Element>"
        "<Moods><Mood id=\"mch1\" section=\"Chorus\" powerBias=\"0.15\" densityScale=\"1.05\"/></Moods>"
        "</PersonaDef>";
    auto first = loadPersonaXml (src);
    auto* a = std::get_if<PersonaDef> (&first);
    REQUIRE (a != nullptr);

    auto second = loadPersonaXml (personaToXml (*a));
    auto* b = std::get_if<PersonaDef> (&second);
    REQUIRE (b != nullptr);
    REQUIRE (b->id == a->id);
    REQUIRE (b->displayName == a->displayName);
    REQUIRE (b->category == a->category);
    REQUIRE (b->description == a->description);       // '&' '<' escaped + restored
    REQUIRE (b->menuDesc == a->menuDesc);
    REQUIRE (b->recommendedKit == a->recommendedKit);
    REQUIRE (a->instruments == std::vector<std::string>{ "Darbuka", "Riq" }); // the pad names it is written for
    REQUIRE (b->instruments == a->instruments);
    REQUIRE (b->preferredTimeSignatures == a->preferredTimeSignatures);
    REQUIRE (b->personality.size() == a->personality.size());
    REQUIRE (b->moods.size() == a->moods.size());
    REQUIRE (a->moods.size() == 1);
    const auto* fa = std::get_if<FeelElement> (&a->personality[0].element);
    const auto* fb = std::get_if<FeelElement> (&b->personality[0].element);
    REQUIRE (fa != nullptr);
    REQUIRE (fb != nullptr);
    REQUIRE (fb->pocketMsPerPiece == fa->pocketMsPerPiece);
    const auto* pa = std::get_if<LeadHandElement> (&a->personality[1].element);
    const auto* pb = std::get_if<LeadHandElement> (&b->personality[1].element);
    REQUIRE (pa != nullptr);
    REQUIRE (pb != nullptr);
    REQUIRE (pb->routeTo == pa->routeTo);
    REQUIRE (b->fillDefaults.simplify == a->fillDefaults.simplify);
}

TEST_CASE ("a style may only declare meters its lanes can play", "[io][meter]")
{
    // Lanes are written cell by cell for the style's own bar: a declared meter
    // with another cell count would cram (or cut) that bar -- 4/4 lanes in 7/8.
    StyleDef s;
    s.id = "m";
    s.displayName = "M";
    s.timeSignature = { 4, 4 };
    s.subdivision = 16;
    Lane k;
    k.piece = Piece::Kick;
    k.limb = Limb::RightFoot;
    k.weights = std::vector<float> (16, 0.0f);
    k.velocity = { 90, 110 };
    s.lanes.push_back (k);

    s.supportedTimeSignatures = { { 4, 4 }, { 8, 8 } }; // 8/8 @16 = 16 cells too
    CHECK (std::holds_alternative<StyleDef> (loadStyleXml (styleToXml (s))));

    s.supportedTimeSignatures = { { 4, 4 }, { 7, 8 } }; // 14 cells
    const auto r = loadStyleXml (styleToXml (s));
    REQUIRE (std::holds_alternative<LoadError> (r));
    CHECK (std::get<LoadError> (r).kind == LoadError::Kind::BadValue);
}

TEST_CASE ("a style's meter has a note value for its denominator, or the style is refused", "[io][meter]")
{
    StyleDef s;
    s.id = "d";
    s.displayName = "D";
    s.subdivision = 16;
    Lane k;
    k.piece = Piece::Kick;
    k.limb = Limb::RightFoot;
    k.weights = std::vector<float> (16, 0.0f);
    k.velocity = { 90, 110 };
    s.lanes.push_back (k);
    for (const std::uint8_t den : { 0, 3, 5, 6, 7, 12 })
    {
        INFO ((int) den);
        s.timeSignature = { 4, den }; // no note lasts a sixth of a whole: 4/6 is no meter
        CHECK (std::holds_alternative<LoadError> (loadStyleXml (styleToXml (s))));
    }
    s.timeSignature = { 4, 4 };
    s.supportedTimeSignatures = { { 4, 4 }, { 3, 6 } };
    CHECK (std::holds_alternative<LoadError> (loadStyleXml (styleToXml (s))));
}

TEST_CASE ("a hostile, deeply nested file is refused, not a stack overflow", "[io][robust]")
{
    // 200000 levels fit in the 1 MiB file limit and would blow the stack of a recursive parse.
    std::string deep;
    for (int i = 0; i < 200000; ++i) deep += "<a>";
    for (int i = 0; i < 200000; ++i) deep += "</a>";
    CHECK_FALSE (parseXml (deep).has_value());
    CHECK (std::holds_alternative<LoadError> (loadStyleXml (deep)));
    // Reasonable nesting still parses.
    CHECK (parseXml ("<a><b><c><d/></c></b></a>").has_value());
}

TEST_CASE ("a Feel's weight factors round-trip; a bad list refuses the drummer", "[io][feel][weights]")
{
    const auto xml = [] (const std::string& attr) {
        return "<PersonaDef schemaVersion=\"1\" id=\"p\" displayName=\"P\" category=\"Generic\">"
               "<Element kind=\"Feel\" timingStdMs=\"2\" powerVary=\"0.1\""
            + attr + "><Pocket piece=\"Snare\" ms=\"8\"/></Element></PersonaDef>";
    };
    auto r = loadPersonaXml (xml (" strengthFactors=\"1,1.4,2\""));
    auto* p = std::get_if<PersonaDef> (&r);
    REQUIRE (p != nullptr);
    const auto& f = std::get<FeelElement> (p->personality[0].element);
    CHECK (f.strengthFactors == std::array<float, 3>{ 1.0f, 1.4f, 2.0f });
    auto back = loadPersonaXml (personaToXml (*p));
    REQUIRE (std::get_if<PersonaDef> (&back) != nullptr);
    CHECK (std::get<FeelElement> (std::get<PersonaDef> (back).personality[0].element).strengthFactors
           == f.strengthFactors);

    // Absent: the same pocket on every tick, and nothing written back.
    auto plain = loadPersonaXml (xml (""));
    REQUIRE (std::get_if<PersonaDef> (&plain) != nullptr);
    CHECK (std::get<FeelElement> (std::get<PersonaDef> (plain).personality[0].element).strengthFactors
           == std::array<float, 3>{ 1.0f, 1.0f, 1.0f });
    CHECK (personaToXml (std::get<PersonaDef> (plain)).find ("strengthFactors") == std::string::npos);

    for (const char* bad : { " strengthFactors=\"1,2\"", " strengthFactors=\"1,2,3,4\"", " strengthFactors=\"1,x,2\"",
                             " strengthFactors=\"1,-1,2\"", " strengthFactors=\"1,9,2\"" })
    {
        INFO (bad);
        CHECK (std::get_if<LoadError> (&r) == nullptr);
        auto e = loadPersonaXml (xml (bad));
        CHECK (std::get_if<PersonaDef> (&e) == nullptr);
    }
}

TEST_CASE ("a lead hand's hi-hat foot round-trips; an unknown one refuses the drummer", "[io][leadhand]")
{
    const auto xml = [] (const std::string& attr) {
        return "<PersonaDef schemaVersion=\"1\" id=\"p\" displayName=\"P\" category=\"Generic\">"
               "<Element kind=\"LeadHand\" threshold=\"0.7\" routeTo=\"Ride\""
            + attr + "/></PersonaDef>";
    };
    for (const auto& [attr, want] :
         std::vector<std::pair<std::string, HihatFoot>>{ { "", HihatFoot::Off },
                                                         { " foot=\"Quarter\"", HihatFoot::Quarter },
                                                         { " foot=\"Eighth\"", HihatFoot::Eighth },
                                                         { " foot=\"Backbeat\"", HihatFoot::Backbeat } })
    {
        INFO (attr);
        auto r = loadPersonaXml (xml (attr));
        auto* p = std::get_if<PersonaDef> (&r);
        REQUIRE (p != nullptr);
        CHECK (std::get<LeadHandElement> (p->personality[0].element).foot == want);
        auto back = loadPersonaXml (personaToXml (*p));
        REQUIRE (std::get_if<PersonaDef> (&back) != nullptr);
        CHECK (std::get<LeadHandElement> (std::get<PersonaDef> (back).personality[0].element).foot == want);
    }
    auto bad = loadPersonaXml (xml (" foot=\"Sixteenth\""));
    CHECK (std::get_if<PersonaDef> (&bad) == nullptr);

    // The fill's hi-hat foot takes the backbeat too.
    FillDials d;
    d.hihatFoot = HihatFoot::Backbeat;
    PersonaDef p;
    p.id = "f";
    p.displayName = "F";
    p.fillDefaults = d;
    auto r = loadPersonaXml (personaToXml (p));
    REQUIRE (std::get_if<PersonaDef> (&r) != nullptr);
    CHECK (std::get<PersonaDef> (r).fillDefaults.hihatFoot == HihatFoot::Backbeat);
}

TEST_CASE ("a percussionist's lane may follow the style's groove instead of its own weights", "[io][percussion]")
{
    const std::string xml =
        "<PercussionStyleDef schemaVersion=\"1\" id=\"ps5\" displayName=\"P\" family=\"F\" stepsPerBeat=\"4\">"
        "<Lane piece=\"CongaLow\" limb=\"Percussion\" velMin=\"70\" velMax=\"95\" follow=\"kick\" amount=\"0.8\"/>"
        "<Lane piece=\"Bongo\" limb=\"Percussion\" velMin=\"60\" velMax=\"80\" follow=\"offbeat\"/>"
        "</PercussionStyleDef>";
    auto r = loadPercussionStyleXml (xml);
    REQUIRE (std::holds_alternative<PercussionStyleDef> (r));
    const auto& lanes = std::get<PercussionStyleDef> (r).part.lanes;
    REQUIRE (lanes.size() == 2);
    CHECK (lanes[0].follow == Lane::Follow::Kick);
    CHECK (lanes[0].amount == 0.8f);
    CHECK (lanes[1].follow == Lane::Follow::Offbeat);
    CHECK (lanes[1].amount == 1.0f);

    auto again = loadPercussionStyleXml (percussionStyleToXml (std::get<PercussionStyleDef> (r)));
    REQUIRE (std::holds_alternative<PercussionStyleDef> (again));
    const auto& back = std::get<PercussionStyleDef> (again).part.lanes;
    CHECK (back[0].follow == Lane::Follow::Kick);
    CHECK (back[0].amount == 0.8f);

    auto bad = xml;
    bad.replace (bad.find ("follow=\"kick\""), 13, "follow=\"bass\"");
    CHECK (std::holds_alternative<LoadError> (loadPercussionStyleXml (bad)));

    // The drummer's accents, its rests, or another lane of the part (feet on the strong palmas).
    const auto more = loadPercussionStyleXml (
        "<PercussionStyleDef schemaVersion=\"1\" id=\"ps6\" displayName=\"P\" family=\"F\">"
        "<Lane piece=\"HandClap\" limb=\"Percussion\" velMin=\"60\" velMax=\"110\" weights=\"1,1,1,1\"/>"
        "<Lane piece=\"Cowbell\" limb=\"Percussion\" velMin=\"60\" velMax=\"80\" follow=\"accent\"/>"
        "<Lane piece=\"Bongo\" limb=\"Percussion\" velMin=\"60\" velMax=\"80\" follow=\"rest\" amount=\"0.5\"/>"
        "<Lane piece=\"HandDrum1Bass\" limb=\"Percussion\" velMin=\"70\" velMax=\"90\" follow=\"lane\" "
        "lane=\"HandClap\" minVel=\"90\"/></PercussionStyleDef>");
    REQUIRE (std::holds_alternative<PercussionStyleDef> (more));
    const auto& m = std::get<PercussionStyleDef> (more).part.lanes;
    CHECK (m[1].follow == Lane::Follow::Accent);
    CHECK (m[2].follow == Lane::Follow::Rest);
    CHECK (m[3].follow == Lane::Follow::Lane);
    CHECK (m[3].followPiece == Piece::HandClap);
    CHECK (m[3].followMinVel == 90);
    const auto moreBack = loadPercussionStyleXml (percussionStyleToXml (std::get<PercussionStyleDef> (more)));
    REQUIRE (std::holds_alternative<PercussionStyleDef> (moreBack));
    const auto& mb = std::get<PercussionStyleDef> (moreBack).part.lanes;
    CHECK (mb[1].follow == Lane::Follow::Accent);
    CHECK (mb[2].follow == Lane::Follow::Rest);
    CHECK (mb[3].followPiece == Piece::HandClap);
    CHECK (mb[3].followMinVel == 90);
    // A rule instead of steps: k strokes spread evenly over n, the start turned (the euclidean
    // rhythms; the 12/8 bembé bell is 7 over 12 started on its 8th step).
    const auto rules = loadPercussionStyleXml (
        "<PercussionStyleDef schemaVersion=\"1\" id=\"ps8\" displayName=\"P\" family=\"F\">"
        "<Lane piece=\"Cowbell\" limb=\"Percussion\" velMin=\"60\" velMax=\"80\" euclid=\"3,8\"/>"
        "<Lane piece=\"Agogo\" limb=\"Percussion\" velMin=\"60\" velMax=\"80\" euclid=\"7,12,7\"/>"
        "</PercussionStyleDef>");
    REQUIRE (std::holds_alternative<PercussionStyleDef> (rules));
    const auto& eu = std::get<PercussionStyleDef> (rules).part.lanes;
    CHECK (eu[0].weights == std::vector<float>{ 1, 0, 0, 1, 0, 0, 1, 0 }); // the tresillo
    CHECK (eu[1].weights == std::vector<float>{ 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 }); // the bembé bell
    const auto rulesBack = loadPercussionStyleXml (percussionStyleToXml (std::get<PercussionStyleDef> (rules)));
    REQUIRE (std::holds_alternative<PercussionStyleDef> (rulesBack));
    CHECK (std::get<PercussionStyleDef> (rulesBack).part.lanes[1].weights == eu[1].weights);
    CHECK (percussionStyleToXml (std::get<PercussionStyleDef> (rules)).find ("euclid=\"7,12,7\"") != std::string::npos);
    for (const char* bad : { "euclid=\"9,8\"", "euclid=\"3\"", "euclid=\"3,0\"", "euclid=\"x,8\"" })
    {
        INFO (bad);
        CHECK (std::holds_alternative<LoadError> (loadPercussionStyleXml (
            std::string ("<PercussionStyleDef schemaVersion=\"1\" id=\"ps9\" displayName=\"P\" family=\"F\">"
                         "<Lane piece=\"Cowbell\" limb=\"Percussion\" velMin=\"60\" velMax=\"80\" ")
            + bad + "/></PercussionStyleDef>")));
    }

    // follow="lane" names the lane it follows.
    CHECK (std::holds_alternative<LoadError> (loadPercussionStyleXml (
        "<PercussionStyleDef schemaVersion=\"1\" id=\"ps7\" displayName=\"P\" family=\"F\">"
        "<Lane piece=\"Bongo\" limb=\"Percussion\" velMin=\"60\" velMax=\"80\" follow=\"lane\"/></PercussionStyleDef>")));
}
