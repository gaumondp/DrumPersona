// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/sfz.hpp"

#include "dp_model/num.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <set>
#include <type_traits>
#include <utility>

namespace dp::synth
{
namespace
{
using Ops = std::vector<std::pair<std::string, std::string>>;

constexpr int kMaxIncludeDepth = 8;
// A kit's text, its #define values and #include files in place, is far under these; a file past
// them (a define that doubles itself, includes that fan out) is cut there, with a warning.
constexpr std::size_t kMaxExpandedBytes = std::size_t (4) << 20;
constexpr int kMaxIncludes = 4096;

std::string trim (const std::string& s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace ((unsigned char) s[a])) ++a;
    while (b > a && std::isspace ((unsigned char) s[b - 1])) --b;
    return s.substr (a, b - a);
}

/** The text without its comments (// to the end of the line, and block comments); newlines kept. */
std::string withoutComments (const std::string& t)
{
    std::string out;
    out.reserve (t.size());
    for (std::size_t i = 0; i < t.size(); ++i)
    {
        if (t[i] == '/' && i + 1 < t.size() && t[i + 1] == '/')
        {
            while (i < t.size() && t[i] != '\n') ++i;
            if (i < t.size()) out += '\n';
        }
        else if (t[i] == '/' && i + 1 < t.size() && t[i + 1] == '*')
        {
            for (i += 2; i + 1 < t.size() && ! (t[i] == '*' && t[i + 1] == '/'); ++i)
                if (t[i] == '\n') out += '\n';
            ++i; // past the '/'
        }
        else
            out += t[i];
    }
    return out;
}

struct Expander
{
    const SfzIncludeReader& reader;
    std::vector<std::pair<std::string, std::string>> defines; // longest name first
    std::vector<std::string> stack;                           // the files being expanded
    std::vector<std::string>& warnings;
    int includes = 0;
    bool cut = false; // past kMaxExpandedBytes or kMaxIncludes: the rest is not read

    /** Stop reading, once, with a warning. */
    void stop (const std::string& why)
    {
        if (! cut) warnings.push_back (why + ": the rest of the kit is not read");
        cut = true;
    }

