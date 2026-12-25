// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "Surfaces.h"

#include "dp_model/io.hpp"

// Theme discovery (built-ins + user dir) and the user-asset tree seeding, split
// out of PluginProcessor.cpp for file size. Same class, same behaviour.
using namespace dp::plug;

juce::File DrumPersonaProcessor::userThemesDir()
{
    return dataRoot().getChildFile ("themes"); // <dataRoot>/themes
}

void DrumPersonaProcessor::ensureUserTree()
{
    // Best-effort, silent: a failure here never blocks the plugin (R: never
    // crash). Create the user asset tree and drop a README, so the user has an
    // obvious, documented place to put custom XML (themes/ is beside user/, not under it).
    auto root = userThemesDir().getParentDirectory(); // <app-data>/DrumPersona
    for (auto* sub : { "styles", "personas", "kits", "bridges" })
        root.getChildFile ("user").getChildFile (sub).createDirectory();
    root.getChildFile ("themes").getChildFile ("surfaces").createDirectory();

    auto readme = root.getChildFile ("README.md");
    if (! readme.existsAsFile())
        readme.replaceWithText ("# DrumPersona -- user assets\n\n"
                                "Drop your own theme XML files in `themes/`. Each file's `name=`\n"
                                "attribute is what appears in the plugin's Theme selector; the built-in\n"
                                "names are reserved. `themes/surfaces/` takes the grey, square, tileable\n"
                                "pictures (png or jpg) a theme names with <Surface id=\"file-name\"/>.\n"
                                "Reopen the plugin window after adding a file. `docs/THEME.md` in the\n"
                                "source tree lists every field.\n\n"
                                "Everything DrumPersona writes on this computer is in this folder; deleting it\n"
                                "gives a fresh start. What each part is, and how to remove the plug-in by hand:\n"
                                "docs/FILES_AND_REMOVAL.md in the project's repository.\n\n"
                                "```\nthemes/   my-theme.xml\nuser/\n  styles/   personas/   kits/   bridges/\n```\n");
}

void DrumPersonaProcessor::loadThemes()
{
    themes_ = dp::ThemeDef::builtIns(); // "Green" first (the default)
    // The user's own textures (themes/surfaces) are read again, so a picture just added is found.
    dp::theme::SurfaceLibrary::get().setUserFolder (userThemesDir().getChildFile ("surfaces"));

    // User themes: every *.xml in the user themes dir. The built-in names are reserved: a user file
    // using one is skipped. A missing dir is normal.
    auto dir = userThemesDir();
    if (dir.isDirectory())
    {
        juce::Array<juce::File> files;
        dir.findChildFiles (files, juce::File::findFiles, false, "*.xml");
        files.sort();
        for (const auto& f : files)
        {
            auto r = dp::loadThemeXml (readUserFile (f));
            if (auto* th = std::get_if<dp::ThemeDef> (&r))
            {
                const juce::String nm{ th->name };
                bool dup = false;
                for (const auto& e : themes_)
                    if (juce::String (e.name) == nm)
                    {
                        dup = true;
                        break;
                    }
                if (! dup) themes_.push_back (*th);
            }
        }
    }
}

juce::StringArray DrumPersonaProcessor::themeLabels() const
{
    juce::StringArray labels;
    for (const auto& t : themes_) labels.add (juce::String::fromUTF8 (t.label().c_str()));
    return labels;
}

dp::ThemeDef DrumPersonaProcessor::currentTheme() const
{
    for (const auto& t : themes_)
        if (juce::String (t.name) == themeName_) return t;
    return dp::ThemeDef::green(); // chosen theme vanished -> safe fallback
}

juce::StringArray DrumPersonaProcessor::themeNames() const
{
    juce::StringArray names;
    for (const auto& t : themes_) names.add (t.name);
    return names;
}
