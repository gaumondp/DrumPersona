// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Moods: a drummer's other ways of playing, kept in the drummer's own file. A mood names only what
// it changes (a patch on the drummer's elements and fill defaults); a section mood plays on top in
// the parts of its section.

#include "dp_model/io.hpp"
#include "dp_model/song_structure.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace dp;

namespace
{
const char* kDrummer = R"(<PersonaDef schemaVersion="1" id="t0m0t0m0" displayName="T" category="Generic">
  <FillDefaults densityScale="1" tomFocus="0.2" endCrash="1"/>
  <Element kind="Accent" enabled="true" frozen="false" cymbals="0.3" openHats="0.4" extraKicks="0.1"/>
  <Element kind="Redirection" enabled="true" frozen="false" from="ClosedHat" to="Ride"/>
  <Element kind="TomPattern" enabled="true" frozen="false" priority="2" amount="0.5">
    <Step tick="0" piece="HighTom"/>
    <Step tick="4" piece="LowTom"/>
  </Element>
  <Moods>
    <Mood id="m0000001" name="Floor tom groove">
      <Element kind="Accent" cymbals="0"/>
      <Element kind="TomRedirect" from="Hat" toTom="FloorTom" threshold="0"/>
      <Element kind="Redirection" from="ClosedHat" to="Crash1"/>
      <Element kind="Redirection" from="Snare" to="LowTom"/>
      <Element kind="TomPattern"><Step tick="2" piece="FloorTom"/></Element>
      <Fill tomFocus="0.9"/>
    </Mood>
    <Mood id="m0000002" name="" section="Chorus" powerBias="0.15" densityScale="1.1">
      <Element kind="Accent" openHats="0.8"/>
    </Mood>
    <Mood id="m0000003" name="No accents">
      <Element kind="Accent" enabled="false"/>
    </Mood>
  </Moods>
</PersonaDef>)";

PersonaDef drummer()
{
    auto r = loadPersonaXml (kDrummer);
    if (auto* err = std::get_if<LoadError> (&r)) FAIL (err->message);
    return std::get<PersonaDef> (r);
}

template <typename T> const T* first (const PersonaDef& p)
{
    for (const auto& e : p.personality)
        if (const auto* t = std::get_if<T> (&e.element)) return t;
    return nullptr;
}
} // namespace

TEST_CASE ("a drummer's moods load from its own file", "[mood]")
{
    const auto p = drummer();
    REQUIRE (p.moods.size() == 3);
    CHECK (p.moods[0].id == "m0000001");
    CHECK (p.moods[0].name == "Floor tom groove");
    CHECK_FALSE (p.moods[0].section.has_value());
    REQUIRE (p.moods[1].section.has_value());
    CHECK (*p.moods[1].section == SectionKind::Chorus);
    CHECK (p.moods[1].powerBias == 0.15f);
    CHECK (p.moods[1].densityScale == 1.1f);
    CHECK (findMood (p, "m0000003") == &p.moods[2]);
    CHECK (findMood (p, "nope") == nullptr);
    CHECK (sectionMood (p, SectionKind::Chorus) == &p.moods[1]);
    CHECK (sectionMood (p, SectionKind::Verse) == nullptr);
}

TEST_CASE ("a mood changes only what it names; the drummer's other settings stay", "[mood]")
{
    const auto base = drummer();
    const auto p = withMood (base, base.moods[0]);
    const auto* a = first<AccentElement> (p);
    REQUIRE (a != nullptr);
    CHECK (a->cymbals == 0.0f);   // named
    CHECK (a->openHats == 0.4f);  // kept
    CHECK (a->extraKicks == 0.1f);
    CHECK (p.fillDefaults.tomFocus == 0.9f);
    CHECK (p.fillDefaults.endCrash == 1.0f);
    // The drummer itself is untouched.
    CHECK (first<AccentElement> (base)->cymbals == 0.3f);
}

TEST_CASE ("a mood can add a habit the drummer does not have", "[mood]")
{
    const auto base = drummer();
    REQUIRE (first<TomRedirectElement> (base) == nullptr);
    const auto p = withMood (base, base.moods[0]);
    const auto* tr = first<TomRedirectElement> (p);
    REQUIRE (tr != nullptr);
    CHECK (tr->toTom == Piece::FloorTom);
    CHECK (tr->threshold == 0.0f);
}

