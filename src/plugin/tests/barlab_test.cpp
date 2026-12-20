// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The Bar Lab's panel on the real processor: it shows the bar that plays, moves from bar to bar,
// picks a note, says what a bar is, and keeps its notes readable on every built-in theme.

#include "BarLab.h"
#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using dp::plug::LayerId;
using dp::ui::BarLabColours;
using dp::ui::BarLabPanel;

namespace
{
/** @return a piece's plain name, as a label. */
juce::String nameOf (LayerId, dp::Piece p) { return juce::String (std::string (dp::toString (p)).c_str()); }

/** @return the first bar of the song that plays a fill, if any. */
std::optional<std::uint64_t> firstFillBar (const DrumPersonaProcessor& proc)
{
    const auto total = proc.structure_.totalBars();
    const auto bars = proc.barsForView (LayerId::Drums, 0, total);
    for (std::size_t b = 0; b < bars.size(); ++b)
        if (bars[b].bar.isFill) return (std::uint64_t) b;
    return std::nullopt;
}
} // namespace

TEST_CASE ("the Bar Lab opens on the song's first bar and steps from bar to bar", "[ui][barlab]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    CHECK (panel.shownBar() == 0);
    CHECK (panel.chipText().contains ("1/"));
    REQUIRE (panel.grid().bars().size() == 1);

    auto* prev = dynamic_cast<juce::Button*> (panel.findChildWithID ("barlab.prev"));
    auto* next = dynamic_cast<juce::Button*> (panel.findChildWithID ("barlab.next"));
    REQUIRE ((prev != nullptr && next != nullptr));
    CHECK_FALSE (prev->isEnabled()); // nothing before the first bar
    next->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    CHECK (panel.shownBar() == 1);
    CHECK_FALSE (panel.following()); // a bar chosen by hand stops following the playhead
    CHECK (prev->isEnabled());

    // A click on the song strip opens that bar.
    panel.strip().onPickBar (5);
    CHECK (panel.shownBar() == 5);
    const auto total = proc.structure_.totalBars();
    CHECK (panel.strip().barAt (panel.strip().getWidth() - 9) == std::optional<std::uint64_t> (total - 1));
}

namespace
{
/** The clock as the audio thread leaves it at the start of a block `phase` of the way into `bar`. */
void playAt (DrumPersonaProcessor& proc, std::uint64_t bar, double phase)
{
    proc.playing_.store (true);
    proc.currentBar_.store (bar);
    proc.playClock_.publish (dp::PlayPoint{ bar, phase, 0.0, juce::Time::getMillisecondCounterHiRes() * 0.001, 0.01 });
}
} // namespace

TEST_CASE ("the Bar Lab's playhead line sits where the bar's phase says, across the bars of the view",
           "[ui][barlab][playhead]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.strip().onPickBars (8, 2);
    auto& grid = panel.grid();
    REQUIRE (grid.bars().size() == 2);
    const int left = grid.playheadX ({ 0, 0.0 });
    const int mid = grid.playheadX ({ 0, 0.5 });
    const int second = grid.playheadX ({ 1, 0.0 });
    const int end = grid.playheadX ({ 1, 1.0 });
    CHECK (left == dp::ui::BarLabGrid::kLabelW);
    CHECK (left < mid);
    CHECK (mid < second);
    CHECK (second < end);
    CHECK (std::abs ((second - mid) - (mid - left)) <= 2);   // the bar's width is shared evenly
    CHECK (std::abs ((second - left) - (end - second)) <= 2); // two bars of the same length
    CHECK (std::abs (end - (grid.getWidth() - dp::ui::BarLabGrid::kLandingW)) <= 1);
}

