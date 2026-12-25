// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// MIDI note names (letters, solfege, both; middle C as C3 or C4), the General
// MIDI drum names, and the preferences that choose among them.

#include "dp_model/notes.hpp"
#include "dp_model/prefs.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace dp;

TEST_CASE ("note names follow the middle-C convention", "[notes]")
{
    CHECK (noteName (60, MiddleC::C4, Notation::Letters) == "C4");
    CHECK (noteName (60, MiddleC::C3, Notation::Letters) == "C3");
    CHECK (noteName (61, MiddleC::C4, Notation::Letters) == "C#4");
    CHECK (noteName (69, MiddleC::C4, Notation::Letters) == "A4"); // concert A
    CHECK (noteName (0, MiddleC::C4, Notation::Letters) == "C-1");
    CHECK (noteName (127, MiddleC::C4, Notation::Letters) == "G9");
    CHECK (noteName (127, MiddleC::C3, Notation::Letters) == "G8");
    CHECK (noteName (90, MiddleC::C4, Notation::Letters) == "F#6");
}

TEST_CASE ("solfege and both notations", "[notes]")
{
    CHECK (noteName (60, MiddleC::C4, Notation::Solfege) == "Do4");
    CHECK (noteName (62, MiddleC::C4, Notation::Solfege)
           == "R\xC3\xA9"
              "4");
    CHECK (noteName (71, MiddleC::C4, Notation::Solfege) == "Si4");
    CHECK (noteName (66, MiddleC::C4, Notation::Solfege) == "Fa#4");
    CHECK (noteName (60, MiddleC::C4, Notation::Both) == "C4 \xC2\xB7 Do4");
}

TEST_CASE ("out-of-range notes are clamped to MIDI", "[notes]")
{
    CHECK (noteName (-5, MiddleC::C4, Notation::Letters) == "C-1");
    CHECK (noteName (500, MiddleC::C4, Notation::Letters) == "G9");
}

TEST_CASE ("General MIDI drum names cover 35 to 81 and nothing else", "[notes]")
{
    CHECK (gmDrumName (35) == "Acoustic Bass Drum");
    CHECK (gmDrumName (36) == "Bass Drum 1");
    CHECK (gmDrumName (38) == "Acoustic Snare");
    CHECK (gmDrumName (42) == "Closed Hi-Hat");
    CHECK (gmDrumName (60) == "Hi Bongo");
    CHECK (gmDrumName (81) == "Open Triangle");
    CHECK (gmDrumName (34).empty());
    CHECK (gmDrumName (82).empty());
    CHECK (gmDrumName (90).empty());
    for (int n = 35; n <= 81; ++n) CHECK_FALSE (gmDrumName (n).empty());
}

TEST_CASE ("automatic notation follows the interface language", "[prefs]")
{
    CHECK (resolveNotation (Notation::Auto, "en") == Notation::Letters);
    CHECK (resolveNotation (Notation::Auto, "fr") == Notation::Solfege);
    CHECK (resolveNotation (Notation::Auto, "es") == Notation::Solfege);
    CHECK (resolveNotation (Notation::Letters, "fr") == Notation::Letters);
    CHECK (resolveNotation (Notation::Both, "en") == Notation::Both);
}

TEST_CASE ("the visualizer's offset is kept in the preferences, between -500 and +500 ms", "[prefs]")
{
    Prefs p;
    CHECK (p.visualOffsetMs == 0);
    p.visualOffsetMs = -35;
    const auto back = loadPrefsXml (prefsToXml (p));
    REQUIRE (back.has_value());
    CHECK (back->visualOffsetMs == -35);
    CHECK (loadPrefsXml ("<Prefs visualOffsetMs=\"500\"/>")->visualOffsetMs == 500);
    CHECK (loadPrefsXml ("<Prefs visualOffsetMs=\"-500\"/>")->visualOffsetMs == -500);
    CHECK_FALSE (loadPrefsXml ("<Prefs visualOffsetMs=\"501\"/>"));
    CHECK_FALSE (loadPrefsXml ("<Prefs visualOffsetMs=\"-501\"/>"));
    CHECK_FALSE (loadPrefsXml ("<Prefs visualOffsetMs=\"soon\"/>"));
    CHECK_FALSE (loadPrefsXml ("<Prefs visualOffsetMs=\"-\"/>"));
    CHECK (loadPrefsXml ("<Prefs theme=\"Dark\"/>")->visualOffsetMs == 0); // an older file: no offset
}

