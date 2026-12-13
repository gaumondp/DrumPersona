// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// dp_kit_build -- build an SFZ kit for drumpersona-kits from a recipe, headless.
//
// A recipe (dp_synth/kit_recipe.hpp) names the recordings and how they play. For each recording
// the tool cuts the silence before the hit and after it, fades its end so it never clicks, sets
// its level, and writes it as FLAC (24 bits, its own rate and channels). Then it writes the kit as
// SFZ and as a Decent Sampler preset, with a README of its origin and licence, zips the folder,
// and prints the archive's size, SHA-256 and the catalogue <Kit> that installs it. Last, it loads
// the kit the way DrumPersona does (the same reader, the same hits) and says what each key plays;
// anything DrumPersona would not play fails the build.
//
// Usage: dp_kit_build <recipe.xml> --out <folder> [--id <8 chars>] [--release <tag>]
//   --id       the kit's catalogue id (kept for every new version); a fresh one when absent
//   --release  the drumpersona-kits release the archive goes in (default <folder>-1.0, lowercase)
//
// A kit published as SFZ needs no recipe: --pack zips its folder unchanged, checks it the same way
// and writes its catalogue entry, the pieces on the keys a gm-keys.json gives:
//   dp_kit_build --pack <folder> --sfz <its .sfz, in the folder> --name <kit name> --out <folder>
//                [--keys gm-keys.json] [--labels labels.json] [--nature drums|percussion] [--id ..] [--release ..]
//                [--archive <the author's .zip of that folder>]  (kept unchanged; checked as the Kit Library unpacks it)
//                [--trim <folder>]  (packs a copy there instead: each sample's silence before the hit
//                                    cut, its end faded, its level kept; the .sfz files keep every
//                                    byte but their sample= values)
//   gm-keys.json: { "keys": { "<the kit's key>": <the General MIDI key of the piece it plays> } }
//                 (a list for a sound two pieces share; 0 or [] for a sound no piece plays)
//   labels.json:  { "<General MIDI key>": "<the pad's name>" }
// See tools/README.md ("dp_kit_build").

#include "SampleFiles.h"
#include "dp_model/drummer_edit.hpp"
#include "dp_model/tree.hpp"
#include "dp_synth/kit_recipe.hpp"
#include "dp_synth/sfz.hpp"
#include "dp_synth/sfz_kit.hpp"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace
{
/**
 * Print usage to stderr.
 * @return the usage exit code.
 */
int usage()
{
    std::cerr << "usage: dp_kit_build <recipe.xml> --out <folder> [--id <8 chars>] [--release <tag>]\n"
                 "       dp_kit_build --pack <folder> --sfz <file.sfz> --name <kit name> --out <folder> [...]\n"
                 "       (see tools/README.md, \"dp_kit_build\")\n";
    return 2;
}

/**
 * Write interleaved samples as a 24-bit FLAC file.
 * @param file where.
 * @param samples interleaved -1..1.
 * @param channels the channel count.
 * @param rate Hz.
 * @return true when written.
 */
bool writeFlac (const juce::File& file, const std::vector<float>& samples, int channels, double rate)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    juce::FlacAudioFormat flac;
    auto writer = flac.createWriterFor (
        stream,
        juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24));
    if (writer == nullptr) return false;
    const int frames = (int) (samples.size() / (std::size_t) channels);
    juce::AudioBuffer<float> buffer (channels, frames);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < frames; ++i)
            buffer.setSample (c, i, samples[(std::size_t) i * (std::size_t) channels + (std::size_t) c]);
    return writer->writeFromAudioSampleBuffer (buffer, 0, frames);
}

/**
 * The DrumPersona piece a General MIDI key plays (a percussion slot: its default key).
 * @param key 0..127.
 * @return the piece, or nothing.
 */
std::optional<dp::Piece> pieceOnKey (int key)
{
    for (int i = 0; i < dp::kNumPieces; ++i)
        if ((int) dp::gmNote ((dp::Piece) i) == key) return (dp::Piece) i;
    return std::nullopt;
}

