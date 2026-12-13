// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/tree.hpp"

#include <cctype>
#include <sstream>

namespace dp
{
namespace
{
// --- XML entity (un)escaping for attribute values ---------------------------
std::string unescape (const std::string& s)
{
    std::string out;
    out.reserve (s.size());
    for (std::size_t i = 0; i < s.size();)
    {
        if (s[i] == '&')
        {
            if (s.compare (i, 4, "&lt;") == 0)
            {
                out += '<';
                i += 4;
                continue;
            }
            if (s.compare (i, 4, "&gt;") == 0)
            {
                out += '>';
                i += 4;
                continue;
            }
            if (s.compare (i, 5, "&amp;") == 0)
            {
                out += '&';
                i += 5;
                continue;
            }
            if (s.compare (i, 6, "&quot;") == 0)
            {
                out += '"';
                i += 6;
                continue;
            }
            if (s.compare (i, 6, "&apos;") == 0)
            {
                out += '\'';
                i += 6;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

// --- Recursive-descent parser over a string ---------------------------------
struct Parser
{
    const std::string& s;
    std::size_t i{ 0 };
    bool ok{ true };

    explicit Parser (const std::string& src) : s (src) {}

    void skipWs()
    {
        while (i < s.size() && std::isspace ((unsigned char) s[i])) ++i;
    }

    // Skip <?xml ...?> and <!-- ... --> prologue/comments.
    void skipProlog()
    {
        for (;;)
        {
            skipWs();
            if (s.compare (i, 2, "<?") == 0)
            {
                auto end = s.find ("?>", i);
                if (end == std::string::npos)
                {
                    ok = false;
                    return;
                }
                i = end + 2;
            }
            else if (s.compare (i, 4, "<!--") == 0)
            {
                auto end = s.find ("-->", i);
                if (end == std::string::npos)
                {
                    ok = false;
                    return;
                }
                i = end + 3;
            }
            else
                return;
        }
    }

    std::string readName()
    {
        std::size_t start = i;
        while (i < s.size() && (std::isalnum ((unsigned char) s[i]) || s[i] == '_' || s[i] == '-' || s[i] == '.')) ++i;
        return s.substr (start, i - start);
    }

    // Our deepest asset nests 4 levels; a file nested deeper than this is
    // refused, so a hostile one cannot overflow the stack (the parse recurses).
    static constexpr int kMaxDepth = 64;
    int depth = 0;

    Tree parseElement()
    {
        Tree node;
        if (i >= s.size() || s[i] != '<' || depth >= kMaxDepth)
        {
            ok = false;
            return node;
        }
        const struct Level
        {
            int& d;
            explicit Level (int& x) : d (++x) {}
            ~Level() { --d; }
            Level (const Level&) = delete;
            Level& operator= (const Level&) = delete;
        } level (depth);
        ++i; // '<'
        node.type = readName();
        if (node.type.empty())
        {
            ok = false;
            return node;
        }

        // Attributes.
        for (;;)
        {
            skipWs();
            if (i >= s.size())
            {
                ok = false;
                return node;
            }
            if (s[i] == '/' || s[i] == '>') break;
            std::string key = readName();
            if (key.empty())
            {
                ok = false;
                return node;
            }
            skipWs();
            if (i >= s.size() || s[i] != '=')
            {
                ok = false;
                return node;
            }
            ++i; // '='
            skipWs();
            if (i >= s.size() || s[i] != '"')
            {
                ok = false;
                return node;
            }
            ++i; // opening quote
            std::size_t vstart = i;
            while (i < s.size() && s[i] != '"') ++i;
            if (i >= s.size())
            {
                ok = false;
                return node;
            }
            node.props[key] = unescape (s.substr (vstart, i - vstart));
            ++i; // closing quote
        }

        skipWs();
        if (s.compare (i, 2, "/>") == 0)
        {
            i += 2;
            return node;
        } // self-closing
        if (i >= s.size() || s[i] != '>')
        {
            ok = false;
            return node;
        }
        ++i; // '>'

        // Children until the matching close tag.
        for (;;)
        {
            skipWs();
            if (i >= s.size())
            {
                ok = false;
                return node;
            }
            if (s.compare (i, 2, "</") == 0)
            {
                i += 2;
                std::string close = readName();
                skipWs();
                if (close != node.type || i >= s.size() || s[i] != '>')
                {
                    ok = false;
                    return node;
                }
                ++i; // '>'
                return node;
            }
            if (s.compare (i, 4, "<!--") == 0)
            {
                auto end = s.find ("-->", i);
                if (end == std::string::npos)
                {
                    ok = false;
                    return node;
                }
                i = end + 3;
                continue;
            }
            if (s[i] == '<')
            {
                node.children.push_back (parseElement());
                if (! ok) return node;
            }
            else
            {
                // Text content is ignored (our assets carry data in attributes
                // and child elements, never in text nodes).
                while (i < s.size() && s[i] != '<') ++i;
            }
        }
    }
};

void writeNode (std::ostringstream& out, const Tree& n, int depth)
{
    const std::string pad (static_cast<std::size_t> (depth) * 2, ' ');
    out << pad << '<' << n.type;
    for (const auto& [k, v] : n.props) // std::map => sorted, deterministic
        out << ' ' << k << "=\"" << escape (v) << '"';
    if (n.children.empty())
    {
        out << "/>\n";
        return;
    }
    out << ">\n";
    for (const auto& c : n.children) writeNode (out, c, depth + 1);
    out << pad << "</" << n.type << ">\n";
}
} // namespace

std::string escape (const std::string& s)
{
    std::string out;
    out.reserve (s.size());
    for (char c : s)
    {
        switch (c)
        {
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '&':  out += "&amp;"; break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:   out += c; break;
        }
    }
    return out;
}

std::optional<Tree> parseXml (const std::string& xml)
{
    Parser p (xml);
    p.skipProlog();
    if (! p.ok) return std::nullopt;
    p.skipWs();
    if (p.i >= xml.size() || xml[p.i] != '<') return std::nullopt;
    Tree root = p.parseElement();
    if (! p.ok) return std::nullopt;
    p.skipWs();
    // Trailing content after the root element is not allowed.
    if (p.i != xml.size()) return std::nullopt;
    return root;
}

std::string toXml (const Tree& t)
{
    std::ostringstream out;
    writeNode (out, t, 0);
    return out.str();
}

} // namespace dp