    /** The text with its #define values in place and its #include files expanded. */
    void expand (const std::string& text, std::string& out)
    {
        const auto clean = withoutComments (text);
        std::size_t from = 0;
        while (from <= clean.size() && ! cut)
        {
            auto to = clean.find ('\n', from);
            if (to == std::string::npos) to = clean.size();
            const auto line = trim (clean.substr (from, to - from));
            from = to + 1;
            if (line.rfind ("#define", 0) == 0)
            {
                const auto rest = trim (line.substr (7));
                const auto space = rest.find_first_of (" \t");
                if (! rest.empty() && rest[0] == '$' && space != std::string::npos)
                {
                    const auto name = rest.substr (0, space);
                    defines.erase (std::remove_if (defines.begin(), defines.end(),
                                                   [&] (const auto& d) { return d.first == name; }),
                                   defines.end());
                    defines.emplace_back (name, trim (rest.substr (space)));
                    std::sort (defines.begin(), defines.end(),
                               [] (const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
                }
                continue;
            }
            const auto substituted = substitute (line);
            if (substituted.rfind ("#include", 0) == 0)
            {
                const auto q1 = substituted.find ('"'), q2 = substituted.rfind ('"');
                const auto path = q1 != std::string::npos && q2 > q1
                    ? sfzRelativePath (substituted.substr (q1 + 1, q2 - q1 - 1))
                    : std::nullopt;
                if (! path)
                    warnings.push_back ("#include with no relative path: " + substituted);
                else if ((int) stack.size() >= kMaxIncludeDepth
                         || std::find (stack.begin(), stack.end(), *path) != stack.end())
                    warnings.push_back ("#include loops: " + *path);
                else if (++includes > kMaxIncludes)
                    stop ("more than " + std::to_string (kMaxIncludes) + " #include");
                else if (const auto child = reader ? reader (*path) : std::nullopt)
                {
                    stack.push_back (*path);
                    expand (*child, out);
                    stack.pop_back();
                }
                else
                    warnings.push_back ("#include not found: " + *path);
                continue;
            }
            if (cut) return;
            if (out.size() + substituted.size() + 1 > kMaxExpandedBytes)
            {
                stop ("the kit's text expands past 4 MB");
                return;
            }
            out += substituted;
            out += '\n';
        }
    }

    std::string substitute (std::string line)
    {
        for (const auto& [name, value] : defines)
        {
            // One pass per name, into a new line (a value is not read again for the same name).
            std::string next;
            std::size_t pos = 0;
            for (auto at = line.find (name); at != std::string::npos; at = line.find (name, pos))
            {
                next.append (line, pos, at - pos);
                next += value;
                pos = at + name.size();
                if (next.size() > kMaxExpandedBytes)
                {
                    stop ("the kit's text expands past 4 MB");
                    return {};
                }
            }
            if (pos == 0) continue; // the name is not in the line
            next.append (line, pos, std::string::npos);
            line = std::move (next);
        }
        return line;
    }
};

// Locale-free (strtod reads "0.5" as 0 under a decimal-comma locale): the whole text, or nothing.
bool parseInt (const std::string& s, std::int64_t& out)
{
    const char* first = s.data();
    if (! s.empty() && s[0] == '+') ++first; // from_chars takes no sign but '-'
    const char* last = s.data() + s.size();
    const auto [end, ec] = std::from_chars (first, last, out);
    return ! s.empty() && ec == std::errc() && end == last;
}

bool parseFloat (const std::string& s, float& out)
{
    const auto v = dp::parseNumber (s); // finite numbers only: no NaN, no inf
    if (v) out = *v;
    return v.has_value();
}

enum class Applied
{
    Ok,
    Unknown,
    Bad
};

/** One opcode on a region. */
Applied apply (SfzRegion& r, const std::string& name, const std::string& value)
{
    std::int64_t i = 0;
    float f = 0.0f;
    const auto note = [&] (int& slot) {
        const auto n = sfzNote (value);
        if (! n) return Applied::Bad;
        slot = *n;
        return Applied::Ok;
    };
    const auto integer = [&] (auto& slot, std::int64_t lo, std::int64_t hi) {
        if (! parseInt (value, i) || i < lo || i > hi) return Applied::Bad;
        slot = static_cast<std::remove_reference_t<decltype (slot)>> (i);
        return Applied::Ok;
    };
    const auto real = [&] (float& slot, float lo, float hi) {
        if (! parseFloat (value, f) || f < lo || f > hi) return Applied::Bad;
        slot = f;
        return Applied::Ok;
    };
    if (name == "sample")
    {
        r.sample = value;
        return Applied::Ok;
    }
    if (name == "key")
    {
        const auto n = sfzNote (value);
        if (! n) return Applied::Bad;
        r.loKey = r.hiKey = r.keyCenter = *n;
        return Applied::Ok;
    }
    if (name == "lokey") return note (r.loKey);
    if (name == "hikey") return note (r.hiKey);
    if (name == "pitch_keycenter") return note (r.keyCenter);
    if (name == "lovel") return integer (r.loVel, 0, 127);
    if (name == "hivel") return integer (r.hiVel, 0, 127);
    if (name == "seq_length") return integer (r.seqLength, 1, 100);
    if (name == "seq_position") return integer (r.seqPosition, 1, 100);
    if (name == "lorand") return real (r.loRand, 0.0f, 1.0f);
    if (name == "hirand") return real (r.hiRand, 0.0f, 1.0f);
    if (name == "group") return integer (r.group, INT64_MIN, INT64_MAX);
    if (name == "off_by" || name == "offby") return integer (r.offBy, INT64_MIN, INT64_MAX);
    if (name == "off_mode")
    {
        if (value == "fast")
            r.offMode = SfzOffMode::Fast;
        else if (value == "normal")
            r.offMode = SfzOffMode::Normal;
        else if (value == "time")
            r.offMode = SfzOffMode::Time;
        else
            return Applied::Bad;
        return Applied::Ok;
    }
    if (name == "off_time") return real (r.offTime, 0.0f, 100.0f);
    if (name == "ampeg_release") return real (r.ampegRelease, 0.0f, 100.0f);
    if (name == "volume") return real (r.volume, -144.0f, 48.0f);
    if (name == "group_volume") return real (r.groupVolume, -144.0f, 48.0f);
    if (name == "master_volume") return real (r.masterVolume, -144.0f, 48.0f);
    if (name == "global_volume") return real (r.globalVolume, -144.0f, 48.0f);
    if (name == "amplitude") return real (r.amplitude, 0.0f, 100.0f);
    if (name == "amp_veltrack") return real (r.ampVeltrack, -100.0f, 100.0f);
    if (name == "pan") return real (r.pan, -100.0f, 100.0f);
    if (name == "tune") return real (r.tune, -9600.0f, 9600.0f);
    if (name == "transpose") return integer (r.transpose, -127, 127);
    if (name == "pitch_keytrack") return real (r.pitchKeytrack, -1200.0f, 1200.0f);
    if (name == "lochan") return integer (r.loChan, 1, 16);
    if (name == "hichan") return integer (r.hiChan, 1, 16);
    if (name == "offset") return integer (r.offset, 0, INT64_MAX);
    if (name == "end") return integer (r.end, -1, INT64_MAX);
    if (name == "trigger")
    {
        if (value != "attack" && value != "release" && value != "first" && value != "legato" && value != "release_key")
            return Applied::Bad;
        r.onAttack = value == "attack";
        return Applied::Ok;
    }
    if (name == "loop_mode") // a drum plays once: one_shot and no_loop are what it does
        return value == "one_shot" || value == "no_loop" ? Applied::Ok : Applied::Unknown;
    if (name == "region_label" || name == "group_label" || name == "master_label" || name == "global_label")
        return Applied::Ok; // names for a player's screen
    for (const auto& [prefix, isLo] : { std::pair{ "locc", true }, std::pair{ "hicc", false } })
        if (name.rfind (prefix, 0) == 0)
        {
            std::int64_t cc = 0;
            if (! parseInt (name.substr (4), cc) || cc < 0 || cc > 127) return Applied::Unknown;
            if (! parseInt (value, i) || i < 0 || i > 127) return Applied::Bad;
            auto it = std::find_if (r.cc.begin(), r.cc.end(), [cc] (const SfzCcRange& c) { return c.cc == cc; });
            if (it == r.cc.end()) it = r.cc.insert (r.cc.end(), SfzCcRange{ (int) cc, 0, 127 });
            (isLo ? it->lo : it->hi) = (int) i;
            return Applied::Ok;
        }
    return Applied::Unknown;
}

/** A token of the text: a header (<name>) or an opcode (name=value). */
struct Token
{
    bool header{ false };
    std::string name, value;
};

std::vector<Token> tokens (const std::string& text)
{
    std::vector<Token> out;
    std::size_t from = 0;
    while (from <= text.size())
    {
        auto to = text.find ('\n', from);
        if (to == std::string::npos) to = text.size();
        const std::string line = text.substr (from, to - from);
        from = to + 1;
        // Where each token starts: a header, or a name= at the start or after a space or a header.
        struct Start
        {
            std::size_t at, valueAt;
            bool header;
            std::string name;
        };
        std::vector<Start> starts;
        for (std::size_t i = 0; i < line.size(); ++i)
        {
            if (line[i] == '<')
            {
                const auto close = line.find ('>', i);
                if (close == std::string::npos) break;
                starts.push_back ({ i, close + 1, true, line.substr (i + 1, close - i - 1) });
                i = close;
                continue;
            }
            const bool boundary = i == 0 || std::isspace ((unsigned char) line[i - 1]) || line[i - 1] == '>';
            if (! boundary || ! (std::isalnum ((unsigned char) line[i]) || line[i] == '_')) continue;
            std::size_t j = i;
            while (j < line.size() && (std::isalnum ((unsigned char) line[j]) || line[j] == '_')) ++j;
            if (j < line.size() && line[j] == '=')
            {
                starts.push_back ({ i, j + 1, false, line.substr (i, j - i) });
                i = j;
            }
        }
        for (std::size_t k = 0; k < starts.size(); ++k)
        {
            const auto& s = starts[k];
            if (s.header)
            {
                out.push_back ({ true, s.name, {} });
                continue;
            }
            const auto stop = k + 1 < starts.size() ? starts[k + 1].at : line.size();
            out.push_back ({ false, s.name, trim (line.substr (s.valueAt, stop - s.valueAt)) });
        }
    }
    return out;
}

std::string regions (int n) { return std::to_string (n) + (n == 1 ? " region" : " regions"); }
} // namespace

std::optional<int> sfzNote (const std::string& s)
{
    std::int64_t n = 0;
    if (parseInt (s, n)) return n >= 0 && n <= 127 ? std::optional<int> ((int) n) : std::nullopt;
    if (s.size() < 2) return std::nullopt;
    static const int pcs[] = { 9, 11, 0, 2, 4, 5, 7 }; // a b c d e f g
    const char letter = (char) std::tolower ((unsigned char) s[0]);
    if (letter < 'a' || letter > 'g') return std::nullopt;
    int pc = pcs[letter - 'a'];
    std::size_t at = 1;
    if (s[at] == '#')
    {
        ++pc;
        ++at;
    }
    else if (s[at] == 'b' && at + 1 < s.size() && (s[at + 1] == '-' || std::isdigit ((unsigned char) s[at + 1])))
    {
        --pc;
        ++at;
    }
    std::int64_t octave = 0;
    // The octaves of MIDI (-1..9), checked before the product can overflow.
    if (! parseInt (s.substr (at), octave) || octave < -1 || octave > 9) return std::nullopt;
    const std::int64_t midi = (octave + 1) * 12 + pc;
    return midi >= 0 && midi <= 127 ? std::optional<int> ((int) midi) : std::nullopt;
}

std::optional<std::string> sfzRelativePath (const std::string& path)
{
    std::string p = path;
    std::replace (p.begin(), p.end(), '\\', '/');
    if (p.empty() || p[0] == '/' || (p.size() > 1 && p[1] == ':')) return std::nullopt;
    std::vector<std::string> parts;
    std::size_t from = 0;
    while (from <= p.size())
    {
        auto to = p.find ('/', from);
        if (to == std::string::npos) to = p.size();
        const auto part = p.substr (from, to - from);
        from = to + 1;
        if (part.empty() || part == ".") continue;
        if (part == ".." && ! parts.empty() && parts.back() != "..")
            parts.pop_back();
        else
            parts.push_back (part);
    }
    if (parts.empty()) return std::nullopt;
    std::string out;
    for (const auto& part : parts) out += (out.empty() ? "" : "/") + part;
    return out;
}

std::string sfzWithSamples (const std::string& text, const std::function<std::string (const std::string&)>& rename)
{
    // Which bytes are code: everything but // ... and /* ... */ (the reader's comment rule).
    std::vector<bool> code (text.size(), true);
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/')
            for (; i < text.size() && text[i] != '\n'; ++i) code[i] = false;
        else if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '*')
        {
            const auto close = text.find ("*/", i + 2);
            const auto stop = close == std::string::npos ? text.size() : close + 2;
            for (; i < stop; ++i) code[i] = false;
            --i;
        }
    }
    // Where an opcode starts (the reader's rule): a name= at the start of a line, after a space or a '>'.
    const auto opcodeAt = [&] (std::size_t i) -> std::size_t { // the name's length, 0 when none starts here
        if (! code[i] || ! (std::isalnum ((unsigned char) text[i]) || text[i] == '_')) return 0;
        if (i > 0 && text[i - 1] != '\n' && ! std::isspace ((unsigned char) text[i - 1]) && text[i - 1] != '>')
            return 0;
        std::size_t j = i;
        while (j < text.size() && code[j] && (std::isalnum ((unsigned char) text[j]) || text[j] == '_')) ++j;
        return j < text.size() && code[j] && text[j] == '=' ? j - i : 0;
    };

