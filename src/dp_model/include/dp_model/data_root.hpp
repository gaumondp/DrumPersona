// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Where DrumPersona keeps the user's files (styles, drummers, kits, themes, preferences, the
// trash): one folder per operating system, so a person who wants to remove it by hand has a
// single place to look. Pure logic, no JUCE; the plug-in passes in what the OS says.
// See docs/FILES_AND_REMOVAL.md.

#include <string>

namespace dp
{

enum class Os
{
    Mac,
    Windows,
    Linux
};

/** What the OS tells us about the user's folders; an empty string is "not set". */
struct DataRootInputs
{
    std::string home;         // the user's home folder
    std::string localAppData; // Windows: %LOCALAPPDATA%
    std::string xdgDataHome;  // Linux: $XDG_DATA_HOME
};

namespace detail
{
/** @return `dir` without trailing slashes or backslashes (a lone root stays as it is). */
inline std::string trimmed (std::string dir)
{
    while (dir.size() > 1 && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    return dir;
}
} // namespace detail

/**
 * The folder DrumPersona keeps the user's files in.
 * - macOS: ~/Library/Application Support/DrumPersona
 * - Windows: %LOCALAPPDATA%\DrumPersona. The local folder, not the roaming one: SoundFonts and
 *   kits are large, and a roaming profile copies its folder at every sign-in and sign-out.
 * - Linux: $XDG_DATA_HOME/DrumPersona, or ~/.local/share/DrumPersona (the XDG Base Directory
 *   specification: a relative XDG_DATA_HOME is invalid and ignored).
 * @param os the operating system.
 * @param in what the OS tells us about the user's folders.
 * @return the folder, or an empty string when there is no home folder to start from.
 */
inline std::string dataRootPath (Os os, const DataRootInputs& in)
{
    if (in.home.empty()) return {};
    const auto home = detail::trimmed (in.home);
    switch (os)
    {
        case Os::Mac:     return home + "/Library/Application Support/DrumPersona";
        case Os::Windows: {
            const auto local = in.localAppData.empty() ? home + "\\AppData\\Local" : detail::trimmed (in.localAppData);
            return local + "\\DrumPersona";
        }
        case Os::Linux: {
            const bool valid = ! in.xdgDataHome.empty() && in.xdgDataHome.front() == '/';
            const auto data = valid ? detail::trimmed (in.xdgDataHome) : home + "/.local/share";
            return data + "/DrumPersona";
        }
    }
    return {};
}

} // namespace dp
