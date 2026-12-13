// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_rt/emit.hpp"
#include "dp_rt/export_timeline.hpp"

#include <memory>

using namespace dp;

TEST_CASE ("the export lays each bar in its meter and tempo", "[export][timemap]")
{
    // Learned: 2 bars 4/4 at 120, then 7/8 at 140 from bar 2.
    auto map = std::make_unique<TimeMap>();
    map->observe (0.0, 0, 4, 4, 0.0, 120.0, 1.0);
    map->observe (8.0, 2, 7, 8, 8.0, 140.0, 1.0);
    StyleDef st;
    st.subdivision = 16;
    const auto tl = exportTimeline (map.get(), st, 0, 4, 4, 4, 120.0, 960);
    REQUIRE (tl.bars.size() == 4);
    CHECK (tl.bars[1].startTick == 3840);
    CHECK (tl.bars[2].startTick == 7680);
    CHECK (tl.bars[2].midiTicksPerBar == 3360); // 3.5 quarters
    CHECK (tl.bars[3].startTick == 7680 + 3360);
    CHECK (tl.bars[2].ticksPerBar == 14);
    CHECK (tl.bars[2].bpm == 140.0);
    REQUIRE (tl.smf.meters.size() == 2);
    CHECK (tl.smf.meters[1].tick == 7680);
    CHECK ((tl.smf.meters[1].num == 7 && tl.smf.meters[1].den == 8));
    REQUIRE (tl.smf.tempos.size() == 2);
    CHECK (tl.smf.tempos[1].tick == 7680);
    CHECK (tl.smf.tempos[1].bpm == 140.0);

    // A hit lands on its own bar's start, at that bar's tempo.
    Event e;
    e.tick = 7; // half a 7/8 bar
    const auto& b = tl.bars[2];
    CHECK (midiTickAt (e, b.startTick, b.ticksPerBar, b.midiTicksPerBar, 960, b.msPerQuarter) == 7680 + 1680);

    // An export from bar 3: starts at tick 0, in 7/8 at 140.
    const auto later = exportTimeline (map.get(), st, 3, 4, 4, 4, 120.0, 960);
    CHECK (later.bars[0].startTick == 0);
    CHECK ((later.smf.meters.front().num == 7 && later.smf.tempos.front().bpm == 140.0));
}

TEST_CASE ("with nothing learned the export uses the defaults", "[export][timemap]")
{
    StyleDef st;
    st.subdivision = 12;
    const auto tl = exportTimeline (nullptr, st, 0, 2, 7, 8, 100.0, 960);
    REQUIRE (tl.bars.size() == 2);
    CHECK (tl.bars[1].startTick == 3360);
    CHECK (tl.bars[0].ticksPerBar == 21); // 12 has no exact 7/8 grid: playback's 24
    REQUIRE (tl.smf.meters.size() == 1);
    CHECK (tl.smf.tempos.front().bpm == 100.0);
}

TEST_CASE ("the .mid note stream: groove and locked notes, through kit and bridge, a hat's openness CC first",
           "[export][midi]")
{
    StyleDef st;
    st.subdivision = 16;
    const auto tl = exportTimeline (nullptr, st, 0, 2, 4, 4, 120.0, 960);
    KitDef kit;
    kit.pieces = { { Piece::Kick, 36 }, { Piece::ClosedHat, 42 } };
    BridgeDef bridge;
    bridge.channel = 10;
    bridge.noteMap = { { 36, 35 } }; // the sampler's kick sits on 35
    bridge.hihatUseCc = true;
    std::vector<Bar> bars (2);
    Event kick;
    kick.tick = 0;
    kick.piece = Piece::Kick;
    kick.velocity = 100;
    Event hat = kick;
    hat.tick = 4;
    hat.piece = Piece::ClosedHat;
    Event snare = kick; // not in the kit: no note
    snare.piece = Piece::Snare;
    bars[0].groove = { kick, hat, snare };
    bars[1].locked = { kick }; // a locked edit plays and exports too
    const auto s = midiStream (bars, tl, kit, bridge);
    REQUIRE (s.notes.size() == 3);
    CHECK (s.notes[0].note == 35);
    CHECK (s.notes[0].channel == 9);
    CHECK (s.notes[1].tick == 960); // the hat on beat 2
    CHECK (s.notes[2].tick == 3840); // the locked kick, bar 2
    REQUIRE (s.ccs.size() == 1);
    CHECK (s.ccs[0].tick == 960);

    // A pad on an output with its own MIDI channel exports on it, as it plays; the others on the bridge's.
    PieceChannels channels{};
    channels[(std::size_t) Piece::ClosedHat] = 5;
    const auto routed = midiStream (bars, tl, kit, bridge, &channels);
    REQUIRE (routed.notes.size() == 3);
    CHECK (routed.notes[0].channel == 9);
    CHECK (routed.notes[1].channel == 4);
    CHECK (routed.ccs[0].channel == 4); // its openness CC with it
}
