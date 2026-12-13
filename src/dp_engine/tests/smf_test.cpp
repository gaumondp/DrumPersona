// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "dp_engine/smf.hpp"

using namespace dp;

namespace
{
std::vector<NoteEvent> demoStream()
{
    // Kick, snare, kick on channel 9 (0-based) at a 960 ppq grid.
    return {
        { 0, 9, 36, 100, 60 },
        { 480, 9, 38, 110, 60 },
        { 960, 9, 36, 100, 60 },
    };
}
} // namespace

TEST_CASE ("SMF starts with a valid format-0 header", "[smf]")
{
    auto b = writeSmf (demoStream(), 960, 120.0f);
    REQUIRE (b.size() > 14);
    // MThd, length 6, format 0, 1 track, division 960.
    REQUIRE ((b[0] == 'M' && b[1] == 'T' && b[2] == 'h' && b[3] == 'd'));
    REQUIRE ((b[4] == 0 && b[5] == 0 && b[6] == 0 && b[7] == 6));
    REQUIRE ((b[8] == 0 && b[9] == 0));           // format 0
    REQUIRE ((b[10] == 0 && b[11] == 1));         // one track
    REQUIRE ((b[12] == (960 >> 8) && b[13] == (960 & 0xFF)));
}

TEST_CASE ("SMF track carries tempo then note events and an EOT", "[smf]")
{
    auto b = writeSmf (demoStream(), 960, 120.0f);
    // Find the MTrk chunk.
    std::size_t p = 14;
    REQUIRE ((b[p] == 'M' && b[p + 1] == 'T' && b[p + 2] == 'r' && b[p + 3] == 'k'));
    p += 8; // skip MTrk + 4-byte length

    // First event: delta 0, tempo meta FF 51 03 + 3 bytes. 120 bpm = 500000 us.
    REQUIRE (b[p] == 0x00);           // delta
    REQUIRE (b[p + 1] == 0xFF);
    REQUIRE (b[p + 2] == 0x51);
    REQUIRE (b[p + 3] == 0x03);
    const std::uint32_t us = (std::uint32_t (b[p + 4]) << 16) | (std::uint32_t (b[p + 5]) << 8) | b[p + 6];
    REQUIRE (us == 500000u);

    // The stream must end with the end-of-track meta FF 2F 00.
    REQUIRE (b[b.size() - 3] == 0xFF);
    REQUIRE (b[b.size() - 2] == 0x2F);
    REQUIRE (b[b.size() - 1] == 0x00);
}

TEST_CASE ("note-off precedes note-on at an equal tick", "[smf]")
{
    // Two notes on the same channel/note: one ending exactly where another
    // starts. The off must be emitted before the on (delta 0 between them).
    std::vector<NoteEvent> s{
        { 0, 9, 36, 100, 480 },  // off at 480
        { 480, 9, 36, 100, 480 },  // on at 480
    };
    auto b = writeSmf (s, 480, 120.0f);
    // The byte stream must contain a 0x80 (note-off) status before the second
    // 0x90 (note-on) for note 36. Scan the track for the order.
    int offIdx = -1, secondOnIdx = -1, onCount = 0;
    for (std::size_t i = 14; i + 2 < b.size(); ++i)
    {
        if ((b[i] & 0xF0) == 0x80 && b[i + 1] == 36 && offIdx < 0) offIdx = (int) i;
        if ((b[i] & 0xF0) == 0x90 && b[i + 1] == 36)
        {
            if (++onCount == 2) secondOnIdx = (int) i;
        }
    }
    REQUIRE (offIdx >= 0);
    REQUIRE (secondOnIdx >= 0);
    REQUIRE (offIdx < secondOnIdx); // the voice closes before it re-strikes
}

TEST_CASE ("writeSmfWithCc places the CC before the note-on at an equal tick", "[smf]")
{
    std::vector<NoteEvent> notes{ { 480, 9, 42, 100, 60 } }; // closed hat at tick 480
    std::vector<CcEvent> ccs{ { 480, 9, 4, 32 } };           // CC4 openness, same tick
    auto b = writeSmfWithCc (notes, ccs, 480, 120.0f);
    // Scan the track: the CC status (0xB9) must appear before the note-on (0x99).
    int ccIdx = -1, onIdx = -1;
    for (std::size_t i = 14; i + 1 < b.size(); ++i)
    {
        if (b[i] == 0xB9 && b[i + 1] == 4 && ccIdx < 0) ccIdx = (int) i;
        if (b[i] == 0x99 && b[i + 1] == 42 && onIdx < 0) onIdx = (int) i;
    }
    REQUIRE (ccIdx >= 0);
    REQUIRE (onIdx >= 0);
    REQUIRE (ccIdx < onIdx);
}

