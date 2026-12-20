// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A grid auditioned on its own clock: the real processBlock, the host stopped or playing something
// else (its own tempo, signature and position), and the notes that come out at the loop's times.

#include "PluginProcessor.h"
#include "dp_compose/style_grid.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

namespace
{
constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

/** A host that is stopped, or plays at its own tempo and signature, whatever the loop does. */
struct Host : juce::AudioPlayHead
{
    bool playing = false;
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing);
        p.setPpqPosition (ppq);
        p.setBpm (90.0);                         // the loop runs at its own tempo
        p.setTimeSignature (TimeSignature{ 3, 4 }); // and in its own signature
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 3.0) * 3.0);
        return p;
    }
};

struct Hit
{
    int note;
    long sample; // since the first block
};

/** Run `blocks` blocks and return every note-on (the host moves on when it plays). */
std::vector<Hit> run (DrumPersonaProcessor& proc, Host& host, int blocks, long& sampleNow)
{
    std::vector<Hit> hits;
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), kBlock);
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        for (const auto m : midi)
            if (m.getMessage().isNoteOn())
                hits.push_back ({ m.getMessage().getNoteNumber(), sampleNow + m.samplePosition });
        sampleNow += kBlock;
        if (host.playing) host.ppq += kBlock * 90.0 / 60.0 / kRate;
    }
    return hits;
}

/** A grid with a kick at `kickStep` and a snare in the middle of the bar. */
dp::StyleGrid grid (std::size_t kickStep = 0)
{
    auto g = dp::emptyGrid ({ 4, 4 }, 16);
    g.rows[0].cells[kickStep] = dp::Cell::Always;
    g.rows[1].cells[8] = dp::Cell::Always;
    return g;
}

/** @return true when some hit is within a sample or two of `sample`. */
bool hasHitAt (const std::vector<Hit>& hits, long sample)
{
    for (const auto& h : hits)
        if (std::labs (h.sample - sample) <= 2) return true;
    return false;
}
} // namespace

TEST_CASE ("a grid loops on its own clock with the host stopped: its notes at the loop's times",
           "[gridloop][processor]")
{
    DrumPersonaProcessor proc;
    Host host;
    proc.setPlayHead (&host);
    proc.prepareToPlay (kRate, kBlock);
    REQUIRE_FALSE (proc.gridLoopActive());
    REQUIRE (proc.startGridLoop (grid(), 120.0, {}).isEmpty()); // empty: started
    CHECK (proc.gridLoopActive());

    long now = 0;
    const auto hits = run (proc, host, 562, now); // just under three bars at 120 bpm in 4/4: 287744 of 288000 samples
    // A bar is 96000 samples: the kick on the downbeat, the snare half a bar later.
    for (const long at : { 0L, 48000L, 96000L, 144000L, 192000L, 240000L }) CHECK (hasHitAt (hits, at));
    CHECK (hits.size() == 6); // and nothing else: a grid is only what it holds
    CHECK (hits.front().note != hits[1].note); // the kick and the snare are two pads
    CHECK (hits[0].note == hits[2].note);      // the same pad again, a bar later
    proc.releaseResources();
}

TEST_CASE ("the loop keeps its own tempo and signature while the host plays another", "[gridloop][processor]")
{
    DrumPersonaProcessor proc;
    Host host;
    host.playing = true; // 90 bpm in 3/4, moving
    proc.setPlayHead (&host);
    proc.prepareToPlay (kRate, kBlock);
    REQUIRE (proc.startGridLoop (grid(), 120.0, {}).isEmpty());
    long now = 0;
    const auto hits = run (proc, host, 562, now); // just under three bars: the fourth one starts after
    for (const long at : { 0L, 48000L, 96000L, 144000L, 192000L, 240000L }) CHECK (hasHitAt (hits, at));
    CHECK (hits.size() == 6); // the song does not play meanwhile
    proc.releaseResources();
}

TEST_CASE ("starting another grid replaces the loop; stopping it falls silent with the host stopped",
           "[gridloop][processor]")
{
    DrumPersonaProcessor proc;
    Host host;
    proc.setPlayHead (&host);
    proc.prepareToPlay (kRate, kBlock);
    REQUIRE (proc.startGridLoop (grid(), 120.0, {}).isEmpty());
    long now = 0;
    (void) run (proc, host, 100, now);

    REQUIRE (proc.startGridLoop (grid (4), 120.0, {}).isEmpty()); // the kick a quarter in
    const long restart = now; // the loop starts at its first bar on the next block
    const auto replaced = run (proc, host, 200, now);
    CHECK (hasHitAt (replaced, restart + 24000)); // a quarter note at 120 bpm
    CHECK (hasHitAt (replaced, restart + 48000)); // the snare

    proc.stopGridLoop();
    CHECK_FALSE (proc.gridLoopActive());
    CHECK (run (proc, host, 600, now).empty()); // the host is stopped: nothing plays
    proc.releaseResources();
}

TEST_CASE ("a grid with no note, or a loop at no tempo, does not start", "[gridloop][processor]")
{
    DrumPersonaProcessor proc;
    proc.prepareToPlay (kRate, kBlock);
    CHECK (proc.startGridLoop (dp::emptyGrid ({ 4, 4 }, 16), 120.0, {}).isNotEmpty());
    CHECK_FALSE (proc.gridLoopActive());
    CHECK (proc.startGridLoop (grid(), 0.0, {}).isNotEmpty());
    CHECK_FALSE (proc.gridLoopActive());
    proc.releaseResources();
}
