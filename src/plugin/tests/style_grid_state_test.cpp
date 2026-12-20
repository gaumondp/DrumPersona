// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A style built from a grid, on the processor: it lives in the project until it is written as a
// style in the user's library, it is sent to the part that is chosen, and a grid on another grid
// than the song's can be written but not sent.

#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "dp_compose/style_grid.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace dp::plug;

namespace
{
using Proc = DrumPersonaProcessor;

/** A grid with a kick on the downbeat and a snare in the middle of the bar. */
dp::StyleGrid grooveGrid (std::uint16_t subdivision = 16)
{
    auto g = dp::emptyGrid ({ 4, 4 }, subdivision);
    g.rows[0].cells[0] = dp::Cell::Always;
    g.rows[1].cells[g.rows[1].cells.size() / 2] = dp::Cell::Always;
    for (std::size_t i = 0; i < g.rows[2].cells.size(); i += 2) g.rows[2].cells[i] = dp::Cell::Sometimes;
    return g;
}

/** @return how the pickers name a style written from a grid: its name and its family. */
juce::String labelOf (const juce::String& name) { return name + juce::String::fromUTF8 (" \xE2\x80\x94 My styles"); }

juce::MemoryBlock stateOf (Proc& p)
{
    juce::MemoryBlock block;
    p.getStateInformation (block);
    return block;
}

/** Forget a style the test made: its working copy and, when written, its file. */
void forget (const juce::String& id)
{
    dropWorkingStyle (id);
    if (auto f = userFileForId (id, "styles"); f.existsAsFile()) f.deleteFile();
}
} // namespace

TEST_CASE ("a grid sent to a part is a style the project carries, found again on reopening, and not in the library",
           "[style_grid][processor][state]")
{
    Proc a;
    const auto made = a.workingStyleFromGrid (grooveGrid(), "My groove", "");
    REQUIRE (made.id.isNotEmpty());
    CHECK (isWorkingStyle (made.id));
    CHECK_FALSE (userFileForId (made.id, "styles").existsAsFile()); // not in the library
    CHECK (Proc::styleIds().contains (made.id));                     // but the pickers list it
    CHECK (Proc::styleLabel (made.id) == labelOf ("My groove"));

    const auto sent = a.sendStyleToPart (made.id, 0);
    REQUIRE (sent.id == made.id);
    CHECK (a.structure_.at (0)->styleOverride == made.id.toStdString());

    // Another process, another day: the registry is empty, the project holds the style.
    const auto block = stateOf (a);
    dropWorkingStyle (made.id);
    REQUIRE (assetXml (made.id, "styles").empty());
    Proc b;
    b.setStateInformation (block.getData(), (int) block.getSize());
    CHECK_FALSE (assetXml (made.id, "styles").empty());
    CHECK (isWorkingStyle (made.id));
    CHECK (b.structure_.at (0)->styleOverride == made.id.toStdString());
    CHECK (Proc::styleLabel (made.id) == labelOf ("My groove"));
    forget (made.id);
}

TEST_CASE ("a working style no part uses is not kept by the project", "[style_grid][processor][state]")
{
    Proc a;
    const auto made = a.workingStyleFromGrid (grooveGrid(), "Unused", "");
    REQUIRE (made.id.isNotEmpty());
    const auto block = stateOf (a);
    dropWorkingStyle (made.id);
    Proc b;
    b.setStateInformation (block.getData(), (int) block.getSize());
    CHECK (assetXml (made.id, "styles").empty());
    forget (made.id);
}

TEST_CASE ("writing a working style puts it in the library under its name, a doubled name gets a number",
           "[style_grid][processor]")
{
    Proc a;
    const auto one = a.workingStyleFromGrid (grooveGrid(), "Draft", "");
    const auto two = a.workingStyleFromGrid (grooveGrid(), "Draft", "");
    REQUIRE ((one.id.isNotEmpty() && two.id.isNotEmpty()));
    REQUIRE (one.id != two.id);

    const auto first = a.writeWorkingStyle (one.id, "Gridded groove");
    REQUIRE (first.id == one.id); // the same id: a part that uses it keeps it
    CHECK (userFileForId (one.id, "styles").existsAsFile());
    CHECK_FALSE (isWorkingStyle (one.id));
    CHECK (Proc::styleLabel (one.id) == labelOf ("Gridded groove"));
    CHECK_FALSE (assetXml (one.id, "styles").empty());

    const auto second = a.writeWorkingStyle (two.id, "Gridded groove");
    REQUIRE (second.id == two.id);
    CHECK (Proc::styleLabel (two.id) == labelOf ("Gridded groove 2")); // never two with one name

    forget (one.id);
    forget (two.id);
}

TEST_CASE ("a grid on another grid than the song's can be written, not sent to a part", "[style_grid][processor]")
{
    Proc a;
    const auto before = a.structure_.at (0)->styleOverride;
    const auto triplets = a.workingStyleFromGrid (grooveGrid (12), "Shuffle", "");
    REQUIRE (triplets.id.isNotEmpty());
    const auto refused = a.sendStyleToPart (triplets.id, 0);
    CHECK (refused.id.isEmpty());
    CHECK (refused.message.isNotEmpty());
    CHECK (a.structure_.at (0)->styleOverride == before);
    const auto written = a.writeWorkingStyle (triplets.id, "Shuffle");
    CHECK (written.id == triplets.id);
    forget (triplets.id);
}

TEST_CASE ("a grid that cannot be a style, and a part or a style that does not exist, say so",
           "[style_grid][processor]")
{
    Proc a;
    CHECK (a.workingStyleFromGrid (dp::emptyGrid ({ 4, 4 }, 16), "Silent", "").id.isEmpty()); // no cell on
    CHECK (a.workingStyleFromGrid (dp::emptyGrid ({ 4, 4 }, 16), "Silent", "").message.isNotEmpty());
    const auto made = a.workingStyleFromGrid (grooveGrid(), "Fine", "");
    REQUIRE (made.id.isNotEmpty());
    CHECK (a.sendStyleToPart (made.id, 999).id.isEmpty());
    CHECK (a.writeWorkingStyle ("nope0000", "Nothing").id.isEmpty());
    forget (made.id);
}
