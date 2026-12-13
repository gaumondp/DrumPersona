// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// dp_style_from_midi -- build one style from several drum .mid files of one groove family,
// headless. Each file goes through EXACTLY the plugin's "Import from MIDI..." path
// (DrumPersonaProcessor::importMidiStyle: juce::MidiFile parse, then the engine's styleFromMidi,
// which folds its bars into per-step hit fractions); the files' styles are then merged: a piece's
// weight on a step is the mean over the files (0 where a file does not play it), so the groove
// common to the family stands out and no single song is copied. The meter is the first file's;
// a file in another meter is refused. The rest (velocities, variants, fills, reach, family,
// suggested drummers) is then authored by hand -- see docs/DEVELOPER_GUIDE.md.
//
// Usage: dp_style_from_midi --name <displayName> [--family <family>] [--out file.xml] <file.mid>...

#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "dp_model/drummer_edit.hpp" // shortUuid
#include "dp_model/io.hpp"

#include <cstdlib>
#include <iostream>
#include <map>

namespace
{
/**
 * Print usage to stderr.
 * @return the usage exit code.
 */
int usage()
{
    std::cerr << "usage: dp_style_from_midi --name <displayName> [--family <family>] [--out file.xml] <file.mid>...\n";
    return 2;
}
} // namespace

/**
 * Import each file as the plugin does, merge the styles, write the XML.
 * @param argc argument count.
 * @param argv arguments (see usage).
 * @return 0 on success, 1 when a file does not import or the meters differ, 2 on bad usage.
 */
int main (int argc, char* argv[])
{
    juce::String name, family, out;
    juce::Array<juce::File> files;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--name" && i + 1 < argc)
            name = argv[++i];
        else if (a == "--family" && i + 1 < argc)
            family = argv[++i];
        else if (a == "--out" && i + 1 < argc)
            out = argv[++i];
        else if (const auto f = juce::File::getCurrentWorkingDirectory().getChildFile (a); f.existsAsFile())
            files.add (f);
        else
        {
            std::cerr << "not found: " << a << "\n";
            return usage();
        }
    }
    if (name.isEmpty() || files.isEmpty()) return usage();

    // The import writes into the user library: point it at a throwaway one.
    const juce::TemporaryFile scratch;
    const auto& data = scratch.getFile();
    data.createDirectory();
    setenv ("DP_DATA_DIR", data.getFullPathName().toRawUTF8(), 1);

    std::vector<dp::StyleDef> styles;
    for (const auto& f : files)
    {
        const auto r = DrumPersonaProcessor::importMidiStyle (f);
        std::cerr << f.getFileName() << ": " << r.message << "\n";
        if (r.id.isEmpty()) return 1;
        auto loaded = dp::loadStyleXml (dp::plug::assetXml (r.id, "styles"));
        if (! std::holds_alternative<dp::StyleDef> (loaded)) return 1;
        styles.push_back (std::get<dp::StyleDef> (std::move (loaded)));
    }
    data.deleteRecursively();

    dp::StyleDef merged = styles.front();
    for (const auto& s : styles)
        if (s.timeSignature != merged.timeSignature || s.subdivision != merged.subdivision)
        {
            std::cerr << "the files are not all in the meter of the first one\n";
            return 1;
        }
    // Each piece's weights summed over the files, then divided by the number of files (a file
    // that does not play a piece adds 0); the lane's limb and velocities are its first sight's.
    std::map<dp::Piece, dp::Lane> lanes;
    for (const auto& s : styles)
        for (const auto& lane : s.lanes)
        {
            auto& m = lanes.try_emplace (lane.piece, lane).first->second;
            if (m.weights.size() < lane.weights.size()) m.weights.resize (lane.weights.size(), 0.0f);
        }
    for (auto& [piece, m] : lanes)
    {
        std::fill (m.weights.begin(), m.weights.end(), 0.0f);
        for (const auto& s : styles)
            for (const auto& lane : s.lanes)
                if (lane.piece == piece)
                    for (std::size_t i = 0; i < lane.weights.size(); ++i) m.weights[i] += lane.weights[i];
        for (auto& w : m.weights) w /= (float) styles.size();
    }
    merged.lanes.clear();
    for (auto& [piece, lane] : lanes) merged.lanes.push_back (lane);
    merged.id = dp::shortUuid();
    merged.displayName = name.toStdString();
    if (family.isNotEmpty()) merged.family = family.toStdString();

    const auto xml = dp::styleToXml (merged);
    if (out.isEmpty())
        std::cout << xml;
    else if (! juce::File::getCurrentWorkingDirectory().getChildFile (out).replaceWithText (xml))
    {
        std::cerr << "could not write " << out << "\n";
        return 1;
    }
    return 0;
}