TEST_CASE ("preferences round-trip through XML and refuse bad values", "[prefs]")
{
    Prefs p;
    CHECK (p.middleC == MiddleC::C4); // the defaults
    CHECK (p.notation == Notation::Auto);

    p.middleC = MiddleC::C3;
    p.notation = Notation::Both;
    const auto back = loadPrefsXml (prefsToXml (p));
    REQUIRE (back.has_value());
    CHECK (back->middleC == MiddleC::C3);
    CHECK (back->notation == Notation::Both);

    CHECK_FALSE (loadPrefsXml ("<Prefs middleC=\"C9\" notation=\"Auto\"/>").has_value());
    CHECK_FALSE (loadPrefsXml ("<Prefs middleC=\"C4\" notation=\"Klingon\"/>").has_value());
    CHECK_FALSE (loadPrefsXml ("<Other/>").has_value());
    CHECK_FALSE (loadPrefsXml ("not xml").has_value());

    // A missing attribute keeps its default; an unknown one is ignored.
    const auto partial = loadPrefsXml ("<Prefs notation=\"Letters\" future=\"1\"/>");
    REQUIRE (partial.has_value());
    CHECK (partial->middleC == MiddleC::C4);
    CHECK (partial->notation == Notation::Letters);
}

TEST_CASE ("the theme and the language are preferences too", "[prefs]")
{
    const Prefs fresh;
    CHECK (fresh.theme == "Green");
    CHECK (fresh.language == "en");

    Prefs p;
    p.theme = "Ember";
    p.language = "es";
    const auto back = loadPrefsXml (prefsToXml (p));
    REQUIRE (back);
    CHECK (back->theme == "Ember");
    CHECK (back->language == "es");

    // Absent: the defaults. An unknown language, or an empty theme name, refuses the file.
    const auto old = loadPrefsXml ("<Prefs middleC=\"C3\"/>");
    REQUIRE (old);
    CHECK (old->theme == "Green");
    CHECK (old->language == "en");
    CHECK_FALSE (loadPrefsXml ("<Prefs language=\"de\"/>"));
    CHECK_FALSE (loadPrefsXml ("<Prefs theme=\"\"/>"));
    // A theme name with XML characters survives the round trip.
    p.theme = "Rock & \"Roll\" <1>";
    const auto odd = loadPrefsXml (prefsToXml (p));
    REQUIRE (odd);
    CHECK (odd->theme == p.theme);
}

TEST_CASE ("personal drummer names round-trip; a bad entry is skipped, not the whole file", "[prefs][names]")
{
    const Names names{ { "v2fvs0d7",
                         "B\xC3\xA9"
                         "atrice" },
                       { "7x5b7bf7", "Rock & \"Roll\" <1>" } };
    const auto back = loadNamesXml (namesToXml (names));
    REQUIRE (back);
    CHECK (*back == names);

    const auto none = loadNamesXml (namesToXml ({}));
    REQUIRE (none);
    CHECK (none->empty());

    // One hand-broken entry must not lose the others: an empty name, a missing
    // id or a foreign element is skipped; an unknown attribute is ignored.
    const auto lenient =
        loadNamesXml ("<Names><Name id=\"a\" name=\"\"/><Name name=\"x\"/>"
                      "<Other id=\"b\" name=\"y\"/><Name id=\"c\" name=\"Zed\" future=\"1\"/></Names>");
    REQUIRE (lenient);
    CHECK (*lenient == Names{ { "c", "Zed" } });

    CHECK_FALSE (loadNamesXml ("<Prefs/>"));
    CHECK_FALSE (loadNamesXml ("not xml"));
}