TEST_CASE ("following: the view pages from bar to bar, across parts, the playhead line moving in it",
           "[ui][barlab][playhead]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    REQUIRE (panel.following());

    // One bar at a time: the view follows every bar, the line inside it.
    playAt (proc, 3, 0.5);
    panel.followStep();
    CHECK (panel.shownBar() == 3);
    REQUIRE (panel.grid().playhead().has_value());
    CHECK (panel.grid().playhead()->view == 0);
    CHECK (panel.grid().playhead()->phase == Approx (0.5).margin (0.05));

    // Two bars over the join of two parts: the view stays while the line crosses it, then pages.
    const std::uint64_t join = *proc.structure_.barStartOf (1);
    REQUIRE (join >= 1);
    panel.strip().onPickBars (join - 1, 2); // a range chosen by hand: Follow goes off
    panel.setFollowing (true);
    playAt (proc, join - 1, 0.9);
    panel.followStep();
    CHECK (panel.shownBar() == join - 1);
    CHECK (panel.grid().playhead()->view == 0);
    playAt (proc, join, 0.1); // the first bar of the next part
    panel.followStep();
    CHECK (panel.shownBar() == join - 1);
    REQUIRE (panel.grid().playhead().has_value());
    CHECK (panel.grid().playhead()->view == 1);
    playAt (proc, join + 1, 0.0); // past the view: it pages
    panel.followStep();
    CHECK (panel.shownBar() == join + 1);
    CHECK (panel.grid().playhead()->view == 0);
    playAt (proc, 0, 0.2); // the song loops back
    panel.followStep();
    CHECK (panel.shownBar() == 0);
}

TEST_CASE ("the Bar Lab draws the playhead line over two bars (PNG when DP_UI_SNAPSHOT_DIR is set)",
           "[ui][barlab][playhead][snapshot]")
{
    const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (outDir.isEmpty()) SKIP ("DP_UI_SNAPSHOT_DIR is not set");
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1280, 680);
    panel.setFollowing (true);
    playAt (proc, 8, 0.6);
    panel.followStep();
    panel.strip().onPickBars (8, 2);
    panel.setFollowing (true);
    playAt (proc, 9, 0.35); // the second of the two bars
    panel.followStep();
    const auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
    REQUIRE (img.isValid());
    juce::File (outDir).createDirectory();
    const auto file = juce::File (outDir).getChildFile ("bar-lab-playhead.png");
    file.deleteFile();
    juce::FileOutputStream out (file);
    juce::PNGImageFormat png;
    CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
}

TEST_CASE ("the song strip lights the part that plays and its playing bar brighter still, and nothing else",
           "[ui][barlab][playhead][strip]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    auto& strip = panel.strip();
    const std::uint64_t join = *proc.structure_.barStartOf (1); // the first bar of the second part
    REQUIRE (join >= 2);
    const std::uint64_t playing = join + 1;
    const auto sample = [&] (const juce::Image& img, juce::Rectangle<int> r) {
        return img.getPixelAt (r.getCentreX(), r.getY() + 4).getPerceivedBrightness(); // clear of the dots and the lock
    };

    const auto before = strip.createComponentSnapshot (strip.getLocalBounds(), false, 1.0f);
    strip.setPlaying (playing);
    CHECK (strip.playing() == std::optional<std::uint64_t> (playing));
    const auto after = strip.createComponentSnapshot (strip.getLocalBounds(), false, 1.0f);

    // The playing bar is lit; another bar of its part is lit less; a bar of another part is untouched.
    const float playingGain = sample (after, strip.barBox (playing)) - sample (before, strip.barBox (playing));
    const float partGain = sample (after, strip.barBox (playing + 1)) - sample (before, strip.barBox (playing + 1));
    CHECK (playingGain > 0.08f);
    CHECK (partGain >= 0.0f);
    CHECK (partGain < playingGain);
    CHECK (sample (after, strip.barBox (0)) == Approx (sample (before, strip.barBox (0))).margin (1e-6));
    // The part's band: lit; another part's band: untouched.
    CHECK (sample (after, strip.partBand (1)) > sample (before, strip.partBand (1)));
    CHECK (sample (after, strip.partBand (0)) == Approx (sample (before, strip.partBand (0))).margin (1e-6));

    strip.setPlaying (std::nullopt);
    const auto cleared = strip.createComponentSnapshot (strip.getLocalBounds(), false, 1.0f);
    CHECK (sample (cleared, strip.barBox (playing)) == Approx (sample (before, strip.barBox (playing))).margin (1e-6));
}

