// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/drummer_edit.hpp"
#include "dp_model/io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace dp;

namespace
{
PersonaDef parse (const std::string& xml)
{
    auto r = loadPersonaXml (xml);
    auto* p = std::get_if<PersonaDef> (&r);
    REQUIRE (p != nullptr);
    return *p;
}

PersonaDef persona (const std::string& id, const std::string& name)
{
    return parse ("<PersonaDef schemaVersion=\"1\" id=\"" + id + "\" displayName=\"" + name
                  + "\" category=\"Generic\" description=\"x\">"
                    "<PreferredTimeSig num=\"4\" den=\"4\"/>"
                    "<Element kind=\"Feel\" enabled=\"true\" frozen=\"false\" timingStdMs=\"5\" powerVary=\"0.1\"/>"
                    "<Element kind=\"LeadHand\" enabled=\"true\" frozen=\"false\" threshold=\"0.8\" routeTo=\"Ride\"/>"
                    "</PersonaDef>");
}
} // namespace

TEST_CASE ("shortUuid is 8 Crockford-base32 chars and unique", "[drummer]")
{
    std::set<std::string> seen;
    for (int i = 0; i < 1000; ++i)
    {
        auto u = shortUuid();
        REQUIRE (u.size() == 8);
        for (char c : u) REQUIRE (std::string ("0123456789abcdefghjkmnpqrstvwxyz").find (c) != std::string::npos);
        seen.insert (u);
    }
    REQUIRE (seen.size() > 995); // collisions over 1000 draws are vanishingly rare
}

TEST_CASE ("makeDrummer clones, renames, and gives a fresh uuid", "[drummer]")
{
    auto base = persona ("marge", "Marge");
    auto d = makeDrummer (base, "My Marge", "my take", {}, {});
    REQUIRE (d.displayName == "My Marge");
    REQUIRE (d.menuDesc == "my take");
    REQUIRE (d.id != base.id);                  // fresh id, not the base's
    REQUIRE (d.id.size() == 8);                  // a short uuid
    REQUIRE (d.category == Category::Custom);
    REQUIRE (d.personality.size() == base.personality.size()); // base elements kept
}

TEST_CASE ("makeDrummer mixes section habits from donors", "[drummer]")
{
    auto base = persona ("marge", "Marge");
    auto boris = parse ("<PersonaDef schemaVersion=\"1\" id=\"boris\" displayName=\"Boris\" category=\"Generic\">"
                        "<Moods><Mood id=\"bch1\" section=\"Chorus\" powerBias=\"0.15\" densityScale=\"1.1\"/></Moods>"
                        "</PersonaDef>");
    std::map<SectionKind, PersonaDef> bs{ { SectionKind::Chorus, boris } };
    auto d = makeDrummer (base, "Mix", "", bs, {});
    const Mood* m = sectionMood (d, SectionKind::Chorus);
    REQUIRE (m != nullptr);
    REQUIRE (m->powerBias == 0.15f);
    int chorus = 0;
    for (const auto& x : d.moods) chorus += x.section == SectionKind::Chorus ? 1 : 0;
    REQUIRE (chorus == 1); // the donor's replaces the base's, never a second one
}

TEST_CASE ("borrowing a section the donor plays as everywhere clears the base's mood", "[drummer]")
{
    auto base = persona ("marge", "Marge");
    Mood chorus;
    chorus.id = "mch1";
    chorus.section = SectionKind::Chorus;
    base.moods.push_back (chorus);
    auto grid = persona ("grid", "Grid"); // no section moods
    REQUIRE (sectionMood (grid, SectionKind::Chorus) == nullptr);
    std::map<SectionKind, PersonaDef> bs{ { SectionKind::Chorus, grid } };
    auto d = makeDrummer (base, "Flat", "", bs, {});
    REQUIRE (sectionMood (d, SectionKind::Chorus) == nullptr);
}

