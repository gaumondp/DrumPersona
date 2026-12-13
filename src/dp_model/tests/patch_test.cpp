// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A patch: one reusable sound (an engine, a model of it, its parameters and the
// five macros). Loaded from a file we do not trust. Pure model, no JUCE.

#include "dp_model/patch.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace dp;

namespace
{
const char* const kPunch = "<PatchDef schemaVersion=\"1\" id=\"k7m2p9x4\" displayName=\"Punch\" engine=\"fm\" "
                           "model=\"dx7\" category=\"Kick\" origin=\"shipped\" author=\"DrumPersona\" "
                           "license=\"GPL-3.0\">"
                           "<Macro name=\"level\" value=\"0.8\"/><Macro name=\"decay\" value=\"0.45\"/>"
                           "<Param name=\"algorithm\" value=\"5\"/><Param name=\"feedback\" value=\"6\"/>"
                           "</PatchDef>";

PatchDef load (const std::string& xml)
{
    auto r = loadPatchXml (xml);
    REQUIRE (std::holds_alternative<PatchDef> (r));
    return std::get<PatchDef> (r);
}

LoadError::Kind refusedWith (const std::string& xml)
{
    auto r = loadPatchXml (xml);
    REQUIRE (std::holds_alternative<LoadError> (r));
    return std::get<LoadError> (r).kind;
}

std::string patchWith (const std::string& attrs, const std::string& body = {})
{
    return "<PatchDef schemaVersion=\"1\" id=\"p1\" displayName=\"P\" engine=\"fm\" model=\"m\" " + attrs + ">" + body
        + "</PatchDef>";
}
} // namespace

TEST_CASE ("a patch loads its engine, model, macros and parameters", "[patch]")
{
    const auto p = load (kPunch);
    CHECK (p.id == "k7m2p9x4");
    CHECK (p.displayName == "Punch");
    CHECK (p.engine == EngineKind::Fm);
    CHECK (p.model == "dx7");
    CHECK (p.category == PatchCategory::Kick);
    CHECK (p.origin == PatchOrigin::Shipped);
    CHECK (p.author == "DrumPersona");
    CHECK (p.license == "GPL-3.0");
    CHECK (p.macros.level == 0.8f);
    CHECK (p.macros.decay == 0.45f);
    CHECK (p.macros.pan == 0.5f); // a macro left out is neutral
    REQUIRE (p.params.size() == 2);
    CHECK (p.params[0] == std::make_pair (std::string ("algorithm"), 5.0f));
}

TEST_CASE ("a patch with only the required fields is a user patch in no category", "[patch]")
{
    const auto p = load (patchWith (""));
    CHECK (p.category == PatchCategory::Other);
    CHECK (p.origin == PatchOrigin::User); // editable unless a file says it ships with the plug-in
    CHECK (p.params.empty());
}

TEST_CASE ("a patch file that cannot be trusted is refused, never half-loaded", "[patch][robust]")
{
    CHECK (refusedWith (patchWith ("category=\"Banjo\"")) == LoadError::Kind::BadEnum);
    CHECK (refusedWith (patchWith ("origin=\"stolen\"")) == LoadError::Kind::BadEnum);
    CHECK (refusedWith ("<PatchDef schemaVersion=\"1\" id=\"p\" displayName=\"P\" engine=\"circuit\" model=\"m\"/>")
           == LoadError::Kind::BadEnum); // FM only
    CHECK (refusedWith ("<PatchDef schemaVersion=\"1\" displayName=\"P\" engine=\"fm\" model=\"m\"/>")
           == LoadError::Kind::MissingField);
    CHECK (refusedWith ("<PatchDef schemaVersion=\"1\" id=\"p\" displayName=\"P\" engine=\"fm\"/>")
           == LoadError::Kind::MissingField); // no model
    CHECK (refusedWith ("<PatchDef schemaVersion=\"99\" id=\"p\" displayName=\"P\" engine=\"fm\" model=\"m\"/>")
           == LoadError::Kind::FutureVersion);

    CHECK (refusedWith (patchWith ("", "<Macro name=\"level\" value=\"1.5\"/>")) == LoadError::Kind::BadValue);
    CHECK (refusedWith (patchWith ("", "<Macro name=\"level\" value=\"-0.1\"/>")) == LoadError::Kind::BadValue);
    CHECK (refusedWith (patchWith ("", "<Macro name=\"volume\" value=\"0.5\"/>")) == LoadError::Kind::BadEnum);
    CHECK (refusedWith (patchWith ("", "<Macro name=\"tone\" value=\"0.2\"/><Macro name=\"tone\" value=\"0.3\"/>"))
           == LoadError::Kind::BadValue); // a macro given twice
    CHECK (refusedWith (patchWith ("", "<Param name=\"a\" value=\"nan\"/>")) == LoadError::Kind::BadValue);
    CHECK (refusedWith (patchWith ("", "<Param name=\"a\" value=\"1\"/><Param name=\"a\" value=\"2\"/>"))
           == LoadError::Kind::BadValue);
    CHECK (refusedWith (patchWith ("", "<Param value=\"1\"/>")) == LoadError::Kind::MissingField);
}

TEST_CASE ("a patch cannot carry an absurd number of parameters", "[patch][robust]")
{
    std::string many;
    for (int i = 0; i < 300; ++i) many += "<Param name=\"p" + std::to_string (i) + "\" value=\"1\"/>";
    CHECK (refusedWith (patchWith ("", many)) == LoadError::Kind::BadValue);
}

TEST_CASE ("patchToXml round-trips every field", "[patch]")
{
    auto p = load (kPunch);
    p.displayName = "Punch & <more>";
    p.macros.tune = 0.123f;
    const auto again = load (patchToXml (p));
    CHECK (again.id == p.id);
    CHECK (again.displayName == "Punch & <more>");
    CHECK (again.engine == p.engine);
    CHECK (again.model == p.model);
    CHECK (again.category == p.category);
    CHECK (again.origin == p.origin);
    CHECK (again.author == p.author);
    CHECK (again.license == p.license);
    CHECK (again.macros.tune == 0.123f);
    CHECK (again.macros.level == 0.8f);
    CHECK (again.params == p.params);
}
