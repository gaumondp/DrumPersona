// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Editing a patch: the editor's parameters come from the engine's table, a value is
// read and set within range, and a shipped sound is never changed in place.

#include "dp_synth/fm_engine.hpp"
#include "dp_synth/patch_edit.hpp"
#include "dp_synth/voice.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace dp::synth;

namespace
{
const ParamSpec& spec (const std::vector<ParamSpec>& specs, const std::string& name)
{
    const auto it = std::find_if (specs.begin(), specs.end(), [&] (const ParamSpec& s) { return s.name == name; });
    REQUIRE (it != specs.end());
    return *it;
}

dp::PatchDef fmPatch()
{
    dp::PatchDef p;
    p.engine = dp::EngineKind::Fm;
    p.model = "dx7";
    p.params = { { "algorithm", 5 }, { "op2_output_level", 70 } };
    return p;
}
} // namespace

TEST_CASE ("an FM patch shows the four sound macros and every parameter of the FM table", "[patchedit]")
{
    const auto specs = paramsOf (fmPatch());
    CHECK (specs.size() == 4 + fmParamTable().size());
    CHECK (specs[0].name == "macro_level");
    CHECK (spec (specs, "op6_eg_r4").max == 99.0f);
    CHECK (spec (specs, "op6_eg_r4").whole);
    CHECK (spec (specs, "algorithm").min == 1.0f);
    CHECK (spec (specs, "algorithm").max == 32.0f);
    CHECK_FALSE (spec (specs, "macro_tune").whole);
}

TEST_CASE ("a patch the FM engine does not play has nothing to edit", "[patchedit]")
{
    dp::PatchDef other;
    other.engine = dp::EngineKind::Fm;
    other.model = "dx9";
    CHECK (paramsOf (other).empty());
}

TEST_CASE ("a value is read from the patch or its default, and set within range", "[patchedit]")
{
    auto p = fmPatch();
    const auto specs = paramsOf (p);
    CHECK (paramValue (p, spec (specs, "algorithm")) == 5.0f);
    CHECK (paramValue (p, spec (specs, "op2_output_level")) == 70.0f);
    CHECK (paramValue (p, spec (specs, "op3_output_level")) == 0.0f); // not in the file: the table's default
    CHECK (paramValue (p, spec (specs, "op1_output_level")) == 99.0f);

    setParam (p, spec (specs, "op3_output_level"), 61.6f);
    CHECK (paramValue (p, spec (specs, "op3_output_level")) == 62.0f); // whole numbers only
    setParam (p, spec (specs, "op3_output_level"), 400.0f);
    CHECK (paramValue (p, spec (specs, "op3_output_level")) == 99.0f); // held in range
    setParam (p, spec (specs, "macro_tune"), 0.3f);
    CHECK (p.macros.tune == Catch::Approx (0.3f));
    setParam (p, spec (specs, "macro_tone"), -2.0f);
    CHECK (p.macros.tone == 0.0f);
    CHECK (voiceParamsFromPatch (p).has_value()); // whatever is set, the engine still plays it
}

TEST_CASE ("a copy is a user sound under a new id; the source is untouched", "[patchedit]")
{
    auto shipped = fmPatch();
    shipped.id = "k7m2p9x4";
    shipped.displayName = "X7 snare";
    shipped.origin = dp::PatchOrigin::Shipped;
    shipped.license = "Apache-2.0 OR MIT";
    const auto before = dp::patchToXml (shipped);

    const auto copy = userCopyOf (shipped, "a1b2c3d4", "X7 snare (copy)");
    CHECK (copy.id == "a1b2c3d4");
    CHECK (copy.displayName == "X7 snare (copy)");
    CHECK (copy.origin == dp::PatchOrigin::User);
    CHECK (copy.params == shipped.params);
    CHECK (copy.engine == shipped.engine);
    CHECK (dp::patchToXml (shipped) == before);
}

TEST_CASE ("a new sound starts from the engine's defaults and plays", "[patchedit]")
{
    const auto fm = newPatch (dp::EngineKind::Fm, "dx7", "zz11yy22", "My bell");
    CHECK (fm.origin == dp::PatchOrigin::User);
    CHECK (fm.displayName == "My bell");
    CHECK (voiceParamsFromPatch (fm).has_value());
    CHECK (paramValue (fm, spec (paramsOf (fm), "macro_decay")) == 0.5f);
}

TEST_CASE ("the editor knows which operators reach the output, as the DX7 algorithm chart draws them",
           "[patchedit][fm]")
{
    for (int op = 1; op <= 6; ++op) CHECK (fmIsCarrier (32, op)); // algorithm 32: six carriers
    CHECK (fmIsCarrier (1, 1));                                    // algorithm 1: 2>1 and 6>5>4>3
    CHECK (fmIsCarrier (1, 3));
    for (int op : { 2, 4, 5, 6 }) CHECK_FALSE (fmIsCarrier (1, op));
    CHECK (fmIsCarrier (5, 5)); // algorithm 5: three pairs, 1, 3 and 5 carry
    CHECK_FALSE (fmIsCarrier (5, 6));
    CHECK_FALSE (fmIsCarrier (1, 7)); // no such operator
}
