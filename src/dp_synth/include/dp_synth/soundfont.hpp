// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// SoundFont 2 (.sf2) drum kits, read and played with TinySoundFont (MIT, third_party/tinysoundfont).
//
// TinySoundFont never runs on the audio thread. Each hit a pad can play (a file, a bank, a preset,
// a key) is rendered once, off the audio thread, at the board's 48 kHz, at four velocities, held
// through its envelope's attack and then released (a note-off one sample after the strike
// silenced the layers that ramp in). The audio thread only reads those samples back (SampleEngine), so the sound is
// the file's own, note for note.
//
// Loaded files and rendered hits live for the whole process: a voice still ringing after its kit
// changed reads memory that is never freed under it.
// Pure C++, no JUCE.

#include "dp_model/patch.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dp::synth
{

/** One preset of a SoundFont, as an importer lists it. */
struct SoundFontPreset
{
    int bank{ 0 }, preset{ 0 };
    std::string name;
    std::vector<int> keys; // the MIDI keys that have a sample, rising
};

/** What a SoundFont file holds. */
struct SoundFontInfo
{
    std::vector<SoundFontPreset> presets; // in TinySoundFont's order (not always the file's)
    std::string error;                    // empty when the file was read
};

/**
 * Read a SoundFont 2 file's presets, without keeping it.
 * @param bytes the file.
 * @return its presets, or an error.
 */
SoundFontInfo readSoundFont (const std::vector<std::uint8_t>& bytes);

/**
 * The drum kits of a SoundFont: the presets of its first drum bank in the order 128 (General
 * MIDI), 127 (XG), 120 (GS). A file that has its kits in several of these banks (many General
 * MIDI SoundFonts copy them) gives each kit once. A file with none gives every preset.
 * @param info what readSoundFont read.
 * @return the presets to make kits of, in the file's order.
 */
std::vector<SoundFontPreset> drumPresets (const SoundFontInfo& info);

/**
 * Load a SoundFont file into the process library under an id (once: a second call with the same
 * id does nothing). Not for the audio thread.
 * @param id the file's asset id.
 * @param path where it is on disk.
 * @return true when the id is loaded.
 */
bool loadSoundFont (const std::string& id, const std::string& path);

/**
 * @param id a SoundFont asset id.
 * @return whether it is loaded.
 */
bool soundFontLoaded (const std::string& id);

/** One recording of a hit: mono, 48 kHz, kept as 16-bit samples (half the memory of floats). */
struct SampleClip
{
    std::vector<std::int16_t> pcm; // empty: this step of a round robin plays nothing
    float scale{ 0.0f };           // a sample times this is the sound
};

/**
 * The hits of one velocity range. A round robin is in clips: step (the pad's strikes, modulo
 * seqLength) times the random slices, plus the slice a random number falls in.
 */
struct SampleLayer
{
    int hiVel{ 127 };              // plays for velocities up to this (1..127); the layers of a hit rise
    std::vector<SampleClip> clips; // seqLength x slices, step after step
    int seqLength{ 1 };
    std::vector<float> randHi;     // each random slice's upper bound, rising, the last 1; empty: one slice
    // How the velocity sets the level. A SoundFont layer was rendered at `velocity` (0..1): a softer
    // hit is that layer turned down. An SFZ layer (velocity < 0) is played at (v)^(2 veltrack), the
    // SFZ amp_veltrack curve (veltrack = amp_veltrack / 100).
    float velocity{ -1.0f };
    float veltrack{ 1.0f };
};

/** A hit a pad plays: its velocity layers, softest first. */
struct SampleHit
{ std::vector<SampleLayer> layers; };

/**
 * Samples as a clip: 16 bits scaled to their own peak, so a quiet hit keeps its resolution.
 * @param samples the sound at its level (48 kHz, mono).
 * @return the clip; an empty one for silence.
 */
SampleClip toClip (const std::vector<float>& samples);

/**
 * The random number a seed stands for, for a random round robin.
 * @param seed the voice's seed.
 * @return 0 <= r < 1, the same for the same seed.
 */
float sampleRandom (std::uint32_t seed) noexcept;

/**
 * The hit of a key of a loaded SoundFont, rendered on the first request and kept. Not for the
 * audio thread.
 * @param id the file's asset id (loaded).
 * @param bank the preset's bank (128 for General MIDI drums).
 * @param preset the preset number.
 * @param key the MIDI key.
 * @return the hit (stable for the process), or nullptr when the file is not loaded or has no
 *         such preset, or the key is silent.
 */
const SampleHit* soundFontHit (const std::string& id, int bank, int preset, int key);

/** What a SoundFont patch plays. */
struct SampleParams
{
    const SampleHit* hit{ nullptr };
    dp::MacroSet macros;
    float decayStretch{ 1.0f }; // the pad card's Decay over the patch (a sample is only shortened, never lengthened)
    std::uint32_t strike{ 0 };  // the pad's strikes so far: the step of a sequential round robin
};

/**
 * The parameters a SoundFont patch stands for; renders its hit if it is not yet.
 * @param patch a patch of any engine.
 * @return its parameters, or nullopt when it is not a SoundFont patch, its file is not loaded,
 *         or its bank, preset or key is missing or silent.
 */
std::optional<SampleParams> sampleParamsFromPatch (const dp::PatchDef& patch);

/** Plays a rendered hit back. A value type that owns no heap memory (the voice bank copies it). */
class SampleEngine
{
public:
    using Params = SampleParams;

    /**
     * Strike.
     * @param velocity 0..1: the layer whose range holds it, at its level (SampleLayer).
     * @param sampleRate Hz (the board runs every voice at 48 kHz, the rate the hits are rendered at).
     * @param seed picks a random round robin's slice (the same seed, the same clip).
     * @param params the hit, macros and the pad's strike count (a sequential round robin's step).
     */
    void start (float velocity, float sampleRate, std::uint32_t seed, const Params& params);
    float next();
    bool done() const { return done_; }

private:
    const std::int16_t* data_{ nullptr };
    std::size_t size_{ 0 }, pos_{ 0 };
    float gain_{ 1.0f }, fade_{ 1.0f }, fadeStep_{ 1.0f };
    bool done_{ true };
};

} // namespace dp::synth
