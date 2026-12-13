// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// dp_drummer_from_midi -- build a drummer from a folder of drum .mid files,
// headless. It runs EXACTLY the plugin's "From MIDI..." path
// (DrumPersonaProcessor::createPersonaFromMidi: juce::MidiFile parse, then the
// engine's personaFromMidi), so the result is what the button would produce:
// the MEASURED traits (Feel pocket/timing/powerVary, ghosts, lead hand) with a
// fresh private id. The rest (description, kit, fills, odd meters, section
// habits) is then authored by hand -- see docs/DEVELOPER_GUIDE.md.
//
// Usage: dp_drummer_from_midi --name <displayName> [--out file.xml] <file.mid|folder>...

#include "PluginProcessor.h"
#include "dp_model/io.hpp"

#include <iostream>

namespace
{
/**
 * Print usage to stderr.
 * @return the usage exit code.
 */
int usage()
{
    std::cerr << "usage: dp_drummer_from_midi --name <displayName> [--out file.xml] <file.mid|folder>...\n";
    return 2;
}
} // namespace

/**
 * Collect the .mid/.midi inputs, run the plugin's From-MIDI analysis, write the
 * persona XML.
 * @param argc argument count.
 * @param argv arguments (see usage).
 * @return 0 on success, 1 when no usable drum MIDI was found, 2 on bad usage.
 */
int main (int argc, char* argv[])
{
    juce::String name, out;
    juce::Array<juce::File> files;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--name" && i + 1 < argc)
            name = argv[++i];
        else if (a == "--out" && i + 1 < argc)
            out = argv[++i];
        else
        {
            const auto f = juce::File::getCurrentWorkingDirectory().getChildFile (a);
            if (f.isDirectory())
                for (const auto& m : f.findChildFiles (juce::File::findFiles, false, "*.mid;*.midi")) files.add (m);
            else if (f.existsAsFile())
                files.add (f);
            else
            {
                std::cerr << "not found: " << a << "\n";
                return usage();
            }
        }
    }
    if (name.isEmpty() || files.isEmpty()) return usage();
    files.sort(); // stable, reproducible order

    for (const auto& f : files) std::cerr << "input: " << f.getFileName() << "\n";
    const auto r = DrumPersonaProcessor::createPersonaFromMidi (files, name);
    std::cerr << r.message << "\n";
    if (! r.ok) return 1;

    const auto xml = dp::personaToXml (r.persona);
    if (out.isEmpty())
        std::cout << xml;
    else if (! juce::File::getCurrentWorkingDirectory().getChildFile (out).replaceWithText (xml))
    {
        std::cerr << "could not write " << out << "\n";
        return 1;
    }
    return 0;
}
