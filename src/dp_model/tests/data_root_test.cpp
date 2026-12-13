// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Where DrumPersona keeps the user's files, per operating system. One folder each, so that
// "remove by hand" is one place to look (docs/FILES_AND_REMOVAL.md).

#include "dp_model/data_root.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace dp;

TEST_CASE ("macOS keeps the data in Application Support", "[dataroot]")
{
    CHECK (dataRootPath (Os::Mac, { "/Users/ana", "", "" }) == "/Users/ana/Library/Application Support/DrumPersona");
    // A trailing slash on the home folder does not double up.
    CHECK (dataRootPath (Os::Mac, { "/Users/ana/", "", "" }) == "/Users/ana/Library/Application Support/DrumPersona");
}

TEST_CASE ("Windows keeps the data in the local app data, not the roaming one", "[dataroot]")
{
    CHECK (dataRootPath (Os::Windows, { "C:\\Users\\ana", "C:\\Users\\ana\\AppData\\Local", "" })
           == "C:\\Users\\ana\\AppData\\Local\\DrumPersona");
    // No LOCALAPPDATA (a stripped environment): the standard place under the home folder.
    CHECK (dataRootPath (Os::Windows, { "C:\\Users\\ana", "", "" }) == "C:\\Users\\ana\\AppData\\Local\\DrumPersona");
    CHECK (dataRootPath (Os::Windows, { "C:\\Users\\ana", "D:\\Data\\Local\\", "" }) == "D:\\Data\\Local\\DrumPersona");
}

TEST_CASE ("Linux keeps the data in the XDG data home", "[dataroot]")
{
    CHECK (dataRootPath (Os::Linux, { "/home/ana", "", "" }) == "/home/ana/.local/share/DrumPersona");
    CHECK (dataRootPath (Os::Linux, { "/home/ana", "", "/data/xdg" }) == "/data/xdg/DrumPersona");
    // The XDG rule: a relative XDG_DATA_HOME is invalid and ignored.
    CHECK (dataRootPath (Os::Linux, { "/home/ana", "", "relative/dir" }) == "/home/ana/.local/share/DrumPersona");
    CHECK (dataRootPath (Os::Linux, { "/home/ana", "", "/data/xdg/" }) == "/data/xdg/DrumPersona");
}

TEST_CASE ("an empty home gives an empty path, never a root-level folder", "[dataroot]")
{
    CHECK (dataRootPath (Os::Mac, {}).empty());
    CHECK (dataRootPath (Os::Linux, {}).empty());
    CHECK (dataRootPath (Os::Windows, {}).empty());
}
