// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Standard MIDI File (format 0) writer -- the .mid export: VLQ
// delta-times, a tempo
// meta event, the note stream (note-off before note-on at equal tick so a
// re-strike closes the old voice), and an end-of-track event. No sound, pure
// bytes.

#include "dp_engine/bridge.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dp
{

// A control-change event (absolute tick, channel 0-based, cc number, value).
struct CcEvent
{
    std::uint32_t tick{ 0 };
    std::uint8_t channel{ 0 };
    std::uint8_t cc{ 0 };
    std::uint8_t value{ 0 };
};

// Serialize a note stream to a format-0 SMF byte buffer. `ppq` is the division
// (pulses per quarter note); `tempoBpm` fills the tempo meta event.
std::vector<std::uint8_t> writeSmf (const std::vector<NoteEvent>& notes, std::uint16_t ppq, float tempoBpm);

// Like writeSmf but also writes CC events (e.g. continuous hi-hat openness on
// CC #4). At an equal tick a CC is ordered BEFORE note-ons so a
// sampler reads the new position before the strike.
std::vector<std::uint8_t> writeSmfWithCc (const std::vector<NoteEvent>& notes, const std::vector<CcEvent>& ccs,
                                          std::uint16_t ppq, float tempoBpm);

// The song's tempo and meter changes, at absolute MIDI ticks (SMF 1.0: "All
// MIDI Files should specify tempo and time signature"; in format 0 the changes
// sit in the one track, at their position).
struct SmfTimeline
{
    struct Tempo
    {
        std::uint32_t tick{ 0 };
        double bpm{ 120.0 };
    };
    struct Meter
    {
        std::uint32_t tick{ 0 };
        std::uint8_t num{ 4 }, den{ 4 };
    };
    std::vector<Tempo> tempos;  // FF 51 03 (microseconds per quarter)
    std::vector<Meter> meters;  // FF 58 04 nn dd cc bb
};

/**
 * A format-0 SMF with the full tempo + meter timeline. At an equal tick the
 * meta events come first, then note-offs, CCs, note-ons.
 * @param notes the note stream.
 * @param ccs control changes (e.g. hi-hat openness).
 * @param ppq the division (pulses per quarter).
 * @param timeline every tempo and meter change (empty tempos = 120 BPM).
 * @return the file bytes.
 */
std::vector<std::uint8_t> writeSmfTimed (const std::vector<NoteEvent>& notes, const std::vector<CcEvent>& ccs,
                                         std::uint16_t ppq, const SmfTimeline& timeline);

} // namespace dp