/**
 * The release asset name of a kit's archive: letters, digits, '.', '-' and '_' only. GitHub renames
 * the others when a file is uploaded (a space becomes a dot), so the index's url would not find it.
 * The folder inside the archive keeps its own name.
 * @param folderName the kit's folder.
 * @return "<the name, other characters as '-'>.zip".
 */
juce::String assetName (const juce::String& folderName)
{
    juce::String out;
    for (const auto c : folderName)
        out << (juce::CharacterFunctions::isLetterOrDigit (c) || c == '.' || c == '-' || c == '_'
                    ? juce::String::charToString (c)
                    : juce::String ("-"));
    return out + ".zip";
}

/**
 * Zip a folder: every file under it, stored under "<its name>/...".
 * @param folder the folder.
 * @param zip the archive to write.
 * @return true when written.
 */
bool zipFolder (const juce::File& folder, const juce::File& zip)
{
    // The same files always give the same archive (and SHA-256): sorted by path, every entry dated
    // 2000-01-01, whatever order the disk lists them in and whenever they were unpacked.
    juce::StringArray paths;
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, true))
        paths.add (f.getRelativePathFrom (folder.getParentDirectory()).replaceCharacter ('\\', '/'));
    paths.sort (false);
    juce::ZipFile::Builder b;
    const juce::Time fixed (2000, 0, 1, 0, 0, 0, 0, false);
    for (const auto& p : paths)
    {
        auto in = std::make_unique<juce::FileInputStream> (folder.getParentDirectory().getChildFile (p));
        if (! in->openedOk()) return false;
        b.addEntry (std::move (in), 9, p, fixed);
    }
    zip.deleteFile();
    juce::FileOutputStream os (zip);
    return os.openedOk() && b.writeToStream (os, nullptr);
}

/**
 * --trim: a copy of an SFZ kit whose samples start on their hit and never click, nothing else
 * changed. Each sample its .sfz files name loses the silence before the hit (1 ms kept) and after
 * it, and its end fades over 5 ms, at its own level, channels and rate, as 24-bit FLAC (lossless).
 * The .sfz files keep every byte but their sample= values; other files are copied.
 * @param from the author's kit folder.
 * @param to the copy to write (replaced).
 * @return true when written.
 */
bool trimKit (const juce::File& from, const juce::File& to)
{
    to.deleteRecursively();
    if (! to.createDirectory())
    {
        std::cerr << "cannot make " << to.getFullPathName() << "\n";
        return false;
    }
    std::map<juce::String, juce::File> samples; // each source sample -> its prepared copy
    for (const auto& f : from.findChildFiles (juce::File::findFiles, true))
    {
        const auto rel = f.getRelativePathFrom (from);
        const auto dest = to.getChildFile (rel);
        dest.getParentDirectory().createDirectory();
        if (dp::plug::isKitAudioFile (f)) continue; // only the samples a .sfz names, prepared below
        if (! f.hasFileExtension ("sfz"))
        {
            if (! f.copyFileTo (dest)) return false;
            continue;
        }
        juce::MemoryBlock bytes; // as bytes: the copy keeps the file's encoding and line endings
        if (! f.loadFileAsData (bytes)) return false;
        const std::string text (static_cast<const char*> (bytes.getData()), bytes.getSize());
        for (const char* unread : { "#include", "#define", "default_path" })
            if (text.find (unread) != std::string::npos)
            {
                std::cerr << rel << ": --trim does not follow " << unread
                          << " (the samples it names would be missed)\n";
                return false;
            }
        bool absolute = false;
        const auto out = dp::synth::sfzWithSamples (text, [&] (const std::string& value) {
            const auto path = dp::synth::sfzRelativePath (value);
            if (! path || value[0] == '*')
            {
                absolute = absolute || ! path;
                return value; // a generated sound (*silence) or a path the reader refuses: as it was
            }
            const auto prepared = dp::synth::sfzPreparedPath (*path);
            samples[f.getParentDirectory().getChildFile (juce::String::fromUTF8 (path->c_str())).getFullPathName()] =
                dest.getParentDirectory().getChildFile (juce::String::fromUTF8 (prepared.c_str()));
            return prepared;
        });
        if (absolute) std::cout << "  " << rel << ": an absolute sample path, left as it is (DrumPersona drops it)\n";
        if (! dest.replaceWithData (out.data(), out.size())) return false;
    }

    std::vector<double> cutMs;
    int faded = 0;
    for (const auto& [src, dest] : samples)
    {
        const auto audio = dp::plug::readAudioFile (src.toStdString());
        if (! audio)
        {
            std::cerr << "cannot read " << src << "\n";
            return false;
        }
        dp::synth::PrepareOptions o;
        o.ceilingDb = 0.0f; // the level as it is: no gain, and nothing over full scale to hold back
        const auto p = dp::synth::prepareHit (audio->samples, audio->channels, audio->sampleRate, o);
        if (p.samples.empty())
        {
            std::cerr << src << " is silent\n";
            return false;
        }
        dest.getParentDirectory().createDirectory();
        if (! writeFlac (dest, p.samples, audio->channels, (double) audio->sampleRate))
        {
            std::cerr << "cannot write " << dest.getFullPathName() << "\n";
            return false;
        }
        cutMs.push_back ((double) p.trimmedFrames * 1000.0 / (double) audio->sampleRate);
        faded += p.faded ? 1 : 0;
    }
    std::sort (cutMs.begin(), cutMs.end());
    std::cout << "Trimmed: " << cutMs.size() << " samples, silence cut before the hit: median "
              << juce::String (cutMs.empty() ? 0.0 : cutMs[cutMs.size() / 2], 1) << " ms, most "
              << juce::String (cutMs.empty() ? 0.0 : cutMs.back(), 1) << " ms; " << faded
              << " ended loud (the fade keeps them from clicking)\n";
    return true;
}