TEST_CASE ("a habit that can appear several times is matched by what it acts on", "[mood]")
{
    const auto base = drummer();
    const auto p = withMood (base, base.moods[0]);
    int hatToCrash = 0, snareToTom = 0, total = 0;
    for (const auto& e : p.personality)
        if (const auto* r = std::get_if<RedirectionElement> (&e.element))
        {
            ++total;
            hatToCrash += r->from == Piece::ClosedHat && r->to == Piece::Crash1 ? 1 : 0;
            snareToTom += r->from == Piece::Snare && r->to == Piece::LowTom ? 1 : 0;
        }
    CHECK (total == 2);      // the hat one changed in place, the snare one added
    CHECK (hatToCrash == 1);
    CHECK (snareToTom == 1);
}

TEST_CASE ("a mood that gives a habit's steps replaces them; one that does not keeps them", "[mood]")
{
    const auto base = drummer();
    const auto floor = withMood (base, base.moods[0]);
    const auto* t = first<TomPatternElement> (floor);
    REQUIRE (t != nullptr);
    REQUIRE (t->pattern.size() == 1);
    CHECK (t->pattern[0].second == Piece::FloorTom);
    CHECK (t->amount == 0.5f); // not named: kept
    CHECK (t->priority == 2);
    const auto chorus = withMood (base, base.moods[1]);
    const auto* kept = first<TomPatternElement> (chorus);
    REQUIRE (kept != nullptr);
    CHECK (kept->pattern.size() == 2);
}

TEST_CASE ("a mood can switch a habit off", "[mood]")
{
    const auto base = drummer();
    const auto p = withMood (base, base.moods[2]);
    for (const auto& e : p.personality)
        if (std::holds_alternative<AccentElement> (e.element)) CHECK_FALSE (e.enabled);
}

TEST_CASE ("a song mood and a section mood stack: power shifts add, densities multiply", "[mood]")
{
    auto base = drummer();
    base.moods[0].powerBias = -0.05f;
    base.moods[0].densityScale = 0.5f;
    CHECK (base.moodPowerBias == 0.0f);
    CHECK (base.moodDensity == 1.0f);
    const auto p = applyMoods (base, "m0000001", SectionKind::Chorus);
    CHECK (p.moodPowerBias == 0.15f - 0.05f);
    CHECK (p.moodDensity == 1.1f * 0.5f);
    const auto* a = first<AccentElement> (p);
    CHECK (a->cymbals == 0.0f);  // the song mood
    CHECK (a->openHats == 0.8f); // the section mood, on top
    // No song mood, no section mood: the drummer as it is.
    const auto plain = applyMoods (base, "", std::nullopt);
    CHECK (first<AccentElement> (plain)->openHats == 0.4f);
    // A song mood the drummer does not have plays the drummer as it is.
    CHECK (first<AccentElement> (applyMoods (base, "gone", std::nullopt))->cymbals == 0.3f);
}

TEST_CASE ("a mood may play its parts in half time", "[mood]")
{
    auto r = loadPersonaXml (R"(<PersonaDef schemaVersion="1" id="h" displayName="H" category="Generic">
      <Moods><Mood id="half0001" section="Bridge" halfTime="true"/><Mood id="full0001" name="F"/></Moods>
    </PersonaDef>)");
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    const auto& p = std::get<PersonaDef> (r);
    CHECK (p.moods[0].halfTime);
    CHECK_FALSE (p.moods[1].halfTime);
    CHECK_FALSE (p.moodHalfTime);
    CHECK (applyMoods (p, "", SectionKind::Bridge).moodHalfTime);
    CHECK_FALSE (applyMoods (p, "full0001", SectionKind::Verse).moodHalfTime);
    // Kept through a save.
    auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (std::get<PersonaDef> (back).moods[0].halfTime);
    CHECK_FALSE (std::get<PersonaDef> (back).moods[1].halfTime);
}

