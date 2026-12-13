// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Intro dials: the
// drummer's default intro (count-in, body, roll pickup) and a per-part override,
// through XML, the DAW project state and linked parts.
#include "dp_model/io.hpp"
#include "dp_model/song_structure.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

using namespace dp;

namespace
{
const char* kPersona =
    R"(<PersonaDef schemaVersion="1" id="ab12cd34" displayName="T" category="Custom">%INTRO%</PersonaDef>)";

std::string persona (const std::string& intro)
{
    std::string s = kPersona;
    s.replace (s.find ("%INTRO%"), 7, intro);
    return s;
}
} // namespace

TEST_CASE ("a drummer without IntroDefaults counts in with sticks and rolls into the song", "[intro]")
{
    const auto r = loadPersonaXml (persona (""));
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    const auto& d = std::get<PersonaDef> (r).introDefaults;
    CHECK (d.countIn == CountIn::Sticks);
    CHECK (d.body == IntroBody::Groove);
    CHECK (d.pickup == IntroPickup::Roll);
    CHECK (std::get<PersonaDef> (r).outroDefaults.ending == Ending::Crash);
    CHECK (std::get<PersonaDef> (r).outroDefaults.bars == 1);
}

TEST_CASE ("IntroDefaults load, and survive a save round trip", "[intro]")
{
    const auto r = loadPersonaXml (persona (
        R"(<IntroDefaults countIn="Hihat" body="Ride" pickup="Flam"/><OutroDefaults ending="Fade" bars="3"/>)"));
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    const auto& p = std::get<PersonaDef> (r);
    CHECK (p.introDefaults.countIn == CountIn::Hihat);
    CHECK (p.introDefaults.body == IntroBody::Ride);
    CHECK (p.introDefaults.pickup == IntroPickup::Flam);
    CHECK (p.outroDefaults.ending == Ending::Fade);
    CHECK (p.outroDefaults.bars == 3);

    const auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (std::get<PersonaDef> (back).introDefaults == p.introDefaults);
    CHECK (std::get<PersonaDef> (back).outroDefaults == p.outroDefaults);

    // The former switch still reads: off is no pickup, on the roll.
    const auto old = loadPersonaXml (persona (R"(<IntroDefaults rollPickup="false"/>)"));
    REQUIRE (std::holds_alternative<PersonaDef> (old));
    CHECK (std::get<PersonaDef> (old).introDefaults.pickup == IntroPickup::None);
}

TEST_CASE ("an unknown intro value is rejected, not guessed", "[intro]")
{
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (persona (R"(<IntroDefaults countIn="Cowbell"/>)"))));
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (persona (R"(<IntroDefaults body="Solo"/>)"))));
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (persona (R"(<IntroDefaults pickup="Gong"/>)"))));
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (persona (R"(<OutroDefaults ending="Loop"/>)"))));
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (persona (R"(<OutroDefaults bars="0"/>)"))));
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (persona (R"(<OutroDefaults bars="5"/>)"))));
}

TEST_CASE ("a part's intro override is saved with the project and inherited by linked parts", "[intro]")
{
    Part intro;
    intro.kind = SectionKind::Intro;
    intro.bars = 2;
    intro.introOverride = IntroDials{ CountIn::None, IntroBody::Ride, IntroPickup::Toms };
    intro.simplify = 0.4f;
    intro.percussion.simplify = 0.6f;
    Part linked;
    linked.kind = SectionKind::Intro;
    linked.linkedTo = 0;
    const SongStructure s ({ intro, linked });

    const auto back = parseStructure (serializeStructure (s));
    REQUIRE (back.parts().size() == 2);
    REQUIRE (back.parts()[0].introOverride.has_value());
    CHECK (*back.parts()[0].introOverride == *intro.introOverride);
    CHECK_FALSE (back.parts()[1].introOverride.has_value());
    CHECK (back.parts()[0].simplify == intro.simplify);
    CHECK (back.parts()[0].percussion.simplify == intro.percussion.simplify);
    CHECK (back.resolveSimplify (1) == intro.simplify); // via the link
    CHECK (percussionView (back, true, "x").parts()[0].simplify == intro.percussion.simplify);

    const IntroDials drummer{}; // sticks + groove + roll
    CHECK (back.resolveIntroDials (0, drummer) == *intro.introOverride); // its own
    CHECK (back.resolveIntroDials (1, drummer) == *intro.introOverride); // via the link
    CHECK (SongStructure ({ Part{} }).resolveIntroDials (0, drummer) == drummer); // none: the drummer's
}

TEST_CASE ("a part's ending override is saved with the project and inherited by linked parts", "[intro]")
{
    Part outro;
    outro.kind = SectionKind::Outro;
    outro.outroOverride = OutroDials{ Ending::Big, 3 };
    Part linked;
    linked.kind = SectionKind::Outro;
    linked.linkedTo = 0;
    const auto back = parseStructure (serializeStructure (SongStructure ({ outro, linked })));
    REQUIRE (back.parts()[0].outroOverride.has_value());
    CHECK (back.parts()[0].outroOverride->ending == Ending::Big);
    CHECK (back.parts()[0].outroOverride->bars == 3);
    const OutroDials drummer{ Ending::Hit };
    CHECK (back.resolveOutroDials (1, drummer).ending == Ending::Big); // via the link
    CHECK (SongStructure ({ Part{} }).resolveOutroDials (0, drummer) == drummer);
}

TEST_CASE ("the shipped drummers count in on the sticks, and lead in and end each their own way", "[intro][assets]")
{
    std::set<IntroPickup> pickups;
    std::set<Ending> endings;
    int drummers = 0;
    for (const auto& f : std::filesystem::directory_iterator (std::filesystem::path (DP_ASSETS_XML_DIR) / "personas"))
    {
        std::ifstream in (f.path());
        std::stringstream ss;
        ss << in.rdbuf();
        const auto r = loadPersonaXml (ss.str());
        REQUIRE (std::holds_alternative<PersonaDef> (r));
        const auto& p = std::get<PersonaDef> (r);
        if (p.soundless) continue;
        INFO (f.path().filename().string());
        CHECK (p.introDefaults.countIn == CountIn::Sticks);
        if (p.outroDefaults.ending == Ending::Fade) CHECK (p.outroDefaults.bars >= 2); // a fade fades
        if (p.percussionist) continue;
        ++drummers;
        pickups.insert (p.introDefaults.pickup);
        endings.insert (p.outroDefaults.ending);
    }
    REQUIRE (drummers > 20);
    CHECK (pickups.size() >= 5);
    CHECK (endings.size() >= 4);
}