/**
 * --pack: a kit published as SFZ, zipped unchanged, checked, and its catalogue entry written.
 * @param args the options (see the file's comment).
 * @return 0 when packed and checked, 1 when a step fails, 2 on bad usage.
 */
int pack (const std::map<juce::String, juce::String>& args)
{
    const auto opt = [&args] (const char* k) {
        const auto it = args.find (k);
        return it == args.end() ? juce::String() : it->second;
    };
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    auto folder = cwd.getChildFile (opt ("--pack"));
    const auto sfzRel = opt ("--sfz").replaceCharacter ('\\', '/');
    const auto name = opt ("--name");
    if (! folder.isDirectory() || sfzRel.isEmpty() || name.isEmpty() || opt ("--out").isEmpty())
    {
        std::cerr << "--pack needs a folder, --sfz, --name and --out\n";
        return 2;
    }
    if (const auto t = opt ("--trim"); t.isNotEmpty())
    {
        if (opt ("--archive").isNotEmpty())
        {
            std::cerr << "--trim makes new files: it cannot keep the author's archive (--archive)\n";
            return 2;
        }
        const auto trimmed = cwd.getChildFile (t).getChildFile (folder.getFileName());
        if (! trimKit (folder, trimmed)) return 1;
        folder = trimmed; // the kit is now the trimmed copy: checked, zipped and listed as such
    }
    const auto sfzFile = folder.getChildFile (sfzRel);
    // The kit's keys -> the General MIDI keys of the pieces each plays (a number, or a list for a
    // sound two pieces share; 0 or [] for none), and the pads' names. A piece no General MIDI key
    // names alone (Snare2 shares 40 with SnareRimshot) is given by its name: "38": "Snare2".
    std::map<int, std::vector<int>> keys;
    std::map<int, std::vector<dp::Piece>> named;
    std::map<dp::Piece, std::map<int, int>> controllers; // a named piece's controllers ("HalfOpenHat cc64=60")
    std::map<int, juce::String> labels;
    if (const auto k = opt ("--keys"); k.isNotEmpty())
    {
        const auto json = juce::JSON::parse (cwd.getChildFile (k));
        bool bad = false;
        const auto add = [&] (int kitKey, const juce::var& v) {
            if (v.isString())
            {
                // "HalfOpenHat cc64=60": the piece, then the controllers its key plays with.
                auto words = juce::StringArray::fromTokens (v.toString(), " ", "");
                words.removeEmptyStrings();
                const auto p = dp::pieceFromString (words[0].toStdString());
                bool ccOk = true;
                for (int w = 1; w < words.size(); ++w)
                {
                    const auto cc =
                        words[w].fromFirstOccurrenceOf ("cc", false, false).upToFirstOccurrenceOf ("=", false, false);
                    const auto value = words[w].fromFirstOccurrenceOf ("=", false, false);
                    if (! words[w].startsWith ("cc") || ! cc.containsOnly ("0123456789") || cc.isEmpty()
                        || ! value.containsOnly ("0123456789") || value.isEmpty() || cc.getIntValue() > 127
                        || value.getIntValue() > 127)
                        ccOk = false;
                    else if (p)
                        controllers[*p][cc.getIntValue()] = value.getIntValue();
                }
                if (p && ccOk)
                    named[kitKey].push_back (*p);
                else
                {
                    std::cerr << k << ": key " << kitKey << ": no piece named " << v.toString() << "\n";
                    bad = true;
                }
            }
            else if ((int) v != 0)
                keys[kitKey].push_back ((int) v);
        };
        if (auto* o = json["keys"].getDynamicObject())
            for (const auto& p : o->getProperties())
            {
                const int kitKey = p.name.toString().getIntValue();
                keys[kitKey]; // listed: it plays what the map says, nothing else
                if (const auto* list = p.value.getArray())
                    for (const auto& v : *list) add (kitKey, v);
                else
                    add (kitKey, p.value);
            }
        if (bad) return 1;
        if (keys.empty())
        {
            std::cerr << k << ": no \"keys\" map\n";
            return 1;
        }
    }
    const auto playsOwn = [&keys] (int key) {
        const auto it = keys.find (key);
        return it == keys.end() || std::find (it->second.begin(), it->second.end(), key) != it->second.end();
    };
    if (const auto l = opt ("--labels"); l.isNotEmpty())
    {
        const auto json = juce::JSON::parse (cwd.getChildFile (l)); // kept: its object lives in it
        if (auto* o = json.getDynamicObject())
            for (const auto& p : o->getProperties()) labels[p.name.toString().getIntValue()] = p.value.toString();
        if (labels.empty())
        {
            std::cerr << l << ": no label\n";
            return 1;
        }
    }

    dp::synth::setAudioFileReader (&dp::plug::readAudioFile);
    const std::string model = "check/" + name.toStdString();
    if (! dp::synth::loadSfz (model, sfzFile.getFullPathName().toStdString(), folder.getFullPathName().toStdString()))
    {
        std::cerr << "DrumPersona cannot read " << sfzFile.getFullPathName() << "\n";
        return 1;
    }
    const auto* instrument = dp::synth::sfzInstrument (model);
    std::set<int> kitKeys;
    for (const auto& r : instrument->regions)
        if (r.onAttack)
            for (int k = r.loKey; k <= r.hiKey; ++k) kitKeys.insert (k);

    // Each piece's key in the kit: the map's, else its own General MIDI key; none when that key
    // plays another piece of this kit (the map moved it away).
    dp::Tree entry;
    entry.type = "Kit";
    std::map<dp::Piece, int> keyOf;
    for (const auto& [kitKey, pieces] : named)
        for (const auto p : pieces) keyOf[p] = kitKey;
    for (const auto& [kitKey, targets] : keys)
    {
        if (targets.empty() && ! named.count (kitKey))
            std::cout << "  key " << kitKey << ": no DrumPersona piece, not played\n";
        for (const int gm : targets)
            if (const auto p = pieceOnKey (gm))
                keyOf[*p] = kitKey;
            else
                std::cout << "  key " << kitKey << " (General MIDI " << gm << "): no DrumPersona piece, not played\n";
    }
    std::cout << "As DrumPersona plays it:\n";
    const auto started = juce::Time::getMillisecondCounterHiRes();
    std::size_t clipBytes = 0;
    std::set<int> playedKeys;
    juce::String played; // the pieces that sound, for the catalogue's pieces=""
    for (int i = 0; i < dp::kNumPieces; ++i)
    {
        const auto p = (dp::Piece) i;
        const int own = (int) dp::gmNote (p);
        int key = own;
        bool none = false;
        if (const auto it = keyOf.find (p); it != keyOf.end())
            key = it->second;
        else if (dp::hasOwnGmKey (p) && ! playsOwn (own))
            none = true; // its key plays another piece here
        if (none || (! dp::hasOwnGmKey (p) && ! keyOf.count (p)) || ! kitKeys.count (key))
        {
            if (none)
            {
                dp::Tree k;
                k.type = "Key";
                k.props = { { "piece", std::string (dp::toString (p)) }, { "none", "true" } };
                entry.children.push_back (std::move (k));
            }
            continue;
        }
        const auto cc = controllers.count (p) ? controllers[p] : std::map<int, int>{};
        const auto* hit = dp::synth::sfzHit (model, key, cc);
        if (hit == nullptr) continue; // no sound on that key: the drummer's stand-in plays
        playedKeys.insert (key);
        played << (played.isEmpty() ? "" : " ") << dp::toString (p).data();
        for (const auto& l : hit->layers)
            for (const auto& c : l.clips) clipBytes += c.pcm.size() * sizeof (std::int16_t);
        std::cout << "  " << dp::toString (p) << " on key " << key << ": " << hit->layers.size() << " layer(s)";
        for (const auto& l : hit->layers) std::cout << ", " << l.clips.size() << " clip(s) to velocity " << l.hiVel;
        std::cout << "\n";
        if (key != own || ! dp::hasOwnGmKey (p) || ! cc.empty())
        {
            dp::Tree k;
            k.type = "Key";
            k.props = { { "piece", std::string (dp::toString (p)) }, { "key", std::to_string (key) } };
            for (const auto& [n, v] : cc) k.props["cc" + std::to_string (n)] = std::to_string (v);
            if (const auto l = labels.find (own); l != labels.end()) k.props["label"] = l->second.toStdString();
            entry.children.push_back (std::move (k));
        }
    }
    // The kit's keys no piece plays: what a README must list as not played.
    juce::StringArray silent;
    for (const int k : kitKeys)
        if (! playedKeys.count (k)) silent.add (juce::String (k));
    std::cout << "  keys no piece plays: " << (silent.isEmpty() ? juce::String ("none") : silent.joinIntoString (", "))
              << "\n";
    for (const auto& problem : dp::synth::sfzProblems (model)) std::cout << "  not played: " << problem << "\n";
    std::cout << "  (its hits made in "
              << juce::String ((juce::Time::getMillisecondCounterHiRes() - started) / 1000.0, 1) << " s, "
              << (clipBytes >> 20) << " MB in memory, as when the kit is chosen in DrumPersona)\n";

    // The author's own archive, unchanged, when it holds the folder as it is; else the folder, zipped.
    const auto outDir = cwd.getChildFile (opt ("--out"));
    outDir.createDirectory();
    auto zip = outDir.getChildFile (assetName (folder.getFileName()));
    if (const auto a = opt ("--archive"); a.isNotEmpty())
    {
        zip = cwd.getChildFile (a);
        juce::ZipFile archive (zip);
        const auto top = folder.getFileName() + "/";
        for (int i = 0; i < archive.getNumEntries(); ++i)
            if (! archive.getEntry (i)->filename.replaceCharacter ('\\', '/').startsWith (top))
            {
                std::cerr << zip.getFileName() << ": " << archive.getEntry (i)->filename << " is not under " << top
                          << "\n";
                return 1;
            }
        const auto unpacked = outDir.getChildFile ("unpacked-check");
        unpacked.deleteRecursively();
        const auto refused = dp::plug::extractKitArchive (zip, unpacked); // as the Kit Library will
        unpacked.deleteRecursively();
        if (refused.isNotEmpty())
        {
            std::cerr << zip.getFileName() << ": " << refused << "\n";
            return 1;
        }
    }
    else if (! zipFolder (folder, zip))
    {
        std::cerr << "cannot write " << zip.getFullPathName() << "\n";
        return 1;
    }
    auto id = opt ("--id");
    if (id.isEmpty()) id = juce::String (dp::shortUuid());
    auto release = opt ("--release");
    if (release.isEmpty()) release = folder.getFileName().toLowerCase();
    const auto sha = juce::SHA256 (zip).toHexString();
    entry.props = { { "id", id.toStdString() },
                    { "name", name.toStdString() },
                    { "nature", opt ("--nature").isEmpty() ? "drums" : opt ("--nature").toStdString() },
                    { "size", std::to_string (zip.getSize()) },
                    { "sha256", sha.toStdString() },
                    { "url",
                      ("https://github.com/gaumondp/drumpersona-kits/releases/download/" + release + "/"
                       + juce::URL::addEscapeChars (zip.getFileName(), false))
                          .toStdString() },
                    { "format", "sfz" },
                    { "sfz", (folder.getFileName() + "/" + sfzRel).toStdString() },
                    { "pieces", played.toStdString() } };
    std::cout << "\nArchive: " << zip.getFullPathName() << " (" << zip.getSize() << " bytes)\nSHA-256: " << sha
              << "\n\nCatalogue entry:\n"
              << dp::toXml (entry) << "\n";
    return 0;
}