TEST_CASE ("a mood may hand the drummer brushes or mallets", "[mood][sticks]")
{
    auto r = loadPersonaXml (R"(<PersonaDef schemaVersion="1" id="s" displayName="S" category="Generic">
      <Moods><Mood id="mall0001" name="Mallets" sticks="Mallet"/><Mood id="brus0001" section="Bridge" sticks="Brush"/>
      <Mood id="full0001" name="F"/></Moods>
    </PersonaDef>)");
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    const auto& p = std::get<PersonaDef> (r);
    CHECK (p.moods[0].sticks == Articulation::Mallet);
    CHECK (p.moods[2].sticks == Articulation::Single);
    CHECK (p.moodSticks == Articulation::Single);
    CHECK (applyMoods (p, "mall0001", SectionKind::Verse).moodSticks == Articulation::Mallet);
    CHECK (applyMoods (p, "", SectionKind::Bridge).moodSticks == Articulation::Brush);
    CHECK (applyMoods (p, "mall0001", SectionKind::Bridge).moodSticks == Articulation::Brush); // the section's, on top
    CHECK (applyMoods (p, "full0001", SectionKind::Verse).moodSticks == Articulation::Single);
    auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (std::get<PersonaDef> (back).moods[0].sticks == Articulation::Mallet);
    CHECK (std::get<PersonaDef> (back).moods[2].sticks == Articulation::Single);
    // Only brushes or mallets: sticks are what a mood without the attribute keeps.
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (
        R"(<PersonaDef schemaVersion="1" id="s" displayName="S" category="Generic"><Moods><Mood id="x" name="X" sticks="Flam"/></Moods></PersonaDef>)")));
}

TEST_CASE ("a mood may phrase one limb group over the bar", "[mood][phrase]")
{
    auto r = loadPersonaXml (R"(<PersonaDef schemaVersion="1" id="o" displayName="O" category="Generic">
      <Moods><Mood id="osti0001" name="Ostinato" phrase="3/4" phraseLimbs="feet"/><Mood id="full0001" name="F"/></Moods>
    </PersonaDef>)");
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    const auto& p = std::get<PersonaDef> (r);
    CHECK (p.moods[0].phrase == std::pair<std::uint8_t, std::uint8_t>{ 3, 4 });
    CHECK (p.moods[0].phraseLimbs == PhraseLimbs::Feet);
    CHECK (p.moodPhrase.first == 0);
    const auto played = applyMoods (p, "osti0001", std::nullopt);
    CHECK (played.moodPhrase == std::pair<std::uint8_t, std::uint8_t>{ 3, 4 });
    CHECK (played.moodPhraseLimbs == PhraseLimbs::Feet);
    CHECK (applyMoods (p, "full0001", std::nullopt).moodPhrase.first == 0);
    // Kept through a save.
    auto back = loadPersonaXml (personaToXml (p));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (std::get<PersonaDef> (back).moods[0].phrase == std::pair<std::uint8_t, std::uint8_t>{ 3, 4 });
    CHECK (std::get<PersonaDef> (back).moods[0].phraseLimbs == PhraseLimbs::Feet);
    // A meter no bar can be is refused.
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (R"(<PersonaDef schemaVersion="1" id="o" displayName="O"
      category="Generic"><Moods><Mood id="bad00001" name="B" phrase="3/5"/></Moods></PersonaDef>)")));
}

