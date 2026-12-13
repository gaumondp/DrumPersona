// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// A user patch and a two-pad sound kit written into the (test) user library:
// the kick has a voice, the snare has none. Shared by the processor and editor tests.

#include "ProcessorInternal.h"

#include <catch2/catch_test_macros.hpp>

namespace
{
/** Write a user patch and a one-pad sound kit into the user library; return the kit id. */
inline juce::String installSoundKit()
{
    auto patches = dp::plug::userAssetDir ("patches");
    auto kits = dp::plug::userAssetDir ("kits");
    REQUIRE (patches.createDirectory());
    REQUIRE (kits.createDirectory());
    REQUIRE (patches.getChildFile ("test-kick.xml")
                 .replaceWithText (
                     "<PatchDef schemaVersion=\"1\" id=\"tstkick1\" displayName=\"Test kick\" "
                     "engine=\"fm\" model=\"dx7\" category=\"Kick\">"
                     "<Param name=\"note\" value=\"33\"/><Param name=\"op1_eg_r2\" value=\"55\"/>"
                     "<Param name=\"op1_eg_l2\" value=\"0\"/><Param name=\"op1_eg_l3\" value=\"0\"/></PatchDef>"));
    REQUIRE (kits.getChildFile ("test-sound-kit.xml")
                 .replaceWithText ("<KitDef schemaVersion=\"1\" id=\"tstsndk1\" displayName=\"Test sound kit\" "
                                   "kind=\"DrumOnly\" genre=\"Drum machines\">"
                                   "<KitPiece piece=\"Kick\" gmNote=\"36\"><Voice patch=\"tstkick1\"/></KitPiece>"
                                   "<KitPiece piece=\"Snare\" gmNote=\"38\"/></KitDef>"));
    return "tstsndk1";
}

inline void removeSoundKit()
{
    dp::plug::userAssetDir ("patches").getChildFile ("test-kick.xml").deleteFile();
    dp::plug::userAssetDir ("kits").getChildFile ("test-sound-kit.xml").deleteFile();
}

} // namespace
