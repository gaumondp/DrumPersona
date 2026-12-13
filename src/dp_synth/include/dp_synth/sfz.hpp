// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Reading an SFZ instrument (sfzformat.com): the text that says which sample plays for which key,
// velocity, round robin and controller, and which sounds cut which. DrumPersona reads the part of
// SFZ a drum kit uses; every other opcode or header is reported (SfzInstrument::warnings), never
// silently guessed at.
//
// Headers: <control> <global> <master> <group> <region>, each level's opcodes inherited by the
// regions under it (a region's own winning); <curve> <effect> <midi> <sample> are skipped and
// reported. #define $NAME value and #include "file" (read through the caller) are applied first.
// Comments: // to the end of the line, /* ... */.
//
// Pure C++, no JUCE, no file system.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dp::synth
{

/** How a region is stopped when another region cuts it (off_by). */
enum class SfzOffMode
{
    Fast,   // at once: a 6 ms fade (the SFZ players' fast)
    Normal, // through its release (ampeg_release)
    Time    // over off_time (ARIA)
};

/** A controller range a region plays in (locc / hicc). */
struct SfzCcRange
{ int cc{ 0 }, lo{ 0 }, hi{ 127 }; };

/** One region with the opcodes of its global, master and group applied. Defaults are SFZ's. */
struct SfzRegion
{
    std::string sample; // relative to the .sfz's folder, '/' separators, default_path applied ("*silence": none)
    int loKey{ 0 }, hiKey{ 127 }, keyCenter{ 60 };
    int loVel{ 1 }, hiVel{ 127 };
    int seqLength{ 1 }, seqPosition{ 1 };
    float loRand{ 0.0f }, hiRand{ 1.0f };
    std::int64_t group{ 0 }, offBy{ 0 };
    SfzOffMode offMode{ SfzOffMode::Fast };
    float offTime{ 0.006f };       // s, for SfzOffMode::Time
    float ampegRelease{ 0.001f };  // s
    float volume{ 0.0f };          // dB, the region's (or the level above it)
    float groupVolume{ 0.0f }, masterVolume{ 0.0f }, globalVolume{ 0.0f }; // dB, ARIA, added to volume
    float amplitude{ 100.0f };     // %
    float ampVeltrack{ 100.0f };   // %: at 100 the gain is (velocity / 127)^2
    float pan{ 0.0f };             // -100 .. 100
    float tune{ 0.0f };            // cents
    int transpose{ 0 };            // semitones
    float pitchKeytrack{ 100.0f }; // cents per key away from keyCenter
    std::int64_t offset{ 0 };      // the first sample played
    std::int64_t end{ -2 };        // the last sample played; -2 the file's end, -1 nothing (a silent region)
    std::vector<SfzCcRange> cc;    // all must hold for the region to play
    bool onAttack{ true };         // trigger=attack (the default); release, first, legato: not a strike
    int loChan{ 1 }, hiChan{ 16 }; // the MIDI channels it answers; the internal sound plays it on all
};

/** A parsed instrument. */
struct SfzInstrument
{
    std::vector<SfzRegion> regions;
    std::map<int, int> ccDefaults;     // <control> set_ccN: a controller's value before any is sent (else 0)
    std::vector<std::string> warnings; // what is not played, one line per opcode or header, with its count
    std::string error;                 // not an SFZ instrument at all (no region)
};

/** Reads an #include: a path relative to the instrument's folder, '/' separators -> its text. */
using SfzIncludeReader = std::function<std::optional<std::string> (const std::string& path)>;

/**
 * Read an SFZ instrument.
 * @param text the .sfz file's text.
 * @param include reads the files it includes; none: an #include is reported, not read.
 * @return the instrument.
 */
SfzInstrument parseSfz (const std::string& text, const SfzIncludeReader& include = {});

/**
 * A note name or number as SFZ writes it: 60, c4, C#4, db4, c-1 (c4 = 60).
 * @param s the text.
 * @return the MIDI note 0..127, or nothing.
 */
std::optional<int> sfzNote (const std::string& s);

/**
 * A relative path tidied: '\' to '/', "." and "x/.." removed; leading ".." kept.
 * @param path the path.
 * @return the tidy path, or nothing for an absolute one (/x, C:\x, \\server\x) or an empty one.
 */
std::optional<std::string> sfzRelativePath (const std::string& path);

/**
 * An SFZ file with its samples renamed, every other byte as it was (comments, opcodes, spacing):
 * the way to point an author's .sfz at prepared copies of its samples without rewriting it. A
 * sample= is found as the reader finds it (at the start of an opcode, outside comments); its value
 * runs to the next opcode, header, comment or the end of the line.
 * @param text the .sfz text.
 * @param rename the new value for each sample= value, in the file's order (return it unchanged to keep it).
 * @return the text with the new values.
 */
std::string sfzWithSamples (const std::string& text, const std::function<std::string (const std::string&)>& rename);

/**
 * Where a prepared copy of a sample goes: its path, separators as '/', its extension ".flac".
 * @param sample a sample= value ("OH\\kick_1.wav").
 * @return "OH/kick_1.flac".
 */
std::string sfzPreparedPath (const std::string& sample);

} // namespace dp::synth