    std::string out;
    out.reserve (text.size());
    for (std::size_t i = 0; i < text.size();)
    {
        const auto len = opcodeAt (i);
        if (len == 0 || text.compare (i, len, "sample") != 0 || len != 6)
        {
            out += text[i++];
            continue;
        }
        const auto valueAt = i + len + 1;
        auto stop = valueAt; // the value runs to the next opcode, header, comment or line end
        while (stop < text.size() && code[stop] && text[stop] != '\n' && text[stop] != '<' && opcodeAt (stop) == 0)
            ++stop;
        auto a = valueAt, b = stop;
        while (a < b && std::isspace ((unsigned char) text[a])) ++a;
        while (b > a && std::isspace ((unsigned char) text[b - 1])) --b;
        out.append (text, i, a - i);
        out += a < b ? rename (text.substr (a, b - a)) : std::string();
        out.append (text, b, stop - b);
        i = stop;
    }
    return out;
}

std::string sfzPreparedPath (const std::string& sample)
{
    std::string p = sample;
    std::replace (p.begin(), p.end(), '\\', '/');
    const auto slash = p.rfind ('/');
    const auto dot = p.rfind ('.');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) p.erase (dot);
    return p + ".flac";
}

SfzInstrument parseSfz (const std::string& text, const SfzIncludeReader& include)
{
    SfzInstrument out;
    std::string expanded;
    Expander{ include, {}, {}, out.warnings }.expand (text, expanded);

    enum class Level
    {
        None,
        Control,
        Global,
        Master,
        Group,
        Region,
        Skip
    } level = Level::None;
    Ops global, master, group, region;
    std::string defaultPath;
    int keyOffset = 0;
    bool inRegion = false;
    std::map<std::string, int> unknown, skippedHeaders;
    std::set<std::string> bad;
    int absolute = 0, noSample = 0, outside = 0, channelled = 0;

    const auto finish = [&] {
        if (! inRegion) return;
        inRegion = false;
        SfzRegion r;
        std::set<std::string> seen;
        for (const Ops* ops : { &global, &master, &group, &region })
            for (const auto& [name, value] : *ops)
            {
                std::string both = name; // name=value, as the file has it
                both += '=';
                both += value;
                switch (apply (r, name, value))
                {
                    case Applied::Ok: break;
                    case Applied::Unknown:
                        if (seen.insert (name).second) ++unknown[name == "loop_mode" ? both : name];
                        break;
                    case Applied::Bad: bad.insert (both); break;
                }
            }
        if (r.sample.empty())
        {
            ++noSample;
            return;
        }
        if (r.sample[0] != '*') // a generated sound (*silence, *sine): no file
        {
            const auto path = sfzRelativePath (defaultPath + r.sample);
            if (! path)
            {
                ++absolute;
                return;
            }
            r.sample = *path;
        }
        for (int* k : { &r.loKey, &r.hiKey, &r.keyCenter })
        {
            *k += keyOffset;
            if (*k < 0 || *k > 127) ++outside;
            *k = std::clamp (*k, 0, 127);
        }
        if (r.loChan > 1 || r.hiChan < 16) ++channelled;
        out.regions.push_back (std::move (r));
    };

    for (const auto& t : tokens (expanded))
    {
        if (t.header)
        {
            finish();
            if (t.name == "region")
            {
                region.clear();
                inRegion = true;
                level = Level::Region;
            }
            else if (t.name == "group")
            {
                group.clear();
                level = Level::Group;
            }
            else if (t.name == "master")
            {
                master.clear();
                group.clear();
                level = Level::Master;
            }
            else if (t.name == "global")
            {
                global.clear();
                master.clear();
                group.clear();
                level = Level::Global;
            }
            else if (t.name == "control")
                level = Level::Control;
            else
            {
                ++skippedHeaders["<" + t.name + ">"];
                level = Level::Skip;
            }
            continue;
        }
        switch (level)
        {
            case Level::None:    ++unknown["(before any header) " + t.name]; break;
            case Level::Skip:    break;
            case Level::Control: {
                std::int64_t n = 0;
                if (t.name == "default_path")
                {
                    auto p = t.value;
                    std::replace (p.begin(), p.end(), '\\', '/');
                    defaultPath = p.empty() || p.back() == '/' ? p : p + "/";
                }
                else if (t.name == "note_offset" || t.name == "octave_offset")
                {
                    // At most the keyboard: past it, no key is left to play (and no overflow).
                    const bool octaves = t.name == "octave_offset";
                    if (parseInt (t.value, n) && std::abs (n) <= (octaves ? 10 : 127))
                        keyOffset = std::clamp (keyOffset + (int) n * (octaves ? 12 : 1), -127, 127);
                    else
                        bad.insert (t.name + "=" + t.value);
                }
                else if (t.name.rfind ("set_cc", 0) == 0 && parseInt (t.name.substr (6), n) && n >= 0 && n <= 127)
                {
                    std::int64_t v = 0;
                    if (parseInt (t.value, v) && v >= 0 && v <= 127)
                        out.ccDefaults[(int) n] = (int) v;
                    else
                        bad.insert (t.name + "=" + t.value);
                }
                else if (t.name.rfind ("label_cc", 0) != 0) // a controller's name on a player's screen
                    ++unknown["<control> " + t.name];
                break;
            }
            case Level::Global: global.emplace_back (t.name, t.value); break;
            case Level::Master: master.emplace_back (t.name, t.value); break;
            case Level::Group:  group.emplace_back (t.name, t.value); break;
            case Level::Region: region.emplace_back (t.name, t.value); break;
        }
    }
    finish();

    for (const auto& [name, n] : unknown) out.warnings.push_back ("not played: " + name + " (" + regions (n) + ")");
    for (const auto& v : bad) out.warnings.push_back ("bad value, not played: " + v);
    for (const auto& [h, n] : skippedHeaders)
        out.warnings.push_back ("skipped: " + h + " (" + std::to_string (n) + ")");
    if (absolute > 0) out.warnings.push_back ("an absolute sample path, region dropped: " + regions (absolute));
    if (noSample > 0) out.warnings.push_back ("no sample, region dropped: " + regions (noSample));
    if (outside > 0)
        out.warnings.push_back ("a key past 0-127 after note_offset, held at the edge: " + regions (outside));
    if (channelled > 0)
        out.warnings.push_back ("a MIDI channel range (lochan, hichan), played on every channel: "
                                + regions (channelled));
    if (out.regions.empty()) out.error = "not an SFZ instrument: no region with a sample";
    return out;
}

} // namespace dp::synth
