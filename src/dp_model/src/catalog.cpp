// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/catalog.hpp"
#include "dp_model/kit_edit.hpp" // kMaxPadLabel, redirectPad
#include "dp_model/num.hpp"

#include "dp_model/robust.hpp"
#include "dp_model/tree.hpp"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <set>
#include <sstream>

namespace dp
{
namespace
{
constexpr int kSchemaVersion = 1;

bool isShortId (const std::string& s)
{
    static const std::string alphabet = "0123456789abcdefghjkmnpqrstvwxyz";
    return s.size() == 8
        && std::all_of (s.begin(), s.end(), [] (char c) { return alphabet.find (c) != std::string::npos; });
}

bool isSha256 (const std::string& s)
{
    return s.size() == 64
        && std::all_of (s.begin(), s.end(), [] (char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

/** A whole number of at most 19 digits, or nullopt. */
std::optional<std::uint64_t> wholeNumber (const std::string& s)
{
    if (s.empty() || s.size() > 19 || ! std::all_of (s.begin(), s.end(), [] (char c) { return c >= '0' && c <= '9'; }))
        return std::nullopt;
    return std::stoull (s);
}

/** The kit of a <Kit>, or the reason it is refused. */
std::optional<std::string> readKit (const Tree& t, CatalogKit& k)
{
    k.id = t.get ("id").value_or ("");
    if (! isShortId (k.id)) return "id is not 8 Crockford base32 characters";
    k.name = t.get ("name").value_or ("");
    if (k.name.empty() || k.name.size() > 80) return "no name, or a name over 80 characters";
    const auto nature = t.get ("nature").value_or ("");
    if (nature != "drums" && nature != "percussion") return "nature is neither drums nor percussion";
    k.percussion = nature == "percussion";
    k.url = t.get ("url").value_or ("");
    const std::string prefix (kCatalogUrlPrefix);
    if (k.url.compare (0, prefix.size(), prefix) != 0 || k.url.size() > 400
        || k.url.find_first_of (" \"<>\\") != std::string::npos)
        return "url is not a release asset of drumpersona-kits";
    // The file: an .sf2, or an SFZ kit as a .zip holding its .sfz (named) and its samples.
    const auto format = t.get ("format").value_or ("sf2");
    const auto endsWith = [] (const std::string& s, const char* tail) {
        const std::string t (tail);
        return s.size() >= t.size() && s.compare (s.size() - t.size(), t.size(), t) == 0;
    };
    if (format == "sfz")
    {
        k.format = CatalogFormat::Sfz;
        k.sfzPath = t.get ("sfz").value_or ("");
        if (k.sfzPath.empty() || k.sfzPath.size() > 200 || ! isSafeRelative (k.sfzPath)
            || ! endsWith (k.sfzPath, ".sfz") || k.sfzPath.find ('\\') != std::string::npos)
            return "sfz does not name an .sfz file inside the archive";
        if (! endsWith (k.url, ".zip")) return "an SFZ kit's url is not a .zip";
    }
    else if (format == "sf2")
    {
        if (! endsWith (k.url, ".sf2")) return "a SoundFont kit's url is not an .sf2";
    }
    else
        return "format is neither sf2 nor sfz";
    // What it plays and what it suits: both optional, each word checked.
    {
        std::istringstream words (t.get ("pieces").value_or (""));
        for (std::string w; words >> w;)
        {
            const auto p = pieceFromString (w);
            if (! p) return "pieces names an unknown piece";
            k.pieces.push_back (*p);
        }
        if (const auto f = t.get ("families"); f && ! f->empty())
            for (std::size_t from = 0; from <= f->size();)
            {
                const auto to = std::min (f->find ('|', from), f->size());
                const auto family = f->substr (from, to - from);
                if (family.empty() || family.size() > 40) return "a family is not 1 to 40 characters";
                k.families.push_back (family);
                from = to + 1;
            }
    }
    k.sha256 = t.get ("sha256").value_or ("");
    if (! isSha256 (k.sha256)) return "sha256 is not 64 lowercase hex digits";
    const auto size = wholeNumber (t.get ("size").value_or (""));
    if (! size || *size == 0 || *size > kCatalogMaxSize) return "size is not 1 byte to 1 GB";
    k.size = *size;
    for (const auto& c : t.children)
    {
        if (c.type == "Preset")
        {
            const auto bank = wholeNumber (c.get ("bank").value_or (""));
            const auto preset = wholeNumber (c.get ("preset").value_or (""));
            if (! bank || ! preset || *bank > 128 || *preset > 127)
                return "a Preset is not bank 0 to 128, preset 0 to 127";
            k.presets.emplace_back ((int) *bank, (int) *preset);
            continue;
        }
        if (c.type == "Variant")
        {
            // Another kit from the same file: its name, then what it changes, pad by pad.
            CatalogVariant v;
            v.name = c.get ("name").value_or ("");
            if (v.name.empty() || v.name.size() > 40
                || std::any_of (v.name.begin(), v.name.end(), [] (char ch) { return (unsigned char) ch < 0x20; }))
                return "a Variant's name is not 1 to 40 characters";
            if (k.variants.size() == kCatalogMaxVariants) return "more than 8 Variants";
            for (const auto& vk : c.children)
            {
                if (vk.type != "Key") continue;
                const auto piece = pieceFromString (vk.get ("piece").value_or (""));
                if (! piece) return "a Variant's Key names an unknown piece";
                if (const auto tune = vk.get ("tune"))
                {
                    const auto t = parseNumber (*tune);
                    if (! t || ! std::isfinite (*t) || *t < 0.0f || *t > 1.0f) return "a Variant's tune is not 0 to 1";
                    v.tunes.emplace_back (*piece, *t);
                }
                else if (const auto to = vk.get ("redirect"))
                {
                    const auto target = pieceFromString (*to);
                    if (! target || *target == *piece) return "a Variant's redirect names no other piece";
                    v.routes.emplace_back (*piece, *target);
                }
                else if (vk.get ("none").value_or ("") == "true")
                    v.routes.emplace_back (*piece, std::nullopt);
                else
                    return "a Variant's Key has no tune, redirect or none";
            }
            if (v.tunes.empty() && v.routes.empty()) return "a Variant changes nothing";
            k.variants.push_back (std::move (v));
            continue;
        }
        if (c.type != "Key") continue;
        const auto piece = pieceFromString (c.get ("piece").value_or (""));
        if (! piece) return "a Key names an unknown piece";
        if (const auto label = c.get ("label"))
        {
            // A pad's name, as the kit editor allows one: 1 to 40 bytes, no control character.
            if (label->empty() || label->size() > kMaxPadLabel
                || std::any_of (label->begin(), label->end(), [] (char ch) { return (unsigned char) ch < 0x20; }))
                return "a Key's label is not 1 to 40 characters";
            k.labels.emplace_back (*piece, *label);
        }
        if (const auto name = c.get ("articulation"))
        {
            // A brush or mallet stroke of the pad, on a key of its own.
            const auto art = articulationFromString (*name);
            const auto key = wholeNumber (c.get ("key").value_or (""));
            if (! art || ! isStickArticulation (*art) || ! key || *key > 127)
                return "a Key's articulation is not Brush or Mallet on a key 0 to 127";
            k.articulations.push_back ({ *piece, *art, (int) *key });
            continue;
        }
        if (c.get ("none").value_or ("") == "true")
        {
            k.keys.emplace_back (*piece, -1);
            continue;
        }
        const auto key = wholeNumber (c.get ("key").value_or (""));
        if (! key || *key > 127) return "a Key's key is not 0 to 127";
        k.keys.emplace_back (*piece, (int) *key);
        for (const auto& [name, value] : c.props)
        {
            if (name.rfind ("cc", 0) != 0) continue;
            const auto cc = wholeNumber (name.substr (2));
            const auto v = wholeNumber (value);
            if (! cc || ! v || *cc > 127 || *v > 127) return "a Key's controller is not cc0 to cc127 at 0 to 127";
            k.controllers.push_back ({ *piece, (int) *cc, (int) *v });
        }
    }
    return std::nullopt;
}
} // namespace

KitDef catalogVariantKit (const KitDef& base, const CatalogVariant& variant)
{
    KitDef kit = base;
    kit.displayName = (base.displayName + " - " + variant.name).substr (0, 80);
    for (const auto& [piece, tune] : variant.tunes)
        for (auto& pad : kit.pieces)
            if (pad.piece == piece) pad.tune = tune;
    // The routes after the tunes, each on what the kit plays then: a redirect to a pad the kit
    // lacks (or one an earlier route took away) mutes the piece instead.
    for (const auto& [piece, to] : variant.routes)
    {
        std::vector<Piece> reset;
        if (! to || ! redirectPad (kit, piece, *to, reset)) mutePad (kit, piece);
    }
    sanitizeKit (kit);
    return kit;
}

const std::vector<std::string>& acceptedLicences()
{
    static const std::vector<std::string> l{
        "CC0-1.0", "CC-BY-3.0",  "CC-BY-4.0",        "CC-BY-SA-3.0",     "CC-BY-SA-4.0",
        "MIT",     "Apache-2.0", "GPL-2.0-or-later", "GPL-3.0-or-later", "LicenseRef-GeneralUser-GS-2.0"
    };
    return l;
}

CatalogRead readCatalog (const std::string& xml)
{
    CatalogRead out;
    if (! withinSizeLimit (xml.size()))
    {
        out.error = "The kit list is too large to be one.";
        return out;
    }
    const auto tree = parseXml (xml);
    if (! tree || tree->type != "KitIndex")
    {
        out.error = "The kit list could not be read.";
        return out;
    }
    const auto schema = wholeNumber (tree->get ("schemaVersion").value_or (""));
    if (! schema || *schema < 1)
    {
        out.error = "The kit list could not be read.";
        return out;
    }
    if (*schema > (std::uint64_t) kSchemaVersion)
    {
        out.error = "newer";
        return out;
    }
    const auto revision = wholeNumber (tree->get ("revision").value_or (""));
    if (! revision || *revision > 1000000000)
    {
        out.error = "The kit list could not be read.";
        return out;
    }
    Catalog cat;
    cat.revision = (int) *revision;
    std::set<std::string> ids;
    const auto& licences = acceptedLicences();
    for (const auto& col : tree->children)
    {
        if (col.type != "Collection") continue;
        CatalogKit base;
        base.collectionId = col.get ("id").value_or ("");
        base.collectionName = col.get ("name").value_or ("");
        base.author = col.get ("author").value_or ("");
        base.licence = col.get ("licence").value_or ("");
        base.source = col.get ("source").value_or ("");
        base.originNotGuaranteed = col.get ("originNotGuaranteed").value_or ("") == "true";
        std::string colError;
        if (base.collectionId.empty() || base.collectionName.empty() || base.author.empty())
            colError = "its collection has no id, name or author";
        else if (std::find (licences.begin(), licences.end(), base.licence) == licences.end())
            colError = "licence " + base.licence + " is not one DrumPersona accepts";
        else if (base.source.compare (0, 8, "https://") != 0)
            colError = "its collection's source is not an https page";
        for (const auto& t : col.children)
        {
            if (t.type != "Kit") continue;
            const auto id = t.get ("id").value_or ("?");
            if (! colError.empty())
            {
                out.refused.push_back (id + ": " += colError);
                continue;
            }
            CatalogKit k = base;
            if (const auto why = readKit (t, k))
            {
                out.refused.push_back (id + ": " + *why);
                continue;
            }
            if (! ids.insert (k.id).second)
            {
                out.refused.push_back (id + ": id used twice");
                continue;
            }
            cat.kits.push_back (std::move (k));
        }
    }
    out.catalog = std::move (cat);
    return out;
}

Catalog mergeCatalogs (const Catalog& embedded, const Catalog& online)
{
    const bool onlineNewer = online.revision > embedded.revision;
    const Catalog& newer = onlineNewer ? online : embedded;
    const Catalog& older = onlineNewer ? embedded : online;
    Catalog out;
    out.revision = newer.revision;
    out.kits = newer.kits;
    for (const auto& k : older.kits)
        if (std::none_of (newer.kits.begin(), newer.kits.end(), [&k] (const CatalogKit& n) { return n.id == k.id; }))
        {
            auto kept = k;
            kept.withdrawn = true;
            out.kits.push_back (kept);
        }
    return out;
}

namespace
{
/** One key's entry: the piece, its key, the controllers it plays with and its label. */
std::string keyEntry (const CatalogKit& kit, Piece piece, int key)
{
    std::string e = "Key " + std::string (toString (piece)) + "=" + std::to_string (key);
    for (const auto& c : kit.controllers)
        if (c.piece == piece) e += " cc" + std::to_string (c.cc) + "=" + std::to_string (c.value);
    for (const auto& [p, label] : kit.labels)
        if (p == piece) e += " label=" + label;
    return e;
}

/** One stroke's entry: the piece, its stick and its key. */
std::string strokeEntry (const CatalogArticulation& a)
{
    return "Stroke " + std::string (toString (a.piece)) + " " + std::string (toString (a.articulation)) + "="
        + std::to_string (a.key);
}

/** Whether `entry` is one of the ';'-separated entries of `map`. */
bool hasEntry (const std::string& map, const std::string& entry)
{
    for (std::size_t from = 0; from <= map.size();)
    {
        auto to = map.find (';', from);
        if (to == std::string::npos) to = map.size();
        if (map.compare (from, to - from, entry) == 0) return true;
        from = to + 1;
    }
    return false;
}
} // namespace

std::string catalogMapText (const CatalogKit& kit)
{
    std::string out;
    const auto add = [&out] (const std::string& e) {
        out += (out.empty() ? "" : ";") + e;
    };
    for (const auto& [piece, key] : kit.keys) add (keyEntry (kit, piece, key));
    for (const auto& a : kit.articulations) add (strokeEntry (a));
    return out;
}

CatalogKit catalogMapAdded (const CatalogKit& kit, const std::string& oldMap)
{
    CatalogKit out = kit;
    out.keys.clear();
    out.articulations.clear();
    for (const auto& [piece, key] : kit.keys)
        if (! hasEntry (oldMap, keyEntry (kit, piece, key))) out.keys.emplace_back (piece, key);
    for (const auto& a : kit.articulations)
        if (! hasEntry (oldMap, strokeEntry (a))) out.articulations.push_back (a);
    return out;
}

KitInstallState installStateOf (const CatalogKit& kit, const std::vector<InstalledCatalogKit>& installed)
{
    bool any = false, mapChanged = false;
    for (const auto& k : installed)
        if (k.id == kit.id)
        {
            if (k.sha256 != kit.sha256)
                any = true;
            else if (k.map == catalogMapText (kit))
                return KitInstallState::Installed;
            else
                mapChanged = true;
        }
    if (mapChanged) return KitInstallState::MapUpdated;
    return any ? KitInstallState::NewVersion : KitInstallState::NotInstalled;
}

} // namespace dp
