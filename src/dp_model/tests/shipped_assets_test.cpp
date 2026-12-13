// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_model/io.hpp"
#include "dp_model/kit_edit.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>

using namespace dp;

namespace
{
std::string slurp (const std::string& path)
{
    std::ifstream f (path);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Asset ids are private short UUIDs (8 chars, Crockford base32 lowercased),
// not the human file stem. Tests assert the FORM, never a frozen value.
bool isShortId (const std::string& s)
{
    if (s.size() != 8) return false;
    for (char c : s)
        if (std::string ("0123456789abcdefghjkmnpqrstvwxyz").find (c) == std::string::npos) return false;
    return true;
}

std::string assetsDir()
{
#ifdef DP_ASSETS_XML_DIR
    return DP_ASSETS_XML_DIR;
#else
    return "assets-xml";
#endif
}

// Kit->Bridge->MIDI: a piece's GM note in the kit, then the bridge's note_map
// (identity when absent).
std::uint8_t bridgeNote (const BridgeDef& b, std::uint8_t gmNote)
{
    auto it = b.noteMap.find (gmNote);
    return it == b.noteMap.end() ? gmNote : it->second;
}

std::uint8_t kitGmNote (const KitDef& k, Piece p)
{
    for (const auto& kp : k.pieces)
        if (kp.piece == p) return kp.gmNote;
    return 0;
}
} // namespace

TEST_CASE ("shipped assets load and map Kit->Bridge->MIDI", "[shipped]")
{
    const auto dir = assetsDir();

    auto kitR = loadKitXml (slurp (dir + "/kits/full_gm.xml"));
    auto* kit = std::get_if<KitDef> (&kitR);
    REQUIRE (kit != nullptr);           // the shipped asset loads cleanly
    REQUIRE (isShortId (kit->id));
    // Full GM = every drum piece General MIDI names: not the slots, the half-open hat, the
    // rototoms nor the brushes (GM has no key of their own; an import would give them another
    // piece's sound).
    for (int i = 0; i < kNumPieces; ++i)
    {
        const auto p = (Piece) i;
        INFO (toString (p));
        CHECK ((findKitPiece (*kit, p) != nullptr) == hasOwnGmKey (p));
    }

    // Kit stores canonical GM notes.
    REQUIRE (kitGmNote (*kit, Piece::Kick) == 36);
    REQUIRE (kitGmNote (*kit, Piece::Snare) == 38);
    REQUIRE (kitGmNote (*kit, Piece::ClosedHat) == 42);

    // MT-Power is pure GM identity: Kit->Bridge->MIDI == the kit's GM note.
    auto mtR = loadBridgeXml (slurp (dir + "/bridges/mt_power_drumkit_2.xml"));
    auto* mt = std::get_if<BridgeDef> (&mtR);
    REQUIRE (mt != nullptr);
    REQUIRE (mt->noteMap.empty());
    REQUIRE (bridgeNote (*mt, kitGmNote (*kit, Piece::Kick)) == 36);
    REQUIRE (bridgeNote (*mt, kitGmNote (*kit, Piece::Snare)) == 38);

    // SD3 remaps 52/55/56 to themselves (identity entries) and is identity
    // elsewhere -- the mapping result still equals the kit's GM note.
    auto sdR = loadBridgeXml (slurp (dir + "/bridges/superior_drummer_3.xml"));
    auto* sd = std::get_if<BridgeDef> (&sdR);
    REQUIRE (sd != nullptr);
    REQUIRE (sd->noteMap.size() == 3);
    REQUIRE (bridgeNote (*sd, kitGmNote (*kit, Piece::China)) == 52);
    REQUIRE (bridgeNote (*sd, kitGmNote (*kit, Piece::Cowbell)) == 56);
    REQUIRE (bridgeNote (*sd, kitGmNote (*kit, Piece::Kick)) == 36); // identity
    REQUIRE (sd->hihatUseCc == true);
}

TEST_CASE ("every shipped kit and bridge loads without error", "[shipped]")
{
    const auto dir = assetsDir();
    const char* kits[] = { "basic",      "full_gm",   "jazz_minimal", "metal",
                           "percussion", "prog_rock", "rock_big",     "standard" };
    for (auto* name : kits)
    {
        auto r = loadKitXml (slurp (dir + "/kits/" + name + ".xml"));
        INFO ("kit: " << name);
        REQUIRE (std::get_if<KitDef> (&r) != nullptr);
    }
    const char* bridges[] = { "addictive_drums_2",  "bfd",   "decent_sampler_gm", "drumgizmo", "gm_channel10",
                              "mt_power_drumkit_2", "ssd55", "superior_drummer_3" };
    for (auto* name : bridges)
    {
        auto r = loadBridgeXml (slurp (dir + "/bridges/" + name + ".xml"));
        INFO ("bridge: " << name);
        REQUIRE (std::get_if<BridgeDef> (&r) != nullptr);
    }
}

TEST_CASE ("the style menu has a few full families, not many with one or two styles", "[shipped][families]")
{
    namespace fs = std::filesystem;
    std::map<std::string, int> families;
    for (const auto& e : fs::directory_iterator (assetsDir() + "/styles"))
    {
        auto r = loadStyleXml (slurp (e.path().string()));
        REQUIRE (std::get_if<StyleDef> (&r) != nullptr);
        ++families[std::get<StyleDef> (r).family];
    }
    CHECK (families.size() <= 13); // rock by era (four), metal and prog apart, polyrhythms
    for (const auto& [name, n] : families)
    {
        INFO (name);
        CHECK (n >= 4); // a sub-menu of one or two styles is clutter
    }
}

TEST_CASE ("every style suggests one to four shipped drummers", "[shipped][suggested]")
{
    namespace fs = std::filesystem;
    std::set<std::string> personas;
    for (const auto& e : fs::directory_iterator (assetsDir() + "/personas"))
    {
        const auto r = loadPersonaXml (slurp (e.path().string()));
        if (const auto* p = std::get_if<PersonaDef> (&r)) personas.insert (p->id);
    }
    for (const auto& e : fs::directory_iterator (assetsDir() + "/styles"))
    {
        const auto r = loadStyleXml (slurp (e.path().string()));
        const auto* s = std::get_if<StyleDef> (&r);
        REQUIRE (s != nullptr);
        INFO (e.path().filename().string());
        CHECK (! s->suggestedPersonas.empty());
        CHECK (s->suggestedPersonas.size() <= 4);
        for (const auto& id : s->suggestedPersonas) CHECK (personas.count (id) == 1);
    }
}

TEST_CASE ("loadStyle parses basic_rock with lanes and fill rules", "[shipped]")
{
    auto r = loadStyleXml (slurp (assetsDir() + "/styles/basic_rock.xml"));
    auto* s = std::get_if<StyleDef> (&r);
    REQUIRE (s != nullptr);
    REQUIRE (isShortId (s->id));
    REQUIRE (s->family == "Rock 70s");
    REQUIRE (s->timeSignature == TimeSig{ 4, 4 });
    REQUIRE (s->subdivision == 16);
    REQUIRE (s->lanes.size() == 3);
    REQUIRE (s->lanes[0].piece == Piece::Kick);
    REQUIRE (s->lanes[0].limb == Limb::RightFoot);
    REQUIRE (s->lanes[0].weights.size() == 16);
    REQUIRE (s->lanes[0].velocity == std::pair<std::uint8_t, std::uint8_t>{ 90, 110 });
    REQUIRE (s->fillRules.pieces.size() == 5);
    REQUIRE (s->suggestedPersonas.size() == 2);
}

TEST_CASE ("loadStyle parses odd 7/8 with a beat grouping", "[shipped]")
{
    auto r = loadStyleXml (slurp (assetsDir() + "/styles/odd_7_8.xml"));
    auto* s = std::get_if<StyleDef> (&r);
    REQUIRE (s != nullptr);
    REQUIRE (s->timeSignature == TimeSig{ 7, 8 });
    REQUIRE (s->beatGrouping.has_value());
    REQUIRE (*s->beatGrouping == std::vector<std::uint8_t>{ 2, 2, 3 });
}

TEST_CASE ("loadPersona parses bolt's personality and section overrides", "[shipped]")
{
    auto r = loadPersonaXml (slurp (assetsDir() + "/personas/bolt.xml"));
    auto* p = std::get_if<PersonaDef> (&r);
    REQUIRE (p != nullptr);
    REQUIRE (isShortId (p->id));
    REQUIRE (p->category == Category::Generic);
    REQUIRE (p->recommendedKit.has_value());
    REQUIRE (isShortId (*p->recommendedKit));
    REQUIRE (p->personality.size() == 5); // the 4 habits + its Accents
    REQUIRE (std::holds_alternative<AccentElement> (p->personality.back().element));
    REQUIRE (p->energy == 0.6f);
    // First element is Feel with a 3-entry pocket map.
    const auto* feel = std::get_if<FeelElement> (&p->personality[0].element);
    REQUIRE (feel != nullptr);
    REQUIRE (feel->pocketMsPerPiece.size() == 3);
    REQUIRE (feel->pocketMsPerPiece.at (Piece::Snare) == -5.0f);
    // Section moods parsed.
    const Mood* chorus = sectionMood (*p, SectionKind::Chorus);
    REQUIRE (chorus != nullptr);
    REQUIRE (chorus->powerBias == 0.15f);
}

TEST_CASE ("selected personas preserve observed player-profile traits", "[shipped][personas]")
{
    auto loadPersonaAsset = [] (const char* name) {
        auto r = loadPersonaXml (slurp (assetsDir() + "/personas/" + name + ".xml"));
        auto* p = std::get_if<PersonaDef> (&r);
        REQUIRE (p != nullptr);
        return *p;
    };

    auto hasTomRedirectFromSnare = [] (const PersonaDef& p) {
        for (const auto& e : p.personality)
        {
            if (const auto* tr = std::get_if<TomRedirectElement> (&e.element))
                if (tr->from == TomRedirectElement::From::Snare) return true;
        }
        return false;
    };

    auto kai = loadPersonaAsset ("kai");
    REQUIRE (kai.fillDefaults.tomFocus >= 0.8f);
    const auto* kaiLeadHand = static_cast<const LeadHandElement*> (nullptr);
    for (const auto& e : kai.personality)
        if (const auto* ph = std::get_if<LeadHandElement> (&e.element)) kaiLeadHand = ph;
    REQUIRE (kaiLeadHand != nullptr);
    REQUIRE (kaiLeadHand->routeTo == Piece::Ride);

    auto rex = loadPersonaAsset ("rex");
    REQUIRE (rex.fillDefaults.tomFocus >= 0.8f);
    REQUIRE (rex.fillDefaults.kickDoubles >= 0.8f);

    auto wes = loadPersonaAsset ("wes");
    REQUIRE (wes.fillDefaults.lengthBeats == 1);
    REQUIRE (wes.fillDefaults.ghosts >= 0.3f);

    auto buddy = loadPersonaAsset ("buddy");
    REQUIRE (buddy.fillDefaults.lengthBeats == 2);
    REQUIRE (buddy.fillDefaults.snareFocus >= 0.5f);
    REQUIRE (buddy.fillDefaults.tomFocus >= 0.5f);

    auto sess = loadPersonaAsset ("sess");
    REQUIRE (sess.fillDefaults.ghosts >= 0.5f);
    REQUIRE (sess.fillDefaults.stEmph >= 0.1f);

    auto jerry = loadPersonaAsset ("jerry");
    REQUIRE (hasTomRedirectFromSnare (jerry));
}

TEST_CASE ("all shipped assets load without error", "[shipped]")
{
    const auto dir = assetsDir();
    namespace fs = std::filesystem;
    int styles = 0, personas = 0;
    for (const auto& e : fs::directory_iterator (dir + "/styles"))
    {
        auto r = loadStyleXml (slurp (e.path().string()));
        INFO ("style: " << e.path().filename().string());
        REQUIRE (std::get_if<StyleDef> (&r) != nullptr);
        ++styles;
    }
    for (const auto& e : fs::directory_iterator (dir + "/personas"))
    {
        auto r = loadPersonaXml (slurp (e.path().string()));
        INFO ("persona: " << e.path().filename().string());
        REQUIRE (std::get_if<PersonaDef> (&r) != nullptr);
        ++personas;
    }
    // +6 Post-Punk styles (built from MIDI with dp_style_from_midi), +12 by era, +10 second wave,
    // +5 polyrhythms, +3 brush styles, +2 psychedelic (Psy's), +Cinematic Toms (Hans's)
    REQUIRE (styles == 89);
    // +Soundless +Dada (from MIDI) +Nour +Spanol (percussion slots) +Epic +Dan +Søren +Funky +Psy
    // +Mira +Teo (the two generic percussion manners) +Ravik (tabla) +Hans (cinematic)
    REQUIRE (personas == 42);

    // The percussion styles: each loads, stars percussionists only, and every percussionist has one.
    std::map<std::string, bool> percussionist; // persona id -> is a percussionist
    for (const auto& e : fs::directory_iterator (dir + "/personas"))
        if (const auto r = loadPersonaXml (slurp (e.path().string())); auto* p = std::get_if<PersonaDef> (&r))
            percussionist[p->id] = p->percussionist;
    std::set<std::string> starred, ids;
    for (const auto& e : fs::directory_iterator (dir + "/percussion"))
    {
        INFO ("percussion style: " << e.path().filename().string());
        const auto r = loadPercussionStyleXml (slurp (e.path().string()));
        const auto* s = std::get_if<PercussionStyleDef> (&r);
        REQUIRE (s != nullptr);
        CHECK (isShortId (s->id));
        CHECK (ids.insert (s->id).second);
        CHECK_FALSE (s->suggestedPersonas.empty());
        for (const auto& id : s->suggestedPersonas)
        {
            INFO (id);
            CHECK (percussionist[id]);
            starred.insert (id);
        }
    }
    for (const auto& [id, perc] : percussionist)
        if (perc)
        {
            INFO ("percussionist " << id);
            CHECK (starred.count (id));
        }

    // Kits and bridges too: a file that fails to load would silently vanish
    // from the plug-in's picker.
    int kits = 0, bridges = 0;
    for (const auto& e : fs::directory_iterator (dir + "/kits"))
    {
        INFO ("kit: " << e.path().filename().string());
        const auto r = loadKitXml (slurp (e.path().string()));
        REQUIRE (std::get_if<KitDef> (&r) != nullptr);
        ++kits;
    }
    for (const auto& e : fs::directory_iterator (dir + "/bridges"))
    {
        INFO ("bridge: " << e.path().filename().string());
        const auto r = loadBridgeXml (slurp (e.path().string()));
        REQUIRE (std::get_if<BridgeDef> (&r) != nullptr);
        ++bridges;
    }
    // 9 MIDI-only kits (+Compact, Dada's recommended kit), 2 FM sound kits and 2 of their variants
    // (eKit-Persona-1 Skins: no cymbal; eKit-Persona-2 Deep: the toms tuned down).
    REQUIRE (kits == 13);
    REQUIRE (bridges == 8);
}

TEST_CASE ("the developer guide's XML examples load", "[shipped][docs]")
{
    // The guide is what people copy to author a style or drummer: every
    // ```xml example in it must load, or the doc teaches a broken asset.
    const auto guide = slurp (assetsDir() + "/../docs/DEVELOPER_GUIDE.md");
    REQUIRE (! guide.empty());
    int examples = 0;
    for (std::size_t at = guide.find ("```xml"); at != std::string::npos; at = guide.find ("```xml", at + 1))
    {
        const auto begin = guide.find ('\n', at) + 1;
        const auto end = guide.find ("```", begin);
        REQUIRE (end != std::string::npos);
        const auto xml = guide.substr (begin, end - begin);
        INFO ("example:\n" << xml);
        if (xml.find ("<StyleDef") != std::string::npos)
        {
            const auto r = loadStyleXml (xml);
            if (const auto* e = std::get_if<LoadError> (&r)) FAIL_CHECK ("style example: " << e->message);
        }
        else if (xml.find ("<PersonaDef") != std::string::npos)
        {
            const auto r = loadPersonaXml (xml);
            if (const auto* e = std::get_if<LoadError> (&r)) FAIL_CHECK ("drummer example: " << e->message);
        }
        else
            continue;
        ++examples;
    }
    CHECK (examples >= 2); // a style and a drummer
}

TEST_CASE ("no shipped style writes two strong strokes for one of the drummer's limbs on one tick", "[shipped][limbs]")
{
    // The playability resolver keeps one stroke per limb per tick: a second
    // strong lane on that limb would be written and never heard (the mambo
    // claves once lost four strokes in five to the cowbell). Hand percussion a
    // drummer cannot also play goes on the Percussion limb, one player per piece.
    namespace fs = std::filesystem;
    for (const auto& e : fs::directory_iterator (assetsDir() + "/styles"))
    {
        auto r = loadStyleXml (slurp (e.path().string()));
        const auto* s = std::get_if<StyleDef> (&r);
        REQUIRE (s != nullptr);
        for (std::size_t a = 0; a < s->lanes.size(); ++a)
            for (std::size_t b = a + 1; b < s->lanes.size(); ++b)
            {
                const auto& la = s->lanes[a];
                const auto& lb = s->lanes[b];
                if (la.limb != lb.limb || la.limb == Limb::Percussion) continue;
                for (std::size_t t = 0; t < std::min (la.weights.size(), lb.weights.size()); ++t)
                {
                    INFO (e.path().filename().string() << ": " << toString (la.piece) << " and " << toString (lb.piece)
                                                       << " on " << toString (la.limb) << ", tick " << t);
                    CHECK_FALSE ((la.weights[t] >= 0.9f && lb.weights[t] >= 0.9f));
                }
            }
    }
}
