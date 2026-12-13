// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// dp_synth_measure: the numbers of every shipped sound, kit by kit and pad by pad, and the
// fingerprint file the shipped-sound test holds them to.
//
//   dp_synth_measure <assets-xml>                       a table, one line per pad of every kit
//   dp_synth_measure <DrumPersona user folder>          the same for the kits installed there (their
//                                                       SFZ kits read from samplekits/)
//   dp_synth_measure <assets-xml> --write <file>        write the fingerprint file
//
// Rewrite the file only for a change that is meant, then review its diff: each line that
// moved is a sound that sounds different now.

#include "dp_model/io.hpp"
#include "dp_model/patch.hpp"
#include "dp_synth/sfz_kit.hpp"
#include "dp_synth/sound_measure.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace
{
std::string slurp (const std::filesystem::path& p)
{
    std::ifstream f (p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
} // namespace

int main (int argc, char** argv)
{
    if (argc != 2 && ! (argc == 4 && std::strcmp (argv[2], "--write") == 0))
    {
        std::fprintf (stderr, "usage: dp_synth_measure <assets-xml> [--write <fingerprint-file>]\n");
        return 2;
    }
    const std::filesystem::path assets (argv[1]);
    std::map<std::string, dp::PatchDef> patches;
    for (const auto& e : std::filesystem::directory_iterator (assets / "patches"))
    {
        auto r = dp::loadPatchXml (slurp (e.path()));
        if (auto* p = std::get_if<dp::PatchDef> (&r)) patches[p->id] = *p;
    }
    // An installed SFZ kit's sound: its kit, read once (as the plug-in does), from samplekits/.
    for (const auto& [id, patch] : patches)
        if (patch.engine == dp::EngineKind::Sfz)
        {
            const auto folder = patch.model.substr (0, patch.model.find ('/'));
            if (! dp::synth::loadSfz (patch.model, (assets / "samplekits" / patch.model).string(),
                                      (assets / "samplekits" / folder).string()))
                std::fprintf (stderr, "%s: its SFZ kit %s could not be read\n", id.c_str(), patch.model.c_str());
        }

    if (argc == 4)
    {
        std::vector<dp::synth::Fingerprint> prints;
        for (const auto& [id, patch] : patches)
            if (const auto params = dp::synth::voiceParamsFromPatch (patch))
                prints.push_back ({ id, patch.displayName,
                                    dp::synth::measure (dp::synth::renderHit (*params, 1.0f, 48000.0f), 48000.0f) });
        std::sort (prints.begin(), prints.end(), [] (const auto& a, const auto& b) { return a.name < b.name; });
        std::ofstream (argv[3]) << dp::synth::fingerprintsToText (prints);
        std::printf ("%zu fingerprints written to %s\n", prints.size(), argv[3]);
        return 0;
    }

    std::printf ("%-10s %-14s %-18s %6s %6s %6s %7s %5s %5s %5s %5s %7s %7s %3s\n", "kit", "pad", "sound", "peak",
                 "len", "att", "centr", "low", "body", "high", "flat", "pitch", "early", "brs");
    std::vector<std::filesystem::path> kits;
    for (const auto& e : std::filesystem::directory_iterator (assets / "kits")) kits.push_back (e.path());
    std::sort (kits.begin(), kits.end());
    for (const auto& path : kits)
    {
        auto r = dp::loadKitXml (slurp (path));
        auto* kit = std::get_if<dp::KitDef> (&r);
        if (kit == nullptr) continue;
        for (const auto& pad : kit->pieces)
        {
            const auto it = patches.find (pad.voicePatch);
            if (it == patches.end()) continue;
            const auto params = dp::synth::voiceParamsFromPatch (it->second);
            if (! params) continue;
            const auto m = dp::synth::measure (dp::synth::renderHit (*params, 1.0f, 48000.0f), 48000.0f);
            std::printf ("%-10s %-14s %-18s %6.3f %6.3f %6.4f %7.0f %5.2f %5.2f %5.2f %5.2f %7.1f %7.1f %3d\n",
                         path.stem().string().c_str(), std::string (dp::toString (pad.piece)).c_str(),
                         it->second.displayName.c_str(), (double) m.peak, (double) m.length, (double) m.attack,
                         (double) m.centroid, (double) m.lowShare, (double) m.bodyShare, (double) m.highShare,
                         (double) m.flatness, (double) m.pitch, (double) m.earlyPitch, m.bursts);
        }
    }
    return 0;
}
