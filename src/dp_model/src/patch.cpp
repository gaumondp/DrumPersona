// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/patch.hpp"

#include "dp_model/num.hpp"
#include "dp_model/tree.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace dp
{
namespace
{
LoadError missing (const std::string& field) { return { LoadError::Kind::MissingField, "missing field: " + field }; }
LoadError badValue (const std::string& what) { return { LoadError::Kind::BadValue, what }; }
LoadError badEnum (const std::string& what) { return { LoadError::Kind::BadEnum, what }; }

// More than this is a hostile or broken file (a DX7 voice has 155 parameters).
constexpr std::size_t kMaxPatchParams = 256;
} // namespace

std::string_view toString (EngineKind e) noexcept
{
    switch (e)
    {
        case EngineKind::Fm:        return "fm";
        case EngineKind::SoundFont: return "soundfont";
        case EngineKind::Sfz:       return "sfz";
    }
    return {};
}

std::optional<EngineKind> engineKindFromString (std::string_view s) noexcept
{
    for (auto e : { EngineKind::Fm, EngineKind::SoundFont, EngineKind::Sfz })
        if (s == toString (e)) return e;
    return std::nullopt;
}

std::string_view toString (PatchCategory c) noexcept
{
    switch (c)
    {
        case PatchCategory::Kick:       return "Kick";
        case PatchCategory::Snare:      return "Snare";
        case PatchCategory::HiHat:      return "HiHat";
        case PatchCategory::Tom:        return "Tom";
        case PatchCategory::Cymbal:     return "Cymbal";
        case PatchCategory::Percussion: return "Percussion";
        case PatchCategory::Other:      return "Other";
    }
    return {};
}

std::optional<PatchCategory> patchCategoryFromString (std::string_view s) noexcept
{
    for (auto c : { PatchCategory::Kick, PatchCategory::Snare, PatchCategory::HiHat, PatchCategory::Tom,
                    PatchCategory::Cymbal, PatchCategory::Percussion, PatchCategory::Other })
        if (s == toString (c)) return c;
    return std::nullopt;
}

std::string_view toString (PatchOrigin o) noexcept
{
    switch (o)
    {
        case PatchOrigin::Shipped:  return "shipped";
        case PatchOrigin::User:     return "user";
        case PatchOrigin::Imported: return "imported";
    }
    return {};
}

std::optional<PatchOrigin> patchOriginFromString (std::string_view s) noexcept
{
    for (auto o : { PatchOrigin::Shipped, PatchOrigin::User, PatchOrigin::Imported })
        if (s == toString (o)) return o;
    return std::nullopt;
}

float* macroByName (MacroSet& m, std::string_view name) noexcept
{
    if (name == "level") return &m.level;
    if (name == "pan") return &m.pan;
    if (name == "tune") return &m.tune;
    if (name == "decay") return &m.decay;
    if (name == "tone") return &m.tone;
    return nullptr;
}

LoadResult<PatchDef> loadPatch (const Tree& t)
{
    if (t.type != "PatchDef")
        return LoadError{ LoadError::Kind::BadStructure, "expected <PatchDef>, got <" + t.type + ">" };
    auto sv = t.get ("schemaVersion");
    if (! sv) return missing ("schemaVersion");
    auto version = parseInt (*sv);
    if (! version || *version < 0) return badValue ("schemaVersion not a number");
    if (*version > static_cast<int> (kCurrentSchemaVersion))
        return LoadError{ LoadError::Kind::FutureVersion, "schemaVersion " + *sv + " newer than supported" };

    PatchDef p;
    auto id = t.get ("id");
    if (! id || id->empty()) return missing ("id");
    p.id = *id;
    auto dn = t.get ("displayName");
    if (! dn) return missing ("displayName");
    p.displayName = *dn;
    auto engine = t.get ("engine");
    if (! engine) return missing ("engine");
    auto ek = engineKindFromString (*engine);
    if (! ek) return badEnum ("unknown engine: " + *engine);
    p.engine = *ek;
    auto model = t.get ("model");
    if (! model || model->empty()) return missing ("model");
    p.model = *model;

    if (auto c = t.get ("category"))
    {
        auto pc = patchCategoryFromString (*c);
        if (! pc) return badEnum ("unknown PatchCategory: " + *c);
        p.category = *pc;
    }
    if (auto o = t.get ("origin"))
    {
        auto po = patchOriginFromString (*o);
        if (! po) return badEnum ("unknown PatchOrigin: " + *o);
        p.origin = *po;
    }
    p.author = t.get ("author").value_or ("");
    p.license = t.get ("license").value_or ("");

    std::set<std::string> seen;
    for (const auto& c : t.children)
    {
        if (c.type == "Macro")
        {
            auto name = c.get ("name");
            if (! name) return missing ("Macro.name");
            float* slot = macroByName (p.macros, *name);
            if (slot == nullptr) return badEnum ("unknown macro: " + *name);
            if (! seen.insert ("macro:" + *name).second) return badValue ("macro given twice: " + *name);
            auto v = parseNumber (c.get ("value").value_or (""));
            if (! v || *v < 0.0f || *v > 1.0f) return badValue ("macro " + *name + " must be between 0 and 1");
            *slot = *v;
        }
        else if (c.type == "Param")
        {
            auto name = c.get ("name");
            if (! name || name->empty()) return missing ("Param.name");
            if (! seen.insert ("param:" + *name).second) return badValue ("parameter given twice: " + *name);
            if (p.params.size() >= kMaxPatchParams) return badValue ("too many parameters");
            auto v = parseNumber (c.get ("value").value_or (""));
            if (! v) return badValue ("parameter " + *name + " is not a number");
            p.params.emplace_back (*name, *v);
        }
    }
    return p;
}

LoadResult<PatchDef> loadPatchXml (const std::string& xml)
{
    auto tree = parseXml (xml);
    if (! tree) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    return loadPatch (*tree);
}

std::string patchToXml (const PatchDef& p)
{
    Tree t;
    t.type = "PatchDef";
    t.props = { { "schemaVersion", std::to_string (p.schemaVersion) },
                { "id", p.id },
                { "displayName", p.displayName },
                { "engine", std::string (toString (p.engine)) },
                { "model", p.model },
                { "category", std::string (toString (p.category)) },
                { "origin", std::string (toString (p.origin)) } };
    if (! p.author.empty()) t.props["author"] = p.author;
    if (! p.license.empty()) t.props["license"] = p.license;

    MacroSet m = p.macros; // macroByName takes a mutable set; the values are only read
    for (const char* name : { "level", "pan", "tune", "decay", "tone" })
    {
        Tree c;
        c.type = "Macro";
        c.props = { { "name", name }, { "value", formatNumber (*macroByName (m, name)) } };
        t.children.push_back (std::move (c));
    }
    for (const auto& [name, value] : p.params)
    {
        Tree c;
        c.type = "Param";
        c.props = { { "name", name }, { "value", formatNumber (value) } };
        t.children.push_back (std::move (c));
    }
    return toXml (t);
}

} // namespace dp
