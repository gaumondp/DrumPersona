// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/kit_recipe.hpp"

#include "dp_model/num.hpp"
#include "dp_model/robust.hpp"
#include "dp_model/tree.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <locale>
#include <set>
#include <sstream>

namespace dp::synth
{
namespace
{
/** A number as the files write it: the shortest form ("0.04", "60"). */
std::string num (double v)
{
    std::ostringstream s;
    s.imbue (std::locale::classic());
    s << v;
    return s.str();
}

std::optional<double> number (const dp::Tree& t, const char* key, double lo, double hi)
{
    const auto v = t.get (key);
    if (! v) return std::nullopt;
    const auto d = dp::parseNumber (*v); // locale-free, as the files write it (num)
    if (! d || ! (*d >= lo && *d <= hi)) return std::nan ("");
    return (double) *d;
}

/** A folder name a kit may have: letters, digits, space, '-', '_', at most 60. */
bool isFolderName (const std::string& s)
{
    return ! s.empty() && s.size() <= 60 && s.front() != ' ' && s.back() != ' '
        && std::all_of (s.begin(), s.end(),
                        [] (char c) { return std::isalnum ((unsigned char) c) || c == ' ' || c == '-' || c == '_'; });
}

std::string stemOf (const std::string& file)
{
    const auto slash = file.find_last_of ("/\\");
    auto name = slash == std::string::npos ? file : file.substr (slash + 1);
    const auto dot = name.find_last_of ('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr (0, dot);
}

float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
} // namespace

KitRecipe readKitRecipe (const std::string& xml)
{
    KitRecipe r;
    const auto tree = dp::parseXml (xml);
    if (! tree || tree->type != "KitRecipe")
    {
        r.error = "not a <KitRecipe> XML file";
        return r;
    }
    r.name = tree->get ("name").value_or ("");
    r.folder = tree->get ("folder").value_or ("");
    r.author = tree->get ("author").value_or ("");
    r.licence = tree->get ("licence").value_or ("");
    r.source = tree->get ("source").value_or ("");
    r.percussion = tree->get ("nature").value_or ("drums") == "percussion";
    if (r.name.empty() || r.name.size() > 80)
    {
        r.error = "the kit needs a name (1 to 80 characters)";
        return r;
    }
    if (! isFolderName (r.folder))
    {
        r.error = "folder must be a plain name (letters, digits, space, - and _)";
        return r;
    }
    std::set<std::string> outputs; // two recordings must not land on the same file
    for (const auto& s : tree->children)
    {
        if (s.type != "Sound") continue;
        RecipeSound sound;
        const auto key = number (s, "key", 0, 127);
        if (! key || std::isnan (*key) || *key != std::floor (*key))
        {
            r.error = "a Sound's key is not 0 to 127";
            return r;
        }
        sound.key = (int) *key;
        const std::string at = " (key " + std::to_string (sound.key) + ")";
        if (const auto p = s.get ("piece"))
        {
            sound.piece = dp::pieceFromString (*p);
            if (! sound.piece)
            {
                r.error = "unknown piece " + *p + at;
                return r;
            }
        }
        sound.label = s.get ("label").value_or ("");
        if (sound.label.size() > 40)
        {
            r.error = "a label is over 40 characters" + at;
            return r;
        }
        const auto bad = [&] (const char* what) {
            r.error = std::string (what) + at;
            return r;
        };
        if (const auto v = number (s, "rmsDb", -80, 0))
        {
            if (std::isnan (*v)) return bad ("rmsDb is not -80 to 0");
            sound.rmsDb = (float) *v;
        }
        if (const auto v = number (s, "veltrack", 0, 100))
        {
            if (std::isnan (*v)) return bad ("veltrack is not 0 to 100");
            sound.veltrack = (float) *v;
        }
        for (const auto& [name, slot] : { std::pair{ "group", &sound.group }, std::pair{ "offBy", &sound.offBy } })
            if (const auto v = number (s, name, 0, 1e9))
            {
                if (std::isnan (*v) || *v != std::floor (*v)) return bad ("group and offBy are whole numbers");
                *slot = (std::int64_t) *v;
            }
        if (const auto v = number (s, "offMs", 1, 500))
        {
            if (std::isnan (*v)) return bad ("offMs is not 1 to 500");
            sound.offMs = (float) *v;
        }
        // Samples straight under the Sound are its one layer; else its Layers, rising.
        const auto readSamples = [&] (const dp::Tree& holder, RecipeLayer& layer) -> bool {
            for (const auto& c : holder.children)
            {
                if (c.type != "Sample") continue;
                RecipeSample sample;
                sample.file = c.get ("file").value_or ("");
                if (sample.file.empty()) return false;
                if (const auto g = number (c, "gainDb", -60, 24))
                {
                    if (std::isnan (*g)) return false;
                    sample.gainDb = (float) *g;
                }
                if (! outputs.insert (recipeSamplePath (sample.file)).second)
                {
                    r.error = "two recordings named " + stemOf (sample.file) + at;
                    return false;
                }
                layer.samples.push_back (sample);
            }
            return true;
        };
        RecipeLayer direct;
        if (! readSamples (s, direct))
        {
            if (r.error.empty()) r.error = "a Sample needs a file, its gainDb -60 to 24" + at;
            return r;
        }
        if (! direct.samples.empty()) sound.layers.push_back (direct);
        for (const auto& l : s.children)
        {
            if (l.type != "Layer") continue;
            RecipeLayer layer;
            if (const auto h = number (l, "hivel", 1, 127))
            {
                if (std::isnan (*h)) return bad ("a Layer's hivel is not 1 to 127");
                layer.hiVel = (int) *h;
            }
            if (! readSamples (l, layer))
            {
                if (r.error.empty()) r.error = "a Sample needs a file, its gainDb -60 to 24" + at;
                return r;
            }
            if (! sound.layers.empty() && layer.hiVel <= sound.layers.back().hiVel)
                return bad ("the layers' hivel must rise");
            sound.layers.push_back (layer);
        }
        if (sound.layers.empty() || std::any_of (sound.layers.begin(), sound.layers.end(), [] (const RecipeLayer& l) {
                return l.samples.empty();
            }))
            return bad ("a Sound has no sample");
        sound.layers.back().hiVel = 127; // the loudest layer takes every velocity above the others
        r.sounds.push_back (std::move (sound));
    }
    if (r.sounds.empty()) r.error = "the recipe has no sound";
    return r;
}

PreparedHit prepareHit (const std::vector<float>& samples, int channels, std::uint32_t rate, const PrepareOptions& o)
{
    PreparedHit out;
    const auto ch = (std::size_t) std::max (1, channels);
    const std::size_t frames = samples.size() / ch;
    const auto level = [&] (std::size_t f) {
        float m = 0.0f;
        for (std::size_t c = 0; c < ch; ++c) m = std::max (m, std::abs (samples[f * ch + c]));
        return m;
    };
    float peak = 0.0f;
    for (std::size_t f = 0; f < frames; ++f) peak = std::max (peak, level (f));
    if (peak <= 0.0f || rate == 0) return out;

    // Where the hit is: from the first frame over the lead threshold to the last over the tail one.
    const float leadAt = peak * dbToGain (o.leadSilenceDb), tailAt = peak * dbToGain (o.tailDb);
    std::size_t onset = 0, last = frames - 1;
    while (onset < frames && level (onset) < leadAt) ++onset;
    while (last > onset && level (last) < tailAt) --last;
    const auto preRoll = (std::size_t) std::lround (o.preRollMs * 0.001 * rate);
    const std::size_t from = onset > preRoll ? onset - preRoll : 0;
    out.trimmedFrames = from;
    out.faded = level (frames - 1) > peak * dbToGain (-60.0f); // it ended loud: the fade is needed
    out.samples.assign (samples.begin() + (std::ptrdiff_t) (from * ch),
                        samples.begin() + (std::ptrdiff_t) ((last + 1) * ch));
    const std::size_t n = out.samples.size() / ch;

    // The end fades out (a cosine half over fadeMs), so it never clicks.
    const auto fade = std::min (n, (std::size_t) std::max<long> (1, std::lround (o.fadeMs * 0.001 * rate)));
    for (std::size_t i = 0; i < fade; ++i)
    {
        const float g = 0.5f + 0.5f * std::cos (3.14159265f * (float) (i + 1) / (float) fade);
        for (std::size_t c = 0; c < ch; ++c) out.samples[(n - fade + i) * ch + c] *= g;
    }

    // The level: the hit's first 50 ms at rmsDb, then gainDb; the peak never over the ceiling.
    float gainDb = o.gainDb;
    if (o.rmsDb)
    {
        const std::size_t start = onset - from, len = std::min (n - start, (std::size_t) (0.05 * rate));
        double sum = 0.0;
        for (std::size_t f = start; f < start + len; ++f)
            for (std::size_t c = 0; c < ch; ++c) sum += (double) out.samples[f * ch + c] * out.samples[f * ch + c];
        const double rms = std::sqrt (sum / (double) std::max<std::size_t> (1, len * ch));
        if (rms > 0.0) gainDb += *o.rmsDb - (float) (20.0 * std::log10 (rms));
    }
    const float ceiling = dbToGain (o.ceilingDb);
    if (peak * dbToGain (gainDb) > ceiling)
    {
        gainDb = 20.0f * std::log10 (ceiling / peak);
        out.capped = true;
    }
    const float g = dbToGain (gainDb);
    for (auto& v : out.samples) v *= g;
    out.gainDb = gainDb;
    return out;
}

std::string recipeSamplePath (const std::string& file) { return "Samples/" + stemOf (file) + ".flac"; }

std::string recipeSfzPath (const KitRecipe& r) { return r.folder + "/" + r.folder + ".sfz"; }

std::string recipeSfz (const KitRecipe& r)
{
    std::ostringstream s;
    s.imbue (std::locale::classic());
    s << "// " << r.name << " -- built by dp_kit_build from its recipe (DrumPersona, tools/).\n"
      << "// Licence: " << r.licence << ". Recordings: " << r.author << ", " << r.source << "\n\n"
      << "<global> loop_mode=one_shot\n";
    for (const auto& sound : r.sounds)
    {
        s << "\n// " << (sound.label.empty() ? std::string ("key ") + std::to_string (sound.key) : sound.label) << "\n";
        int lo = 1;
        for (const auto& layer : sound.layers)
        {
            s << "<group> key=" << sound.key << " lovel=" << lo << " hivel=" << layer.hiVel
              << " amp_veltrack=" << num (sound.veltrack);
            if (layer.samples.size() > 1) s << " seq_length=" << layer.samples.size();
            if (sound.group != 0) s << " group=" << sound.group;
            if (sound.offBy != 0)
                s << " off_by=" << sound.offBy << " off_mode=time off_time=" << num (sound.offMs / 1000.0);
            s << "\n";
            for (std::size_t i = 0; i < layer.samples.size(); ++i)
            {
                s << "<region>";
                if (layer.samples.size() > 1) s << " seq_position=" << i + 1;
                s << " sample=" << recipeSamplePath (layer.samples[i].file) << "\n";
            }
            lo = layer.hiVel + 1;
        }
    }
    return s.str();
}

std::string recipeDspreset (const KitRecipe& r)
{
    // shortcut: Decent Sampler's ampVelTrack is linear in velocity, SFZ's amp_veltrack follows its
    // square; the same number is written, so soft hits sound a little louder there.
    dp::Tree root;
    root.type = "DecentSampler";
    root.props["minVersion"] = "1.0.0";
    dp::Tree groups;
    groups.type = "groups";
    for (const auto& sound : r.sounds)
    {
        int lo = 1;
        for (const auto& layer : sound.layers)
        {
            dp::Tree g;
            g.type = "group";
            g.props["name"] = sound.label.empty() ? "key " + std::to_string (sound.key) : sound.label;
            g.props["ampEnvEnabled"] = "false"; // a drum hit plays to its end
            g.props["ampVelTrack"] = num (sound.veltrack / 100.0);
            g.props["seqMode"] = layer.samples.size() > 1 ? "round_robin" : "always";
            if (layer.samples.size() > 1) g.props["seqLength"] = std::to_string (layer.samples.size());
            if (sound.group != 0) g.props["tags"] = "g" + std::to_string (sound.group);
            if (sound.offBy != 0)
            {
                g.props["silencedByTags"] = "g" + std::to_string (sound.offBy);
                g.props["silencingDecay"] = num (sound.offMs / 1000.0);
            }
            for (std::size_t i = 0; i < layer.samples.size(); ++i)
            {
                dp::Tree smp;
                smp.type = "sample";
                smp.props["path"] = recipeSamplePath (layer.samples[i].file);
                for (const char* k : { "rootNote", "loNote", "hiNote" }) smp.props[k] = std::to_string (sound.key);
                smp.props["loVel"] = std::to_string (lo);
                smp.props["hiVel"] = std::to_string (layer.hiVel);
                smp.props["seqPosition"] = std::to_string (i + 1);
                g.children.push_back (std::move (smp));
            }
            groups.children.push_back (std::move (g));
            lo = layer.hiVel + 1;
        }
    }
    root.children.push_back (std::move (groups));
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" + dp::toXml (root);
}

std::string recipeCatalogKit (const KitRecipe& r, const std::string& id, std::uint64_t size, const std::string& sha256,
                              const std::string& url)
{
    dp::Tree k;
    k.type = "Kit";
    k.props = { { "id", id },
                { "name", r.name },
                { "nature", r.percussion ? "percussion" : "drums" },
                { "size", std::to_string (size) },
                { "sha256", sha256 },
                { "url", url },
                { "format", "sfz" },
                { "sfz", recipeSfzPath (r) } };
    // The pieces it plays, in DrumPersona's piece order (the drummers' suggestions weigh them).
    std::string pieces;
    for (int i = 0; i < dp::kNumPieces; ++i)
        if (std::any_of (r.sounds.begin(), r.sounds.end(),
                         [i] (const RecipeSound& s) { return s.piece && (int) *s.piece == i; }))
            pieces += (pieces.empty() ? "" : " ") + std::string (dp::toString ((dp::Piece) i));
    k.props["pieces"] = pieces;
    // A Key for each piece not on its General MIDI key (a slot is on none): it plays this sound.
    for (const auto& sound : r.sounds)
    {
        if (! sound.piece || (! dp::isSlotPiece (*sound.piece) && dp::gmNote (*sound.piece) == sound.key)) continue;
        dp::Tree key;
        key.type = "Key";
        key.props = { { "piece", std::string (dp::toString (*sound.piece)) }, { "key", std::to_string (sound.key) } };
        if (! sound.label.empty()) key.props["label"] = sound.label;
        k.children.push_back (std::move (key));
    }
    return dp::toXml (k);
}

} // namespace dp::synth
