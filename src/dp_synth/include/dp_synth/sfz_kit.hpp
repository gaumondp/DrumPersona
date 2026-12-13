// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// SFZ kits on disk, as pads play them. A kit is loaded once under an id (its .sfz read, never its
// samples); a pad's hit -- a key, at given controller values -- is made on its first request, off
// the audio thread: the key's regions become velocity layers (SampleLayer), each holding its round
// robin, every clip the regions that sound together mixed to mono at 48 kHz, at the file's level,
// offset, end and pitch. The audio thread only reads those clips back (SampleEngine).
//
// Audio files are read through a reader the caller sets (setAudioFileReader): the plug-in reads
// WAV, FLAC and AIFF with JUCE; without one, WAV only (readWav). A sample is read only when it is
// inside the kit's folder.
//
// Loaded kits and made hits live for the whole process: a voice still ringing after its kit
// changed reads memory that is never freed under it. Pure C++, no JUCE.

#include "dp_model/patch.hpp"
#include "dp_synth/sfz.hpp"
#include "dp_synth/soundfont.hpp"
#include "dp_synth/wav.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dp::synth
{

/** Reads an audio file: a path on disk -> its audio, or nothing. */
using AudioFileReader = std::function<std::optional<DecodedAudio> (const std::string& path)>;

/**
 * How every SFZ kit reads its samples from now on. Not for the audio thread.
 * @param reader the reader; an empty one goes back to WAV only.
 */
void setAudioFileReader (AudioFileReader reader);

/**
 * Read an SFZ kit into the process library under an id (once: a second call with the same id
 * does nothing). Its #include files are read from its folder. Not for the audio thread.
 * @param id the kit's asset id.
 * @param path the .sfz file.
 * @param root the folder the kit's samples must be in (the .sfz's folder, or one above it).
 * @return true when the id is loaded.
 */
bool loadSfz (const std::string& id, const std::string& path, const std::string& root);

/**
 * @param id an SFZ kit id.
 * @return its instrument as read (nullptr when not loaded). Stable for the process.
 */
const SfzInstrument* sfzInstrument (const std::string& id);

/**
 * The hit a key of a loaded kit plays, made on the first request and kept. Not for the audio thread.
 * @param id the kit's id (loaded).
 * @param key the MIDI key.
 * @param cc the controller values the pad plays at (a hi-hat's openness); the file's set_cc else, else 0.
 * @return the hit (stable for the process), or nullptr when the kit is not loaded or the key is silent.
 */
const SampleHit* sfzHit (const std::string& id, int key, const std::map<int, int>& cc = {});

/**
 * What a kit could not play so far: the parser's warnings, then each sample it could not read.
 * @param id the kit's id.
 * @return one line each.
 */
std::vector<std::string> sfzProblems (const std::string& id);

/**
 * Resample sound offline (a windowed sinc, low-passed under the lower of the two rates).
 * @param in the samples.
 * @param ratio input samples per output sample (2: an octave up, half as long), 1/64 to 64.
 * @return the resampled sound; empty for a ratio out of that range.
 */
std::vector<float> resampleOffline (const std::vector<float>& in, double ratio);

/**
 * The parameters an SFZ patch stands for (model: the kit's id; params: key, and ccN for each
 * controller value the pad plays at); makes its hit if it is not yet.
 * @param patch a patch of any engine.
 * @return its parameters, or nullopt when it is not an SFZ patch, its kit is not loaded, a parameter
 *         is unknown, or the key is silent.
 */
std::optional<SampleParams> sampleParamsFromSfzPatch (const dp::PatchDef& patch);

} // namespace dp::synth
