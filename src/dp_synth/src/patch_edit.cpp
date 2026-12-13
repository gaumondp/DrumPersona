// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/patch_edit.hpp"

#include "dp_synth/fm_engine.hpp"

#include <algorithm>
#include <cmath>

namespace dp::synth
{
namespace
{
constexpr const char* kMacroPrefix = "macro_";

/** The macro a "macro_*" name stands for, or nullptr. */
float* macroOf (dp::PatchDef& patch, const std::string& name)
{
    if (name.rfind (kMacroPrefix, 0) != 0) return nullptr;
    return dp::macroByName (patch.macros, std::string_view (name).substr (6));
}
} // namespace

std::vector<ParamSpec> paramsOf (const dp::PatchDef& patch)
{
    std::vector<ParamSpec> out;
    const bool fm = patch.engine == dp::EngineKind::Fm && patch.model == "dx7";
    if (! fm) return out;
    for (const char* m : { "level", "tune", "decay", "tone" })
        out.push_back ({ std::string (kMacroPrefix) + m, 0.0f, 1.0f, 0.5f, false });
    if (fm)
        for (const auto& s : fmParamTable())
            out.push_back ({ s.name, (float) s.min, (float) s.max, (float) s.def, true });
    return out;
}

const std::vector<std::string>& modelsOf (dp::EngineKind engine)
{
    static const std::vector<std::string> dx7{ "dx7" }, none;
    switch (engine)
    {
        case dp::EngineKind::Fm:        return dx7;
        case dp::EngineKind::SoundFont: return none; // the model is the file: nothing to pick
        case dp::EngineKind::Sfz:       return none; // the model is the kit
    }
    return dx7;
}

float paramValue (const dp::PatchDef& patch, const ParamSpec& spec)
{
    if (spec.name.rfind (kMacroPrefix, 0) == 0)
    {
        auto macros = patch.macros;
        if (const auto* macro = dp::macroByName (macros, std::string_view (spec.name).substr (6))) return *macro;
    }
    for (const auto& [name, value] : patch.params)
        if (name == spec.name) return value;
    return spec.def;
}

void setParam (dp::PatchDef& patch, const ParamSpec& spec, float value)
{
    float v = std::min (spec.max, std::max (spec.min, value));
    if (spec.whole) v = std::round (v);
    if (auto* macro = macroOf (patch, spec.name))
    {
        *macro = v;
        return;
    }
    for (auto& [name, current] : patch.params)
        if (name == spec.name)
        {
            current = v;
            return;
        }
    patch.params.emplace_back (spec.name, v);
}

dp::PatchDef newPatch (dp::EngineKind engine, const std::string& model, const std::string& id, const std::string& name)
{
    dp::PatchDef p;
    p.engine = engine;
    p.model = model;
    p.id = id;
    p.displayName = name;
    p.origin = dp::PatchOrigin::User;
    return p;
}

dp::PatchDef userCopyOf (const dp::PatchDef& source, const std::string& id, const std::string& name)
{
    auto copy = source;
    copy.id = id;
    copy.displayName = name;
    copy.origin = dp::PatchOrigin::User;
    return copy;
}

} // namespace dp::synth