TEST_CASE ("makeDrummer mixes personality by type (keeps one of each)", "[drummer]")
{
    // Base LeadHand routes to Ride; donor's routes to Crash1. After borrowing
    // LeadHand, the base Feel is kept and the donor's LeadHand is swapped in.
    auto base = persona ("quest", "Quest");
    auto donor =
        parse ("<PersonaDef schemaVersion=\"1\" id=\"kai\" displayName=\"Kai\" category=\"Generic\">"
               "<Element kind=\"LeadHand\" enabled=\"true\" frozen=\"false\" threshold=\"0.8\" routeTo=\"Crash1\"/>"
               "</PersonaDef>");
    std::map<ElementKind, PersonaDef> be{ { ElementKind::LeadHand, donor } };
    auto d = makeDrummer (base, "Mix Pers", "", {}, be);

    int feels = 0, hands = 0;
    Piece route{};
    for (const auto& el : d.personality)
    {
        if (elementKind (el.element) == ElementKind::Feel) ++feels;
        if (const auto* ph = std::get_if<LeadHandElement> (&el.element))
        {
            ++hands;
            route = ph->routeTo;
        }
    }
    REQUIRE (feels == 1);
    REQUIRE (hands == 1);
    REQUIRE (route == Piece::Crash1); // the donor's routing won
}

TEST_CASE ("makeDrummer can ADD an element type the base lacks", "[drummer]")
{
    // The base has only Feel; borrow a TomPattern from a donor -> the result
    // gains a TomPattern it never had (persona-element borrow, not just replace).
    auto base = parse ("<PersonaDef schemaVersion=\"1\" id=\"b\" displayName=\"Base\" category=\"Generic\">"
                       "<Element kind=\"Feel\" enabled=\"true\" frozen=\"false\" timingStdMs=\"5\"/></PersonaDef>");
    auto donor = parse ("<PersonaDef schemaVersion=\"1\" id=\"t\" displayName=\"Tommy\" category=\"Generic\">"
                        "<Element kind=\"TomPattern\" enabled=\"true\" frozen=\"false\" priority=\"3\">"
                        "<Step tick=\"0\" piece=\"HighTom\"/></Element></PersonaDef>");
    std::map<ElementKind, PersonaDef> be{ { ElementKind::TomPattern, donor } };
    auto d = makeDrummer (base, "Gains Toms", "", {}, be);

    bool hasFeel = false, hasTom = false;
    for (const auto& el : d.personality)
    {
        if (elementKind (el.element) == ElementKind::Feel) hasFeel = true;
        if (elementKind (el.element) == ElementKind::TomPattern) hasTom = true;
    }
    REQUIRE (hasFeel);  // base element kept
    REQUIRE (hasTom);   // absent type ADDED from the donor
}

TEST_CASE ("made drummer round-trips through personaToXml", "[drummer]")
{
    auto base = persona ("marge", "Marge");
    Mood chorus;
    chorus.id = "mch1";
    chorus.section = SectionKind::Chorus;
    base.moods.push_back (chorus);
    auto d = makeDrummer (base, "Round Trip", "rt", {}, {});
    auto back = loadPersonaXml (personaToXml (d));
    auto* b = std::get_if<PersonaDef> (&back);
    REQUIRE (b != nullptr);
    REQUIRE (b->id == d.id);
    REQUIRE (b->displayName == "Round Trip");
    REQUIRE (b->category == Category::Custom);
}

TEST_CASE ("TomPattern altPatterns round-trip through personaToXml", "[drummer][toms]")
{
    using namespace dp;
    PersonaDef p;
    p.id = "tg";
    p.displayName = "TG";
    p.category = Category::Custom;
    TomPatternElement tg;
    tg.priority = 7;
    tg.roll = 0.3f;
    tg.amount = 0.5f;
    tg.pattern = { { 2, Piece::HighTom }, { 10, Piece::FloorTom } };
    tg.altPatterns = {
        { "Descend & \"roll\"", { { 0, Piece::HighTom }, { 4, Piece::LowMidTom }, { 8, Piece::FloorTom } } },
        { "Ascend", { { 0, Piece::FloorTom }, { 8, Piece::HighTom } } },
    };
    Element e;
    e.element = tg;
    e.enabled = true;
    p.personality.push_back (e);

    auto back = loadPersonaXml (personaToXml (p));
    auto* b = std::get_if<PersonaDef> (&back);
    REQUIRE (b != nullptr);
    const TomPatternElement* rt = nullptr;
    for (const auto& el : b->personality)
        if (const auto* t = std::get_if<TomPatternElement> (&el.element)) rt = t;
    REQUIRE (rt != nullptr);
    REQUIRE (rt->pattern.size() == 2);
    REQUIRE (rt->altPatterns.size() == 2);
    REQUIRE (rt->altPatterns[0].name == "Descend & \"roll\""); // the user's text, reserved characters too
    REQUIRE (rt->altPatterns[0].pattern.size() == 3);
    REQUIRE (rt->altPatterns[1].name == "Ascend");
    REQUIRE (rt->altPatterns[1].pattern.size() == 2);
}

