// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_engine/smf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace dp
{
namespace
{
// Big-endian append helpers.
void push_u32_be (std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back (static_cast<std::uint8_t> ((v >> 24) & 0xFF));
    out.push_back (static_cast<std::uint8_t> ((v >> 16) & 0xFF));
    out.push_back (static_cast<std::uint8_t> ((v >> 8) & 0xFF));
    out.push_back (static_cast<std::uint8_t> (v & 0xFF));
}
void push_u16_be (std::vector<std::uint8_t>& out, std::uint16_t v)
{
    out.push_back (static_cast<std::uint8_t> ((v >> 8) & 0xFF));
    out.push_back (static_cast<std::uint8_t> (v & 0xFF));
}

// Variable-length quantity (SMF delta-time).
void write_vlq (std::vector<std::uint8_t>& out, std::uint32_t value)
{
    std::array<std::uint8_t, 5> buffer{};
    std::size_t idx = buffer.size();
    buffer[--idx] = static_cast<std::uint8_t> (value & 0x7F);
    value >>= 7;
    while (value > 0)
    {
        buffer[--idx] = static_cast<std::uint8_t> ((value & 0x7F) | 0x80);
        value >>= 7;
    }
    out.insert (out.end(), buffer.begin() + static_cast<long> (idx), buffer.end());
}

// A note stream flattened into on/off wire events, tick-sorted with note-off
// before note-on at an equal tick (so a re-strike closes the old voice first).
struct Wire
{
    std::uint32_t tick;
    std::uint8_t channel, note, velocity;
    bool on;
};

std::vector<Wire> flatten (const std::vector<NoteEvent>& notes)
{
    std::vector<Wire> wire;
    wire.reserve (notes.size() * 2);
    for (const auto& n : notes)
    {
        wire.push_back ({ n.tick, n.channel, n.note, n.velocity, true });
        // saturating add.
        const std::uint32_t off = (n.tick > 0xFFFFFFFFu - n.duration) ? 0xFFFFFFFFu : n.tick + n.duration;
        wire.push_back ({ off, n.channel, n.note, 0, false });
    }
    std::stable_sort (wire.begin(), wire.end(), [] (const Wire& a, const Wire& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        return a.on < b.on; // false(off)=0 before true(on)=1
    });
    return wire;
}
} // namespace

std::vector<std::uint8_t> writeSmf (const std::vector<NoteEvent>& notes, std::uint16_t ppq, float tempoBpm)
{ return writeSmfWithCc (notes, {}, ppq, tempoBpm); }

std::vector<std::uint8_t> writeSmfWithCc (const std::vector<NoteEvent>& notes, const std::vector<CcEvent>& ccs,
                                          std::uint16_t ppq, float tempoBpm)
{
    SmfTimeline tl;
    tl.tempos = { { 0, tempoBpm } };
    return writeSmfTimed (notes, ccs, ppq, tl);
}

std::vector<std::uint8_t> writeSmfTimed (const std::vector<NoteEvent>& notes, const std::vector<CcEvent>& ccs,
                                         std::uint16_t ppq, const SmfTimeline& timeline)
{
    std::vector<std::uint8_t> out;

    // ----- Header chunk -----
    out.insert (out.end(), { 'M', 'T', 'h', 'd' });
    push_u32_be (out, 6);
    push_u16_be (out, 0); // format 0
    push_u16_be (out, 1); // one track
    push_u16_be (out, ppq);

    // ----- Track body -----
    std::vector<std::uint8_t> track;

    // Merge the timeline metas, note wire events and CCs into one tick-ordered
    // stream. Tie-break by `order`: -2 = time signature, -1 = tempo, 0 =
    // note-off, 1 = CC, 2 = note-on -- the meter and tempo lead their tick, a
    // CC lands after the old note closes but before the new strike.
    struct Item
    {
        std::uint32_t tick;
        int order;
        std::array<std::uint8_t, 7> bytes;
        std::size_t len;
    };
    std::vector<Item> stream;
    const auto wire = flatten (notes);
    stream.reserve (wire.size() + ccs.size() + timeline.tempos.size() + timeline.meters.size() + 1);
    // FF 51 03 tttttt -- microseconds per quarter (SMF 1.0 "Set Tempo").
    const auto tempoItem = [] (std::uint32_t tick, double bpmIn) {
        // 24 bits of microseconds: about 3.58 BPM is the slowest; a tempo that is no number is 120.
        const double bpm = std::isfinite (bpmIn) ? bpmIn : 120.0;
        const auto us =
            static_cast<std::uint32_t> (std::min (16'777'215.0, std::round (60'000'000.0 / std::max (bpm, 1.0))));
        return Item{ tick,
                     -1,
                     { 0xFF, 0x51, 0x03, static_cast<std::uint8_t> ((us >> 16) & 0xFF),
                       static_cast<std::uint8_t> ((us >> 8) & 0xFF), static_cast<std::uint8_t> (us & 0xFF), 0 },
                     6 };
    };
    if (timeline.tempos.empty()) stream.push_back (tempoItem (0, 120.0)); // the spec's default, said aloud
    for (const auto& t : timeline.tempos) stream.push_back (tempoItem (t.tick, t.bpm));
    // FF 58 04 nn dd cc bb: dd = log2(den); cc = MIDI clocks per metronome
    // click -- a quarter (24) in x/4, a dotted quarter (36) in compound x/8
    // (6, 9, 12/8: the spec's own example), else the eighth (12); bb = 8.
    for (const auto& m : timeline.meters)
    {
        std::uint8_t dd = 0;
        while ((1u << dd) < m.den && dd < 7) ++dd;
        const bool compound = m.den == 8 && m.num % 3 == 0 && m.num > 3;
        const std::uint8_t cc = m.den <= 4 ? (std::uint8_t) (24 * 4 / std::max<std::uint8_t> (m.den, 1))
            : compound                     ? (std::uint8_t) (36 * 8 / m.den)
                                           : (std::uint8_t) (96 / m.den);
        stream.push_back ({ m.tick, -2, { 0xFF, 0x58, 0x04, m.num, dd, cc, 8 }, 7 });
    }
    for (const auto& ev : wire)
    {
        const std::uint8_t status = static_cast<std::uint8_t> ((ev.on ? 0x90 : 0x80) | (ev.channel & 0x0F));
        stream.push_back (
            { ev.tick,
              ev.on ? 2 : 0,
              { status, static_cast<std::uint8_t> (ev.note & 0x7F), static_cast<std::uint8_t> (ev.velocity & 0x7F) },
              3 });
    }
    for (const auto& c : ccs)
    {
        const std::uint8_t status = static_cast<std::uint8_t> (0xB0 | (c.channel & 0x0F));
        stream.push_back (
            { c.tick,
              1,
              { status, static_cast<std::uint8_t> (c.cc & 0x7F), static_cast<std::uint8_t> (c.value & 0x7F) },
              3 });
    }
    std::stable_sort (stream.begin(), stream.end(), [] (const Item& a, const Item& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        return a.order < b.order;
    });

    std::uint32_t lastTick = 0;
    for (const auto& it : stream)
    {
        const std::uint32_t delta = it.tick > lastTick ? it.tick - lastTick : 0;
        lastTick = it.tick;
        write_vlq (track, delta);
        track.insert (track.end(), it.bytes.begin(), it.bytes.begin() + (long) it.len);
    }

    // End of track: delta 0, FF 2F 00.
    write_vlq (track, 0);
    track.insert (track.end(), { 0xFF, 0x2F, 0x00 });

    out.insert (out.end(), { 'M', 'T', 'r', 'k' });
    push_u32_be (out, static_cast<std::uint32_t> (track.size()));
    out.insert (out.end(), track.begin(), track.end());
    return out;
}

} // namespace dp