/** The README beside the kit: what it is, where it comes from, under which licence. */
juce::String readmeOf (const dp::synth::KitRecipe& r)
{
    juce::String s;
    s << r.name << "\n"
      << juce::String::repeatedString ("=", (int) r.name.size()) << "\n\n"
      << "A sampled kit for DrumPersona, also playable in any SFZ player (" << r.folder << ".sfz) and in\n"
      << "Decent Sampler (" << r.folder << ".dspreset).\n\n"
      << "Recordings: " << r.author << "\n"
      << "Source: " << r.source << "\n"
      << "Licence: " << r.licence << "\n\n"
      << "Built with dp_kit_build (DrumPersona, tools/README.md): each recording's silence before and\n"
      << "after the hit is cut, its end faded, its level set; the sounds are the recordings' own.\n";
    return s;
}
} // namespace

/**
 * Build the kit (see the file's comment).
 * @param argc argument count.
 * @param argv arguments (see usage).
 * @return 0 when built and checked, 1 when a step fails, 2 on bad usage.
 */
int main (int argc, char* argv[])
{
    const juce::ScopedJuceInitialiser_GUI juceInit; // the audio formats need JUCE's message manager
    for (int i = 1; i < argc; ++i)
        if (juce::String (argv[i]) == "--pack")
        {
            std::map<juce::String, juce::String> args;
            for (int j = 1; j + 1 < argc; j += 2)
            {
                const juce::String k (argv[j]);
                if (! k.startsWith ("--")) return usage();
                args[k] = argv[j + 1];
            }
            return pack (args);
        }
    juce::String recipePath, out, id, release;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--out" && i + 1 < argc)
            out = argv[++i];
        else if (a == "--id" && i + 1 < argc)
            id = argv[++i];
        else if (a == "--release" && i + 1 < argc)
            release = argv[++i];
        else if (recipePath.isEmpty() && ! a.startsWith ("--"))
            recipePath = a;
        else
            return usage();
    }
    if (recipePath.isEmpty() || out.isEmpty()) return usage();
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto recipeFile = cwd.getChildFile (recipePath);
    const auto recipe = dp::synth::readKitRecipe (recipeFile.loadFileAsString().toStdString());
    if (! recipe.error.empty())
    {
        std::cerr << recipeFile.getFullPathName() << ": " << recipe.error << "\n";
        return 1;
    }
    const auto outDir = cwd.getChildFile (out);
    const auto kitDir = outDir.getChildFile (juce::String (recipe.folder));
    kitDir.deleteRecursively();
    if (! kitDir.getChildFile ("Samples").createDirectory())
    {
        std::cerr << "cannot make " << kitDir.getFullPathName() << "\n";
        return 1;
    }

    // Each recording, prepared and written.
    std::cout << "Recordings:\n";
    for (const auto& sound : recipe.sounds)
        for (const auto& layer : sound.layers)
            for (const auto& sample : layer.samples)
            {
                const auto src = recipeFile.getParentDirectory().getChildFile (juce::String (sample.file));
                const auto audio = dp::plug::readAudioFile (src.getFullPathName().toStdString());
                if (! audio)
                {
                    std::cerr << "cannot read " << src.getFullPathName() << "\n";
                    return 1;
                }
                dp::synth::PrepareOptions o;
                o.rmsDb = sound.rmsDb;
                o.gainDb = sample.gainDb;
                const auto p = dp::synth::prepareHit (audio->samples, audio->channels, audio->sampleRate, o);
                if (p.samples.empty())
                {
                    std::cerr << src.getFileName() << " is silent\n";
                    return 1;
                }
                const auto dest = kitDir.getChildFile (juce::String (dp::synth::recipeSamplePath (sample.file)));
                if (! writeFlac (dest, p.samples, audio->channels, (double) audio->sampleRate))
                {
                    std::cerr << "cannot write " << dest.getFullPathName() << "\n";
                    return 1;
                }
                const double ms = 1000.0 / (double) audio->sampleRate;
                std::cout << "  key " << sound.key << "  " << dest.getFileName() << ": "
                          << juce::String ((double) p.samples.size() / (double) audio->channels * ms, 0) << " ms, "
                          << juce::String ((double) p.trimmedFrames * ms, 1) << " ms cut before, gain "
                          << juce::String (p.gainDb, 1) << " dB" << (p.faded ? ", end faded (it was cut loud)" : "")
                          << (p.capped ? ", held at -1 dBFS" : "") << "\n";
            }

    // The kit's files, then the archive.
    const auto sfzFile = kitDir.getChildFile (juce::String (recipe.folder) + ".sfz");
    if (! sfzFile.replaceWithText (juce::String::fromUTF8 (dp::synth::recipeSfz (recipe).c_str()))
        || ! kitDir.getChildFile (juce::String (recipe.folder) + ".dspreset")
                 .replaceWithText (juce::String::fromUTF8 (dp::synth::recipeDspreset (recipe).c_str()))
        || ! kitDir.getChildFile ("README.txt").replaceWithText (readmeOf (recipe)))
    {
        std::cerr << "cannot write the kit's files\n";
        return 1;
    }
    const auto zip = outDir.getChildFile (assetName (juce::String (recipe.folder)));
    if (! zipFolder (kitDir, zip))
    {
        std::cerr << "cannot write " << zip.getFullPathName() << "\n";
        return 1;
    }

    // As DrumPersona loads it: the same reader, the same hits. Anything not played fails.
    dp::synth::setAudioFileReader (&dp::plug::readAudioFile);
    const std::string model = "check/" + recipe.folder;
    if (! dp::synth::loadSfz (model, sfzFile.getFullPathName().toStdString(), kitDir.getFullPathName().toStdString()))
    {
        std::cerr << "DrumPersona cannot read the kit it built\n";
        return 1;
    }
    std::cout << "As DrumPersona plays it:\n";
    bool ok = true;
    for (const auto& sound : recipe.sounds)
    {
        const auto* hit = dp::synth::sfzHit (model, sound.key);
        if (hit == nullptr)
        {
            std::cerr << "  key " << sound.key << " plays nothing\n";
            ok = false;
            continue;
        }
        std::cout << "  key " << sound.key << " (" << sound.label << "): " << hit->layers.size() << " layer(s)";
        for (const auto& l : hit->layers) std::cout << ", " << l.clips.size() << " clip(s) to velocity " << l.hiVel;
        std::cout << "\n";
    }
    for (const auto& problem : dp::synth::sfzProblems (model))
    {
        std::cerr << "  not played: " << problem << "\n";
        ok = false;
    }
    if (! ok) return 1;

    // The catalogue entry.
    if (id.isEmpty()) id = juce::String (dp::shortUuid());
    if (release.isEmpty()) release = juce::String (recipe.folder).toLowerCase().replaceCharacter (' ', '-') + "-1.0";
    const auto url = "https://github.com/gaumondp/drumpersona-kits/releases/download/" + release + "/"
        + juce::URL::addEscapeChars (zip.getFileName(), false);
    const auto sha = juce::SHA256 (zip).toHexString();
    std::cout << "\nArchive: " << zip.getFullPathName() << " (" << zip.getSize() << " bytes)\nSHA-256: " << sha
              << "\n\nCatalogue entry (drumpersona-kits-index.xml, in the collection of its licence):\n"
              << dp::synth::recipeCatalogKit (recipe, id.toStdString(), (std::uint64_t) zip.getSize(),
                                              sha.toStdString(), url.toStdString())
              << "\n";
    return 0;
}