TEST_CASE ("the Bar Lab tells its strip which bar plays, and clears it when stopped", "[ui][barlab][playhead][strip]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    playAt (proc, 4, 0.5);
    panel.followStep();
    CHECK (panel.strip().playing() == std::optional<std::uint64_t> (4));
    playAt (proc, 5, 0.1);
    panel.setFollowing (false); // lit even when the view does not follow
    panel.followStep();
    CHECK (panel.strip().playing() == std::optional<std::uint64_t> (5));
    proc.playing_.store (false);
    panel.followStep();
    CHECK_FALSE (panel.strip().playing().has_value());
}

TEST_CASE ("not following, the view stays; the line shows only while the playing bar is in it, and not when stopped",
           "[ui][barlab][playhead]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.setFollowing (false);
    panel.showBar (5);
    playAt (proc, 5, 0.3);
    panel.followStep();
    CHECK (panel.shownBar() == 5);
    REQUIRE (panel.grid().playhead().has_value());
    playAt (proc, 6, 0.3);
    panel.followStep();
    CHECK (panel.shownBar() == 5); // it does not page
    CHECK_FALSE (panel.grid().playhead().has_value());
    playAt (proc, 5, 0.3);
    proc.playing_.store (false);
    panel.followStep();
    CHECK_FALSE (panel.grid().playhead().has_value()); // stopped: no line
}

TEST_CASE ("the Bar Lab's rows hold the everyday pieces and what plays; a click picks a note", "[ui][barlab]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (2);
    auto& grid = panel.grid();
    const auto& rows = grid.rows();
    for (auto p : { dp::Piece::Kick, dp::Piece::Snare, dp::Piece::ClosedHat, dp::Piece::PedalHat })
        CHECK (std::find (rows.begin(), rows.end(), p) != rows.end());
    for (const auto& e : grid.bars().front().bar.groove)
        CHECK (std::find (rows.begin(), rows.end(), dp::rowOf (e.piece)) != rows.end()); // every note has its row

    // Click the kick on the downbeat: the inspector says what it is.
    const auto& groove = grid.bars().front().bar.groove;
    const auto kick = std::find_if (groove.begin(), groove.end(),
                                    [] (const dp::Event& e) { return e.piece == dp::Piece::Kick && e.tick == 0; });
    REQUIRE (kick != groove.end());
    const auto row = (int) (std::find (rows.begin(), rows.end(), dp::Piece::Kick) - rows.begin());
    const auto cell = grid.cellOf (0, 0, row);
    const auto pick = grid.pickAt (cell.getCentre());
    REQUIRE (pick);
    grid.setPick (pick);
    CHECK (grid.noteAt (*pick) != nullptr);
    CHECK (panel.inspector().selectionText().contains ("Velocity " + juce::String ((int) kick->velocity)));
    // An empty cell picks nothing.
    CHECK_FALSE (grid.pickAt ({ 2, 2 })); // the labels' column
}

TEST_CASE ("the Bar Lab shows a fill bar as the fill, and says so", "[ui][barlab]")
{
    DrumPersonaProcessor proc;
    const auto fill = firstFillBar (proc);
    REQUIRE (fill);
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (*fill);
    const auto& bar = panel.grid().bars().front().bar;
    CHECK (bar.isFill);
    CHECK (std::any_of (bar.groove.begin(), bar.groove.end(),
                        [] (const dp::Event& e) { return e.origin == dp::NoteOrigin::Fill; }));
    CHECK (panel.inspector().barText().contains ("A fill bar"));
}

TEST_CASE ("the Bar Lab's notes stand 3:1 on their cell in every built-in theme", "[ui][barlab][contrast]")
{
    for (const auto& theme : { dp::ThemeDef{}, dp::ThemeDef::lightTheme() })
    {
        const auto c = BarLabColours::of (theme);
        for (auto colour : { c.composed, c.edited, c.accent, c.fill, c.silent })
        {
            CHECK (dp::theme::contrastRatio (colour, c.cell) >= 3.0);
            CHECK (dp::theme::contrastRatio (colour, c.fillZone) >= 3.0); // and on the fill's shade
        }
    }
}

