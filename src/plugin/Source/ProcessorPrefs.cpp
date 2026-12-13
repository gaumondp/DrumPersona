// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginProcessor.h"
#include "ProcessorInternal.h"

#include "dp_model/notes.hpp"
#include "dp_model/robust.hpp"

// Preferences: how MIDI notes are named. The global ones are a small XML file in
// the user data folder; a project may carry its own (dp_prefs), which wins.
using namespace dp::plug;

namespace
{
juce::File prefsFile() { return dataRoot().getChildFile ("prefs.xml"); }
} // namespace

void DrumPersonaProcessor::loadGlobalPrefs()
{
    globalPrefs_ = {};
    const auto file = prefsFile();
    if (! file.existsAsFile()) return;
    if (const auto p = dp::loadPrefsXml (readUserFile (file))) globalPrefs_ = *p;
    applyPrefsLook();
}

void DrumPersonaProcessor::applyPrefsLook()
{
    const auto pf = prefs();
    themeName_ = juce::String::fromUTF8 (pf.theme.c_str());
    langCode_ = juce::String (pf.language);
}

dp::Prefs DrumPersonaProcessor::prefs() const { return projectPrefs_ ? *projectPrefs_ : globalPrefs_; }

bool DrumPersonaProcessor::setPrefs (const dp::Prefs& p, PrefsScope scope)
{
    if (scope == PrefsScope::Project)
    {
        projectPrefs_ = p;
        applyPrefsLook();
        return true;
    }
    projectPrefs_.reset();
    const int offset = globalPrefs_.visualOffsetMs; // set in the visualizer, not in the Prefs window
    globalPrefs_ = p;
    globalPrefs_.visualOffsetMs = offset;
    applyPrefsLook();
    const auto file = prefsFile();
    file.getParentDirectory().createDirectory();
    return writeUserFile (file, dp::prefsToXml (globalPrefs_));
}

void DrumPersonaProcessor::setVisualOffsetMs (int ms)
{
    globalPrefs_.visualOffsetMs = juce::jlimit (dp::kVisualOffsetMinMs, dp::kVisualOffsetMaxMs, ms);
    const auto file = prefsFile();
    file.getParentDirectory().createDirectory();
    writeUserFile (file, dp::prefsToXml (globalPrefs_));
}

juce::String DrumPersonaProcessor::noteNameOnly (int note) const
{
    const auto pf = prefs();
    const auto notation = dp::resolveNotation (pf.notation, langCode_.toStdString());
    return juce::String::fromUTF8 (dp::noteName (juce::jlimit (0, 127, note), pf.middleC, notation).c_str());
}

juce::String DrumPersonaProcessor::noteLabel (int note) const
{
    note = juce::jlimit (0, 127, note);
    auto label = juce::String (note) + juce::String::fromUTF8 (" \xC2\xB7 ") + noteNameOnly (note);
    if (const auto gm = dp::gmDrumName (note); ! gm.empty())
        label += juce::String::fromUTF8 (" \xE2\x80\x94 ") + juce::translate (juce::String (std::string (gm)));
    return label;
}