TEST_CASE ("Bias element round-trips through personaToXml", "[drummer][bias]")
{
    using namespace dp;
    PersonaDef p;
    p.id = "bz";
    p.displayName = "BZ";
    p.category = Category::Custom;
    BiasElement b;
    b.piece = Piece::ClosedHat;
    b.allowedTicks = { true, true, false, false, true, true, false, false };
    Element e;
    e.element = b;
    e.enabled = true;
    p.personality.push_back (e);

    auto back = loadPersonaXml (personaToXml (p));
    auto* bp = std::get_if<PersonaDef> (&back);
    REQUIRE (bp != nullptr);
    const BiasElement* rt = nullptr;
    for (const auto& el : bp->personality)
        if (const auto* bb = std::get_if<BiasElement> (&el.element)) rt = bb;
    REQUIRE (rt != nullptr);
    REQUIRE (rt->piece == Piece::ClosedHat);
    REQUIRE (rt->allowedTicks.size() == 8);
    REQUIRE (rt->allowedTicks[0] == true);
    REQUIRE (rt->allowedTicks[2] == false);
    REQUIRE (rt->allowedTicks[7] == false);
}

TEST_CASE ("Accent element and energy round-trip through personaToXml", "[drummer][accent]")
{
    PersonaDef p;
    p.id = "acc12345";
    p.displayName = "Acc";
    p.energy = 0.85f;
    AccentElement a;
    a.cymbals = 0.25f;
    a.openHats = 0.5f;
    a.extraKicks = 0.125f;
    a.trailingToms = 0.75f;
    a.minPower = 0.45f;
    Element e;
    e.element = a;
    p.personality.push_back (e);

    auto back = loadPersonaXml (personaToXml (p));
    const auto* q = std::get_if<PersonaDef> (&back);
    REQUIRE (q != nullptr);
    REQUIRE (q->energy == 0.85f);
    REQUIRE (q->personality.size() == 1);
    const auto* b = std::get_if<AccentElement> (&q->personality[0].element);
    REQUIRE (b != nullptr);
    REQUIRE (b->cymbals == 0.25f);
    REQUIRE (b->openHats == 0.5f);
    REQUIRE (b->extraKicks == 0.125f);
    REQUIRE (b->trailingToms == 0.75f);
    REQUIRE (b->minPower == 0.45f);
    REQUIRE (elementKind (q->personality[0].element) == ElementKind::Accent);
}

TEST_CASE ("Out-of-range accent doses and energy are clamped on load", "[drummer][accent]")
{
    const std::string xml =
        "<PersonaDef schemaVersion=\"1\" id=\"x\" displayName=\"X\" category=\"Generic\" energy=\"7\">"
        "<Element kind=\"Accent\" enabled=\"true\" frozen=\"false\" cymbals=\"-2\" openHats=\"3\"/>"
        "</PersonaDef>";
    auto r = loadPersonaXml (xml);
    const auto* p = std::get_if<PersonaDef> (&r);
    REQUIRE (p != nullptr);
    REQUIRE (p->energy == 1.0f);
    const auto* a = std::get_if<AccentElement> (&p->personality.at (0).element);
    REQUIRE (a != nullptr);
    REQUIRE (a->cymbals == 0.0f);
    REQUIRE (a->openHats == 1.0f);
    REQUIRE (a->minPower == 0.4f); // absent -> default
}
