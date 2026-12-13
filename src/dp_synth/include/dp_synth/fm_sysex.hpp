// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// DX7 system-exclusive files (.syx): a 32-voice bank (a cartridge, 4104 bytes) or a single
// voice (163 bytes), as the DX7, Dexed and most FM synths write them. Each voice becomes an
// FM patch with every DX7 parameter, so the sound plays as in Dexed (the same msfa core).
// A file we did not write is untrusted: it is read with every byte held in range.
// Pure C++, no JUCE; not for the audio thread.

#include "dp_model/patch.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dp::synth
{

/** What a .syx file holds, read. */
struct SysexBank
{
    std::vector<dp::PatchDef> voices; // in the file's order; no id, origin Imported
    int outOfRange{ 0 }; // parameters a damaged or foreign file set out of their DX7 range, held in range
    bool badChecksum{ false }; // the file's checksum is wrong (loaded anyway, as Dexed does)
    std::string error; // empty when voices were found
};

/**
 * Read a DX7 sysex file: every 32-voice bank and single voice it holds.
 * @param bytes the file.
 * @return the voices (their names as on the DX7, trimmed; a kind guessed from the name), or an error.
 */
SysexBank readDx7Sysex (const std::vector<std::uint8_t>& bytes);

/**
 * The kind of pad a voice name suggests ("BD 909" a kick, "HiHat" a hi-hat).
 * @param name a DX7 voice name.
 * @return the kind; Percussion when the name says nothing.
 */
dp::PatchCategory guessCategory (const std::string& name);

} // namespace dp::synth
