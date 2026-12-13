// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// What a hit sounds like, in numbers a test can hold a sound to: how long it
// rings, where its energy sits in the spectrum, its pitch and how it moves, how
// noisy it is, how many bursts it starts with. The shipped-sound checks and the
// fingerprint tool read these; nothing here runs on the audio thread.
// Pure C++, no JUCE.

#include "dp_synth/voice.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dp::synth
{

/** The numbers of one hit. Frequencies in Hz, times in seconds, shares 0..1. */
struct SoundMeasure
{
    float peak{ 0.0f };       // the largest |sample|
    float rmsDb{
        -200.0f
    };   // the energy of the whole sound, 20 Hz .. 16 kHz, in dB (per second of signal: the same at any rate)
    float length{ 0.0f };     // until its 5 ms level stays under -40 dB of the peak
    float attack{ 0.0f };     // when it first reaches 90 % of the peak
    float centroid{
        0.0f
    };   // the spectrum's centre of gravity over the first 100 ms (20 Hz .. 16 kHz, as all the shares)
    float lowShare{ 0.0f };   // power under 1 kHz, first 100 ms
    float bodyShare{ 0.0f };  // power from 100 to 400 Hz (a drum's shell), first 100 ms
    float highShare{ 0.0f };  // power over 5 kHz, first 100 ms
    float upperDb{ -200.0f }; // the power over 2 kHz in the first 100 ms, in dB (brightness, not a share)
    float flatness{ 0.0f };   // noise near 1, a few sine partials near 0 (first ~256 ms, 200 Hz..16 kHz)
    float pitch{ 0.0f };      // the strongest partial from 30 Hz to 1.5 kHz, 20 to 120 ms
    float earlyPitch{ 0.0f }; // the same over the first 30 ms
    int bursts{ 0 };          // separate onsets in the first 60 ms (a clap has several)
    float tailEnd{ 0.0f };    // the largest |sample| of the last 1 ms: a sound cut short clicks
    float attackUpperShare{ 0.0f }; // power over 2 kHz in the first 10 ms, 20 Hz .. 16 kHz: the stick's click
};

/** A peak of a spectrum. */
struct Partial
{
    float freq{ 0.0f }; // Hz
    float db{ 0.0f };   // against the strongest peak (0 for it, below 0 for the others)
};

/**
 * The partials of a stretch of a hit: the local maxima of its spectrum from 30 Hz to 2 kHz within
 * `rangeDb` of the strongest, at least 3 % apart.
 * @param hit the samples.
 * @param sampleRate Hz.
 * @param fromSec where the stretch starts.
 * @param toSec where it ends.
 * @param rangeDb how far under the strongest a peak still counts.
 * @return the partials, from the lowest up.
 */
std::vector<Partial> partialsOf (const std::vector<float>& hit, float sampleRate, float fromSec, float toSec,
                                 float rangeDb);

/**
 * The strongest partial from 30 Hz to 1.5 kHz in a stretch of a hit (as SoundMeasure::pitch reads it).
 * @param hit the samples.
 * @param sampleRate Hz.
 * @param fromSec where the stretch starts.
 * @param toSec where it ends.
 * @return Hz, 0 when the stretch is shorter than 10 ms.
 */
float strongestPartial (const std::vector<float>& hit, float sampleRate, float fromSec, float toSec);

/**
 * Play one hit of a voice to its end.
 * @param params the voice (any engine).
 * @param velocity 0..1.
 * @param sampleRate Hz.
 * @param seed the voice's noise seed.
 * @param maxSeconds the longest it may ring before it is cut (a test's guard).
 * @return the samples.
 */
std::vector<float> renderHit (const VoiceParams& params, float velocity, float sampleRate, std::uint32_t seed = 1,
                              float maxSeconds = 10.0f);

/**
 * Measure a hit.
 * @param hit the samples.
 * @param sampleRate Hz.
 * @return its numbers (all 0 for an empty hit).
 */
SoundMeasure measure (const std::vector<float>& hit, float sampleRate);

/** One line of the fingerprint file: a patch id, its name and its numbers at velocity 1, 48 kHz. */
struct Fingerprint
{
    std::string id, name;
    SoundMeasure m;
};

/**
 * The fingerprint file's text: a header, then one line per patch.
 * @param prints the fingerprints, in the order to write.
 * @return the text.
 */
std::string fingerprintsToText (const std::vector<Fingerprint>& prints);

/**
 * Read a fingerprint file. Lines that do not parse are skipped.
 * @param text what fingerprintsToText wrote.
 * @return the fingerprints.
 */
std::vector<Fingerprint> fingerprintsFromText (const std::string& text);

/**
 * How a sound drifted from its fingerprint beyond the tolerances (peak 1 dB, length and
 * centroid 10 %, pitch 3 %, flatness 0.05, bursts exactly).
 * @param was the fingerprint.
 * @param now the sound as it measures today.
 * @return one line per number that moved too far; empty when the sound is unchanged.
 */
std::vector<std::string> fingerprintDrift (const SoundMeasure& was, const SoundMeasure& now);

} // namespace dp::synth