namespace
{
// Meta events of a format-0 SMF: (absolute tick, type, data bytes).
struct Meta
{
    std::uint32_t tick;
    std::uint8_t type;
    std::vector<std::uint8_t> data;
};
std::vector<Meta> metaEvents (const std::vector<std::uint8_t>& b)
{
    std::vector<Meta> out;
    std::size_t p = 14 + 8; // MThd (14) + "MTrk" + length
    std::uint32_t tick = 0;
    const auto vlq = [&] {
        std::uint32_t v = 0;
        while (p < b.size())
        {
            const auto c = b[p++];
            v = (v << 7) | (c & 0x7F);
            if (! (c & 0x80)) break;
        }
        return v;
    };
    while (p < b.size())
    {
        tick += vlq();
        const auto status = b[p++];
        if (status == 0xFF)
        {
            const auto type = b[p++];
            const auto len = vlq();
            out.push_back (
                { tick, type, std::vector<std::uint8_t> (b.begin() + (long) p, b.begin() + (long) (p + len)) });
            p += len;
            if (type == 0x2F) break;
        }
        else
            p += 2; // note on/off, CC: two data bytes
    }
    return out;
}
} // namespace

TEST_CASE ("SMF writes a tempo and a time signature at every change", "[smf][timeline]")
{
    // 2 bars 4/4 at 120 (3840 ticks @960), then 6/8 at 90, then 7/8 at 140.
    SmfTimeline tl;
    tl.tempos = { { 0, 120.0 }, { 7680, 90.0 }, { 7680 + 2880, 140.0 } };
    tl.meters = { { 0, 4, 4 }, { 7680, 6, 8 }, { 7680 + 2880, 7, 8 } };
    const auto b = writeSmfTimed (demoStream(), {}, 960, tl);
    std::vector<Meta> tempos, sigs;
    for (const auto& m : metaEvents (b))
    {
        if (m.type == 0x51) tempos.push_back (m);
        if (m.type == 0x58) sigs.push_back (m);
    }
    REQUIRE (tempos.size() == 3);
    REQUIRE (sigs.size() == 3);
    // FF 51 03 tttttt: microseconds per quarter (SMF 1.0 "Set Tempo").
    CHECK (tempos[0].data == std::vector<std::uint8_t>{ 0x07, 0xA1, 0x20 }); // 500000 = 120 BPM
    CHECK (tempos[1].tick == 7680);
    CHECK (((tempos[1].data[0] << 16) | (tempos[1].data[1] << 8) | tempos[1].data[2]) == 666667); // 90 BPM
    // FF 58 04 nn dd cc bb: dd = log2(den); cc = clocks per click (a quarter =
    // 24, a dotted quarter = 36 in compound time: the spec's own 6/8 example
    // is FF 58 04 06 03 24 08); bb = 8 notated 32nds per quarter.
    CHECK (sigs[0].data == std::vector<std::uint8_t>{ 4, 2, 24, 8 });
    CHECK (sigs[1].tick == 7680);
    CHECK (sigs[1].data == std::vector<std::uint8_t>{ 6, 3, 36, 8 });
    CHECK (sigs[2].data == std::vector<std::uint8_t>{ 7, 3, 12, 8 }); // odd x/8: the eighth clicks
    // Both metas lead their tick, before any note there.
    CHECK (metaEvents (b).front().tick == 0);
}

TEST_CASE ("an SMF tempo too slow for its 24 bits, or not a number, is written in range", "[smf][timeline]")
{
    SmfTimeline tl;
    tl.tempos = { { 0, 2.0 }, { 960, std::nan ("") } };
    const auto b = writeSmfTimed (demoStream(), {}, 960, tl);
    std::vector<std::uint32_t> us;
    for (const auto& m : metaEvents (b))
        if (m.type == 0x51) us.push_back ((std::uint32_t) ((m.data[0] << 16) | (m.data[1] << 8) | m.data[2]));
    REQUIRE (us.size() == 2);
    CHECK (us[0] == 0xFFFFFF);  // the slowest it can say (about 3.6 BPM), not 30,000,000 cut to 24 bits
    CHECK (us[1] == 500000);    // a tempo that is no number: the spec's default, 120
}