TEST_CASE ("a percussionist's mood scales the lanes of one instrument", "[mood]")
{
    const char* xml = R"(<PersonaDef schemaVersion="1" id="p" displayName="P" category="Generic" role="percussion">
      <Moods>
        <Mood id="bell0001" name="Bell"><Percussion piece="Cowbell" scale="4"/></Mood>
        <Mood id="quiet001" name="Quiet"><Percussion piece="CongaLow" scale="0"/></Mood>
        <Mood id="agogo001" name="Agogo"><Percussion piece="Agogo" scale="0"/></Mood>
      </Moods>
    </PersonaDef>)";
    auto style = loadPercussionStyleXml (R"(<PercussionStyleDef schemaVersion="1" id="s" displayName="S" family="F">
        <Lane piece="Cowbell" limb="Percussion" velMin="60" velMax="80" weights="0.25,0,0.5,0">
          <Variant name="A" weight="1" weights="0.5,0,0,0"/>
        </Lane>
        <Lane piece="CongaLow" limb="Percussion" velMin="70" velMax="90" follow="kick" amount="0.8"/>
        <Meter num="9" den="8">
          <Lane piece="Cowbell" limb="Percussion" velMin="60" velMax="80" weights="0.3,0,0,0"/>
        </Meter>
        <Fill><Lane piece="Cowbell" limb="Percussion" velMin="60" velMax="80" weights="0.2,0,0,0"/></Fill>
    </PercussionStyleDef>)");
    REQUIRE (std::holds_alternative<PercussionStyleDef> (style));
    auto r = loadPersonaXml (xml);
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    // The player in its manner, playing the style's rhythm.
    const auto p = withPercussionStyle (std::get<PersonaDef> (r), std::get<PercussionStyleDef> (style));

    const auto bell = applyMoods (p, "bell0001", std::nullopt).percussion;
    CHECK (bell.lanes[0].weights == std::vector<float>{ 1.0f, 0.0f, 1.0f, 0.0f }); // times 4, never past 1
    CHECK (bell.lanes[0].variants[0].weights == std::vector<float>{ 1.0f, 0.0f, 0.0f, 0.0f });
    CHECK (bell.meters[0].lanes[0].weights[0] == 1.0f); // a meter's own rhythm too
    CHECK (bell.fill[0].weights[0] == 0.2f); // the fill stays the player's
    CHECK (bell.lanes[1].amount == 0.8f); // another instrument is left alone

    const auto quiet = applyMoods (p, "quiet001", std::nullopt).percussion;
    CHECK (quiet.lanes[1].amount == 0.0f); // a lane that follows the groove: its share
    CHECK (quiet.lanes[0].weights[0] == 0.25f);

    // Kept through a save.
    auto back = loadPersonaXml (personaToXml (std::get<PersonaDef> (r)));
    REQUIRE (std::holds_alternative<PersonaDef> (back));
    CHECK (applyMoods (withPercussionStyle (std::get<PersonaDef> (back), std::get<PercussionStyleDef> (style)),
                       "bell0001", std::nullopt)
               .percussion.lanes[0]
               .weights[0]
           == 1.0f);

    // An instrument this style has no lane for: the mood leaves the rest as it is.
    const auto agogo = applyMoods (p, "agogo001", std::nullopt).percussion;
    CHECK (agogo.lanes[0].weights[0] == 0.25f);
    CHECK (agogo.lanes[1].amount == 0.8f);
    // A bad scale refuses the file.
    std::string badScale = xml;
    badScale.replace (badScale.find ("scale=\"4\""), 9, "scale=\"-1\"");
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (badScale)));
}

TEST_CASE ("moods survive a save and a load", "[mood][io]")
{
    const auto a = drummer();
    auto r = loadPersonaXml (personaToXml (a));
    REQUIRE (std::holds_alternative<PersonaDef> (r));
    const auto& b = std::get<PersonaDef> (r);
    REQUIRE (b.moods.size() == a.moods.size());
    for (std::size_t i = 0; i < a.moods.size(); ++i)
    {
        CHECK (b.moods[i].id == a.moods[i].id);
        CHECK (b.moods[i].name == a.moods[i].name);
        CHECK (b.moods[i].section == a.moods[i].section);
        CHECK (b.moods[i].powerBias == a.moods[i].powerBias);
        CHECK (b.moods[i].densityScale == a.moods[i].densityScale);
    }
    // The same result once applied.
    CHECK (personaToXml (withMood (a, a.moods[0])) == personaToXml (withMood (b, b.moods[0])));
}

