// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// dp::Tree -- a neutral tree node (a tag name, string properties, ordered
// children), the on-disk shape of every asset. It mirrors a JUCE ValueTree's
// structure WITHOUT depending on JUCE, so dp_model stays pure and unit-testable
// (the plugin adapts juce::ValueTree <-> dp::Tree with a trivial 1:1 copy).
//
// Assets ship as XML ValueTree (design). This header also parses a
// small, well-formed XML subset into a dp::Tree: elements, attributes (the
// properties), nested elements (the children). No DTD, no namespaces, no CDATA
// -- enough for our own generated asset files. The loader (io.hpp) maps a
// dp::Tree onto StyleDef/PersonaDef/KitDef/BridgeDef with validation.

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dp
{

struct Tree
{
    std::string type;                                  // element/tag name
    std::map<std::string, std::string> props;          // attributes
    std::vector<Tree> children;

    bool has (const std::string& k) const { return props.find (k) != props.end(); }

    std::optional<std::string> get (const std::string& k) const
    {
        auto it = props.find (k);
        return it == props.end() ? std::nullopt : std::optional<std::string> (it->second);
    }

    // First child with the given tag, or nullptr.
    const Tree* child (const std::string& tag) const
    {
        for (const auto& c : children)
            if (c.type == tag) return &c;
        return nullptr;
    }
};

// Parse a minimal XML document into a dp::Tree. Returns nullopt on malformed
// input (the loader turns that into a load error). Supports: <Tag a="b"> ...
// </Tag>, self-closing <Tag a="b"/>, nested elements, and the five standard
// entity escapes in attribute values (&lt; &gt; &amp; &quot; &apos;).
std::optional<Tree> parseXml (const std::string& xml);

// The text as an XML attribute value: the five reserved characters as entities.
std::string escape (const std::string& s);

// Serialize a dp::Tree back to XML (for saving user assets and
// round-trip tests). Deterministic attribute order (sorted by key).
std::string toXml (const Tree&);

} // namespace dp
