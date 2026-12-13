// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Catch2 entry point for the in-process UI tests (pamplejuce Catch2Main.cpp).
// A JUCE GUI context is required for components, timers and the message loop.
// User data is redirected to a fresh temp dir BEFORE anything runs, so a test
// never reads or writes the real ~/Library/.../DrumPersona tree.

#include <catch2/catch_session.hpp>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdlib>

/**
 * Point DP_DATA_DIR (see dataRoot() in ProcessorInternal.h) at `dir`.
 * @param dir the directory every user file goes to during the run.
 */
static void setDataDir (const juce::File& dir)
{
    const auto path = dir.getFullPathName();
#if JUCE_WINDOWS
    _putenv_s ("DP_DATA_DIR", path.toRawUTF8());
#else
    setenv ("DP_DATA_DIR", path.toRawUTF8(), 1);
#endif
}

/**
 * Run every test with an isolated data dir, then remove it.
 * @param argc argument count.
 * @param argv Catch2 arguments.
 * @return Catch2's exit code (number of failed tests, capped).
 */
int main (int argc, char* argv[])
{
    const auto dataDir =
        juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("dp-ui-tests", "", false);
    dataDir.createDirectory();
    setDataDir (dataDir);

    int result = 0;
    {
        juce::ScopedJuceInitialiser_GUI gui;
        result = Catch::Session().run (argc, argv);
    }
    dataDir.deleteRecursively();
    return result;
}
