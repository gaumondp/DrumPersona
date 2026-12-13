// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/prefs.hpp"

#include "dp_model/tree.hpp"

#include <string>

namespace dp
{
namespace
{
const char* middleCName (MiddleC m) { return m == MiddleC::C3 ? "C3" : "C4"; }

const char* notationName (Notation n)
{
    switch (n)
    {
        case Notation::Letters: return "Letters";
        case Notation::Solfege: return "Solfege";
        case Notation::Both:    return "Both";
        default:                return "Auto";
    }
}
} // namespace

std::string prefsToXml (const Prefs& p)
{
    Tree t;
    t.type = "Prefs";
    t.props["middleC"] = middleCName (p.middleC);
    t.props["notation"] = notationName (p.notation);
    t.props["theme"] = p.theme; // escaped by the writer: a user theme may name itself anything
    t.props["language"] = p.language;
    t.props["visualOffsetMs"] = std::to_string (p.visualOffsetMs);
    return toXml (t);
}

std::optional<Prefs> loadPrefsXml (const std::string& xml)
{
    const auto tree = parseXml (xml);
    if (! tree || tree->type != "Prefs") return std::nullopt;
    Prefs p;
    if (const auto m = tree->get ("middleC"))
    {
        if (*m == "C3")
            p.middleC = MiddleC::C3;
        else if (*m == "C4")
            p.middleC = MiddleC::C4;
        else
            return std::nullopt;
    }
    if (const auto n = tree->get ("notation"))
    {
        if (*n == "Auto")
            p.notation = Notation::Auto;
        else if (*n == "Letters")
            p.notation = Notation::Letters;
        else if (*n == "Solfege")
            p.notation = Notation::Solfege;
        else if (*n == "Both")
            p.notation = Notation::Both;
        else
            return std::nullopt;
    }
    if (const auto th = tree->get ("theme"))
    {
        if (th->empty()) return std::nullopt;
        p.theme = *th;
    }
    if (const auto l = tree->get ("language"))
    {
        if (*l != "en" && *l != "fr" && *l != "es") return std::nullopt;
        p.language = *l;
    }
    if (const auto v = tree->get ("visualOffsetMs"))
    {
        // Digits only, with an optional leading minus: std::stoi would also take "12ms" or " 3".
        const std::size_t digitsFrom = (! v->empty() && (*v)[0] == '-') ? 1 : 0;
        const bool number = v->size() > digitsFrom && v->size() <= 4
            && v->find_first_not_of ("0123456789", digitsFrom) == std::string::npos;
        if (! number) return std::nullopt;
        const int ms = std::stoi (*v);
        if (ms < kVisualOffsetMinMs || ms > kVisualOffsetMaxMs) return std::nullopt;
        p.visualOffsetMs = ms;
    }
    return p;
}

std::string namesToXml (const Names& names)
{
    Tree t;
    t.type = "Names";
    for (const auto& [id, name] : names)
    {
        Tree n;
        n.type = "Name";
        n.props["id"] = id;
        n.props["name"] = name; // escaped by the writer
        t.children.push_back (std::move (n));
    }
    return toXml (t);
}

std::optional<Names> loadNamesXml (const std::string& xml)
{
    const auto tree = parseXml (xml);
    if (! tree || tree->type != "Names") return std::nullopt;
    Names out;
    for (const auto& c : tree->children)
    {
        const auto id = c.get ("id");
        const auto name = c.get ("name");
        if (c.type == "Name" && id && name && ! id->empty() && ! name->empty()) out[*id] = *name;
    }
    return out;
}

} // namespace dp