TEST_CASE ("the Bar Lab's inspector folds to a rail and the session remembers it", "[ui][barlab]")
{
    DrumPersonaProcessor proc;
    {
        BarLabPanel panel (proc, nameOf);
        panel.setSize (1100, 620);
        CHECK (panel.inspector().getWidth() == dp::ui::BarLabInspector::kOpenW);
        auto* fold = dynamic_cast<juce::Button*> (panel.inspector().findChildWithID ("barlab.inspector.fold"));
        REQUIRE (fold != nullptr);
        fold->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        CHECK (panel.inspector().getWidth() == dp::ui::BarLabInspector::kRailW);
        CHECK_FALSE (proc.barLabInspectorOpen);
    }
    BarLabPanel again (proc, nameOf);
    again.setSize (1100, 620);
    CHECK (again.inspector().getWidth() == dp::ui::BarLabInspector::kRailW);
}

TEST_CASE ("the Bar Lab draws its bar (PNG for review when DP_UI_SNAPSHOT_DIR is set)", "[ui][barlab][snapshot]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    if (const auto fill = firstFillBar (proc)) panel.showBar (*fill);
    // One of the user's notes, picked, and a silent cell.
    panel.toggleAt ({ 0, 6, dp::Piece::Snare });
    for (std::uint16_t t = 0; t < 16; ++t)
        if (panel.grid().noteAt ({ 0, t, dp::Piece::Kick }) != nullptr && t > 0)
        {
            panel.toggleAt ({ 0, t, dp::Piece::Kick });
            break;
        }
    panel.grid().setPick (dp::ui::BarLabGrid::Pick{ 0, 6, dp::Piece::Snare });
    const auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
    REQUIRE (img.isValid());
    const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (outDir.isNotEmpty())
    {
        juce::File (outDir).createDirectory();
        const auto file = juce::File (outDir).getChildFile ("bar-lab.png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
    }
}

namespace
{
/** @return the notes of a bar of the view on a row at a tick. */
std::vector<dp::Event> notesAt (const dp::ui::BarLabGrid& grid, std::uint16_t tick, dp::Piece row)
{
    std::vector<dp::Event> out;
    const auto& bar = grid.bars().front().bar;
    for (const auto* list : { &bar.groove, &bar.locked })
        for (const auto& e : *list)
            if (e.tick == tick && dp::rowOf (e.piece) == row) out.push_back (e);
    return out;
}
} // namespace

TEST_CASE ("in the Bar Lab a double-click adds a note, silences one, gives it back; undo and redo",
           "[ui][barlab][edits]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (2);
    auto& grid = panel.grid();

    // An empty cell of the floor tom's row... or the snare's: find one with no note.
    const dp::Piece row = dp::Piece::Snare;
    std::uint16_t empty = 0;
    while (! notesAt (grid, empty, row).empty()) ++empty;
    panel.toggleAt ({ 0, empty, row });
    auto added = notesAt (grid, empty, row);
    REQUIRE (added.size() == 1);
    CHECK (added.front().origin == dp::NoteOrigin::Edit);
    CHECK (added.front().velocity == 100);
    CHECK (grid.pick() == std::optional<dp::ui::BarLabGrid::Pick> ({ 0, empty, row })); // picked

    // The wheel over it: louder, one step of 4.
    grid.onWheel ({ 0, empty, row }, 1, false);
    CHECK (notesAt (grid, empty, row).front().velocity == 104);

    // A double-click on a note that plays: the row goes silent there (a cross), then comes back.
    std::uint16_t kick = 0;
    while (notesAt (grid, kick, dp::Piece::Kick).empty()) ++kick;
    panel.toggleAt ({ 0, kick, dp::Piece::Kick });
    CHECK (notesAt (grid, kick, dp::Piece::Kick).empty());
    REQUIRE (grid.editAt ({ 0, kick, dp::Piece::Kick }) != nullptr);
    CHECK (grid.editAt ({ 0, kick, dp::Piece::Kick })->velocity == 0);
    panel.toggleAt ({ 0, kick, dp::Piece::Kick });
    CHECK (notesAt (grid, kick, dp::Piece::Kick).size() == 1);
    CHECK (notesAt (grid, kick, dp::Piece::Kick).front().origin != dp::NoteOrigin::Edit); // the drummer's again

    // Undo the four edits: back to the bar as composed; redo one: the note is there again.
    for (int i = 0; i < 4; ++i) proc.undoBarNotes();
    panel.refresh();
    CHECK (notesAt (grid, empty, row).empty());
    proc.redoBarNotes();
    panel.refresh();
    CHECK (notesAt (grid, empty, row).size() == 1);
}

TEST_CASE ("the Bar Lab opens the hi-hat with Ctrl and the wheel, one step at a time", "[ui][barlab][edits]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (2);
    auto& grid = panel.grid();
    std::uint16_t hat = 0;
    while (notesAt (grid, hat, dp::Piece::ClosedHat).empty()
           || notesAt (grid, hat, dp::Piece::ClosedHat).front().piece != dp::Piece::ClosedHat)
        ++hat;
    const dp::ui::BarLabGrid::Pick p{ 0, hat, dp::Piece::ClosedHat };
    // The opening the user set (the kit may play a stand-in: no half open hat, the open one).
    const auto opening = [&] {
        const auto* e = grid.editAt (p);
        return e != nullptr ? e->piece : notesAt (grid, hat, dp::Piece::ClosedHat).front().piece;
    };
    grid.onWheel (p, 1, true);
    CHECK (opening() == dp::Piece::HalfOpenHat);
    grid.onWheel (p, 1, true);
    CHECK (opening() == dp::Piece::OpenHat);
    CHECK (notesAt (grid, hat, dp::Piece::ClosedHat).front().piece == dp::Piece::OpenHat);
    grid.onWheel (p, 1, true); // open is as far as it goes
    CHECK (opening() == dp::Piece::OpenHat);
    grid.onWheel (p, -2, true);
    CHECK (opening() == dp::Piece::ClosedHat);
}

TEST_CASE ("a Bar Lab edit goes to the bar, its repeats or the whole part, as chosen; Clear takes them back",
           "[ui][barlab][edits]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    // The verse: bars 2 to 9 (4 bars, twice).
    panel.showBar (2);
    auto* part = dynamic_cast<juce::Button*> (panel.inspector().barCtl.findChildWithID ("barlab.scope.part"));
    REQUIRE (part != nullptr);
    part->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    REQUIRE (panel.scope() == dp::EditScope::Part);
    std::uint16_t empty = 0;
    while (! notesAt (panel.grid(), empty, dp::Piece::Snare).empty()) ++empty;
    panel.toggleAt ({ 0, empty, dp::Piece::Snare });
    for (std::uint64_t b = 2; b < 10; ++b)
        CHECK_FALSE (dp::resolveEdits (proc.barEdits (LayerId::Drums), proc.structure_, b).empty());
    CHECK (dp::resolveEdits (proc.barEdits (LayerId::Drums), proc.structure_, 10).empty()); // the chorus
    auto* clear = dynamic_cast<juce::Button*> (panel.inspector().barCtl.findChildWithID ("barlab.clear"));
    REQUIRE (clear != nullptr);
    CHECK (clear->isEnabled());
    clear->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    CHECK (proc.barEdits (LayerId::Drums).empty());
}

TEST_CASE ("with the inspector folded, the picked note's controls sit under the grid", "[ui][barlab][edits]")
{
    DrumPersonaProcessor proc;
    proc.barLabInspectorOpen = false;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (2);
    CHECK_FALSE (panel.selectionBar().isVisible());
    std::uint16_t kick = 0;
    while (notesAt (panel.grid(), kick, dp::Piece::Kick).empty()) ++kick;
    panel.grid().setPick (dp::ui::BarLabGrid::Pick{ 0, kick, dp::Piece::Kick });
    CHECK (panel.selectionBar().isVisible());
    CHECK (panel.selectionBar().velocity.isEnabled());
    CHECK_FALSE (panel.selectionBar().restore.isEnabled()); // the drummer's note: nothing to give back
}

namespace
{
/** @return the (tick, row) of every note a bar of the view plays, sorted. */
std::vector<std::pair<int, int>> cellsOf (const dp::ui::BarLabGrid& grid, std::size_t view)
{
    std::vector<std::pair<int, int>> out;
    const auto& bar = grid.bars()[view].bar;
    for (const auto* list : { &bar.groove, &bar.locked })
        for (const auto& e : *list) out.push_back ({ (int) e.tick, (int) dp::rowOf (e.piece) });
    std::sort (out.begin(), out.end());
    out.erase (std::unique (out.begin(), out.end()), out.end());
    return out;
}

/** @return the picks of every note of a row in a bar of the view. */
std::vector<dp::ui::BarLabGrid::Pick> rowPicks (const dp::ui::BarLabGrid& grid, std::size_t view, dp::Piece row)
{
    std::vector<dp::ui::BarLabGrid::Pick> out;
    for (int t = 0; t < grid.bars()[view].ticksPerBar; ++t)
        if (grid.noteAt ({ view, (std::uint16_t) t, row }) != nullptr) out.push_back ({ view, (std::uint16_t) t, row });
    return out;
}
} // namespace

TEST_CASE ("in the Bar Lab several notes are picked and changed together, in one undo step", "[ui][barlab][edits][p3]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (2);
    auto& grid = panel.grid();
    const auto hats = rowPicks (grid, 0, dp::Piece::ClosedHat);
    REQUIRE (hats.size() >= 3);
    grid.setPick (hats[0]);
    grid.togglePick (hats[1]);
    grid.togglePick (hats[2]);
    CHECK (grid.selection().size() == 3);
    CHECK (panel.inspector().selectionText().contains ("3"));
    panel.inspector().note.onVelocity (33);
    for (std::size_t i = 0; i < 3; ++i) CHECK (grid.noteAt (hats[i])->velocity == 33);
    proc.undoBarNotes(); // one step takes the three back
    panel.refresh();
    for (std::size_t i = 0; i < 3; ++i) CHECK (grid.noteAt (hats[i])->velocity != 33);
    CHECK_FALSE (proc.canUndoBarNotes());
}

TEST_CASE ("the Bar Lab copies notes and pastes them from another step", "[ui][barlab][edits][p3]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (2);
    auto& grid = panel.grid();
    // Two snare notes added on steps 1 and 3, copied, pasted from step 9: on 9 and 11.
    panel.toggleAt ({ 0, 1, dp::Piece::Snare });
    panel.toggleAt ({ 0, 3, dp::Piece::Snare });
    grid.setPick (dp::ui::BarLabGrid::Pick{ 0, 1, dp::Piece::Snare });
    grid.togglePick ({ 0, 3, dp::Piece::Snare });
    panel.copyNotes();
    // The target: a note on step 9 (a hi-hat there, or the kick on the beat after).
    std::uint16_t nine = 9;
    while (grid.noteAt ({ 0, nine, dp::Piece::ClosedHat }) == nullptr && nine > 0) --nine;
    REQUIRE (grid.noteAt ({ 0, nine, dp::Piece::ClosedHat }) != nullptr);
    grid.setPick (dp::ui::BarLabGrid::Pick{ 0, nine, dp::Piece::ClosedHat });
    panel.pasteNotes();
    REQUIRE (grid.noteAt ({ 0, nine, dp::Piece::Snare }) != nullptr);
    CHECK (grid.noteAt ({ 0, nine, dp::Piece::Snare })->origin == dp::NoteOrigin::Edit);
    CHECK (grid.noteAt ({ 0, (std::uint16_t) (nine + 2), dp::Piece::Snare }) != nullptr);
}

TEST_CASE ("the Bar Lab pastes a bar note for note, and a frozen bar stays through a recompose",
           "[ui][barlab][edits][p3]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (3);
    const auto source = cellsOf (panel.grid(), 0);
    auto click = [&panel] (const char* id) {
        auto* b = dynamic_cast<juce::Button*> (panel.inspector().barCtl.findChildWithID (id));
        REQUIRE (b != nullptr);
        b->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    };
    click ("barlab.copyBar");
    panel.showBar (11); // the chorus
    CHECK (cellsOf (panel.grid(), 0) != source);
    click ("barlab.pasteBar");
    CHECK (cellsOf (panel.grid(), 0) == source);

    // Frozen: a new take of the part changes the other bars, not this one.
    panel.showBar (12);
    click ("barlab.freeze");
    const auto frozen = cellsOf (panel.grid(), 0);
    const auto chorus = *proc.structure_.locate (12);
    for (int take = 0; take < 4; ++take) proc.newPartTake (chorus.part, false);
    panel.refresh();
    CHECK (cellsOf (panel.grid(), 0) == frozen);
}

TEST_CASE ("the Bar Lab shows 2 to 4 bars side by side, picked by a drag on the strip", "[ui][barlab][p3]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1300, 620);
    panel.strip().onPickBars (2, 3);
    CHECK (panel.shownBar() == 2);
    CHECK (panel.shownCount() == 3);
    // An edit on the third bar shown goes to bar 4.
    std::uint16_t empty = 0;
    while (panel.grid().noteAt ({ 2, empty, dp::Piece::Snare }) != nullptr) ++empty;
    panel.toggleAt ({ 2, empty, dp::Piece::Snare });
    CHECK_FALSE (dp::resolveEdits (proc.barEdits (LayerId::Drums), proc.structure_, 4).empty());
    CHECK (dp::resolveEdits (proc.barEdits (LayerId::Drums), proc.structure_, 2).empty());
    // A click on one bar: one bar again.
    panel.strip().onPickBar (6);
    CHECK (panel.shownCount() == 1);
}

TEST_CASE ("the Bar Lab's row menu silences a row in its part and gives it back", "[ui][barlab][edits][p3]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1100, 620);
    panel.showBar (3);
    REQUIRE_FALSE (rowPicks (panel.grid(), 0, dp::Piece::ClosedHat).empty());
    panel.rowAction (dp::Piece::ClosedHat, 2); // silence in its part
    for (const std::uint64_t b : { 2u, 3u, 9u })
    {
        panel.showBar (b);
        CHECK (rowPicks (panel.grid(), 0, dp::Piece::ClosedHat).empty());
    }
    panel.showBar (10); // the chorus plays its hi-hat
    CHECK_FALSE (rowPicks (panel.grid(), 0, dp::Piece::ClosedHat).empty());
    panel.showBar (3);
    panel.rowAction (dp::Piece::ClosedHat, 5); // give it back in its part
    CHECK_FALSE (rowPicks (panel.grid(), 0, dp::Piece::ClosedHat).empty());
    CHECK (proc.barEdits (LayerId::Drums).empty());
}

TEST_CASE ("the Bar Lab draws two bars and a pick of several notes (PNG when DP_UI_SNAPSHOT_DIR is set)",
           "[ui][barlab][snapshot]")
{
    DrumPersonaProcessor proc;
    BarLabPanel panel (proc, nameOf);
    panel.setSize (1280, 680);
    panel.strip().onPickBars (8, 2);
    auto hats = rowPicks (panel.grid(), 1, dp::Piece::ClosedHat);
    hats.resize (std::min<std::size_t> (hats.size(), 3));
    panel.grid().setSelection (hats);
    const auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
    REQUIRE (img.isValid());
    const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (outDir.isNotEmpty())
    {
        juce::File (outDir).createDirectory();
        const auto file = juce::File (outDir).getChildFile ("bar-lab-two-bars.png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
    }
}