TEST_CASE ("a broken mood refuses the whole drummer file", "[mood][io]")
{
    const auto with = [] (const std::string& mood) {
        return "<PersonaDef schemaVersion=\"1\" id=\"x\" displayName=\"X\" category=\"Generic\"><Moods>" + mood
            + "</Moods></PersonaDef>";
    };
    CHECK (std::holds_alternative<PersonaDef> (loadPersonaXml (with ("<Mood id=\"a\" name=\"A\"/>"))));
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (with ("<Mood name=\"A\"/>")))); // no id
    CHECK (std::holds_alternative<LoadError> (
        loadPersonaXml (with ("<Mood id=\"a\" name=\"A\"><Element kind=\"Nope\"/></Mood>"))));
    CHECK (std::holds_alternative<LoadError> (
        loadPersonaXml (with ("<Mood id=\"a\" name=\"A\"><Element kind=\"LeadHand\" routeTo=\"Moon\"/></Mood>"))));
    CHECK (std::holds_alternative<LoadError> (loadPersonaXml (with ("<Mood id=\"a\" section=\"Nowhere\"/>"))));
    CHECK (std::holds_alternative<LoadError> (
        loadPersonaXml (with ("<Mood id=\"a\" name=\"A\"/><Mood id=\"a\" name=\"B\"/>")))); // same id twice
    CHECK (std::holds_alternative<LoadError> (
        loadPersonaXml (with ("<Mood id=\"a\" section=\"Chorus\"/><Mood id=\"b\" section=\"Chorus\"/>"))));
}

TEST_CASE ("a part plays the song's mood, its own, or none; linked parts follow their head", "[mood][structure]")
{
    SongStructure s ({ { SectionKind::Verse, 4, 1 }, { SectionKind::Chorus, 4, 1 }, { SectionKind::Verse, 4, 1 } });
    s.at (2)->linkedTo = 0;
    CHECK (s.resolveMood (0).empty()); // the song's
    s.at (0)->moodOverride = "m0000003";
    CHECK (s.resolveMood (0) == "m0000003");
    CHECK (s.resolveMood (2) == "m0000003"); // linked: the head's
    s.at (1)->moodOverride = kNoMood;
    CHECK (s.resolveMood (1) == kNoMood);
    CHECK (s.resolveSectionMood (1));
    s.at (0)->sectionMood = false;
    CHECK_FALSE (s.resolveSectionMood (0));
    CHECK_FALSE (s.resolveSectionMood (2)); // linked: the head's

    const auto back = parseStructure (serializeStructure (s));
    CHECK (back.at (0)->moodOverride == "m0000003");
    CHECK_FALSE (back.at (0)->sectionMood);
    CHECK (back.at (1)->moodOverride == kNoMood);
    CHECK (back.at (1)->sectionMood);
    // A song saved before moods: every part on the song's mood, its section's mood on.
    const auto old = parseStructure ("Verse:4:1");
    CHECK (old.at (0)->moodOverride.empty());
    CHECK (old.at (0)->sectionMood);
}

TEST_CASE ("what a part plays: its mood (or the song's), then its section's on top", "[mood][structure]")
{
    const auto base = drummer();
    SongStructure s ({ { SectionKind::Chorus, 4, 1 },
                       { SectionKind::Chorus, 4, 1 },
                       { SectionKind::Chorus, 4, 1 },
                       { SectionKind::Verse, 4, 1 } });
    s.at (1)->moodOverride = kNoMood;
    s.at (2)->sectionMood = false;
    const auto accent = [] (const PersonaDef& p) {
        return *first<AccentElement> (p);
    };
    // Part 0: the song's mood (no cymbals) and the chorus mood (open hats 0.8).
    const auto p0 = withPartMoods (base, s, 0, "m0000001");
    CHECK (accent (p0).cymbals == 0.0f);
    CHECK (accent (p0).openHats == 0.8f);
    CHECK (p0.moodPowerBias == 0.15f);
    // Part 1: no song mood, the chorus mood still on.
    const auto p1 = withPartMoods (base, s, 1, "m0000001");
    CHECK (accent (p1).cymbals == 0.3f);
    CHECK (accent (p1).openHats == 0.8f);
    // Part 2: the song's mood, its section's off.
    const auto p2 = withPartMoods (base, s, 2, "m0000001");
    CHECK (accent (p2).cymbals == 0.0f);
    CHECK (accent (p2).openHats == 0.4f);
    CHECK (p2.moodPowerBias == 0.0f);
    // Part 3: a verse, the drummer has no verse mood: the song's only.
    const auto p3 = withPartMoods (base, s, 3, "");
    CHECK (accent (p3).cymbals == 0.3f);
    CHECK (accent (p3).openHats == 0.4f);
}
