// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The audio files of an SFZ kit, read with JUCE's own readers: WAV, AIFF, FLAC and Ogg Vorbis,
// the same on every platform (the system's own codecs are not asked). dp_synth calls this through
// setAudioFileReader, off the audio thread, one file at a time.

#include "dp_synth/wav.hpp"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <memory>
#include <optional>
#include <string>

namespace dp::plug
{

/** The extensions of the audio files a kit may hold (an import copies only these). */
inline bool isKitAudioFile (const juce::File& f) { return f.hasFileExtension ("wav;flac;aif;aiff;ogg"); }

/**
 * Unpack an SFZ kit's archive (a catalogue download) into an empty folder. Each entry must be a
 * plain file or folder with a relative path inside the folder (no "..", no absolute path, no
 * link), at most 20,000 entries and 2 GB once unpacked: anything else refuses the whole archive.
 * @param zip the .zip file.
 * @param dest the folder to unpack into (made if missing).
 * @param cancel when set, read before each file: true stops there (a window closing).
 * @return an English sentence when refused or cancelled, empty when unpacked.
 */
inline juce::String extractKitArchive (const juce::File& zip, const juce::File& dest,
                                       const std::atomic<bool>* cancel = nullptr)
{
    juce::ZipFile archive (zip);
    juce::String refused = NEEDS_TRANS ("The kit's archive is not one DrumPersona can unpack safely.");
    constexpr int kMaxEntries = 20000;
    constexpr juce::int64 kMaxBytes = juce::int64 (2) << 30;
    if (archive.getNumEntries() == 0 || archive.getNumEntries() > kMaxEntries) return refused;
    juce::int64 total = 0;
    for (int i = 0; i < archive.getNumEntries(); ++i)
    {
        const auto* e = archive.getEntry (i);
        const auto name = e->filename.replaceCharacter ('\\', '/');
        total += juce::jmax<juce::int64> (0, e->uncompressedSize);
        if (e->isSymbolicLink || name.isEmpty() || name.startsWithChar ('/') || name.contains (":")
            || name.contains ("../") || name == ".." || name.endsWith ("/..") || e->uncompressedSize < 0
            || total > kMaxBytes)
            return refused;
    }
    if (! dest.createDirectory())
        return NEEDS_TRANS ("The kit could not be saved on this computer. Check the free disk space, then try again.");
    for (int i = 0; i < archive.getNumEntries(); ++i)
    {
        if (cancel != nullptr && cancel->load()) return "Cancelled.";
        if (archive.uncompressEntry (i, dest, juce::ZipFile::OverwriteFiles::no, juce::ZipFile::FollowSymlinks::no)
                .failed())
            return refused;
    }
    return {};
}

/**
 * Read an audio file.
 * @param path where it is.
 * @return its audio, or nothing for a file JUCE cannot read or longer than 30 minutes of stereo at 192 kHz.
 */
inline std::optional<dp::synth::DecodedAudio> readAudioFile (const std::string& path)
{
    const juce::File file (juce::String::fromUTF8 (path.c_str()));
    if (! isKitAudioFile (file)) return std::nullopt;
    // A manager of its own each time: nothing outlives the call (or JUCE's shutdown), nothing is
    // shared between threads; registering four formats costs nothing next to decoding a file.
    juce::AudioFormatManager formats;
    formats.registerFormat (new juce::WavAudioFormat(), true);
    formats.registerFormat (new juce::AiffAudioFormat(), false);
    formats.registerFormat (new juce::FlacAudioFormat(), false);
    formats.registerFormat (new juce::OggVorbisAudioFormat(), false);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    constexpr juce::int64 kMaxSamples = juce::int64 (30) * 60 * 192000 * 2;
    if (reader == nullptr || reader->numChannels == 0 || reader->numChannels > 64 || reader->sampleRate <= 0.0
        || reader->lengthInSamples <= 0 || reader->lengthInSamples * (juce::int64) reader->numChannels > kMaxSamples)
        return std::nullopt;
    const int channels = (int) reader->numChannels;
    const int frames = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buffer (channels, frames);
    if (! reader->read (buffer.getArrayOfWritePointers(), channels, 0, frames)) return std::nullopt;
    dp::synth::DecodedAudio out;
    out.sampleRate = (std::uint32_t) juce::roundToInt (reader->sampleRate);
    out.channels = channels;
    out.samples.resize ((std::size_t) frames * (std::size_t) channels);
    for (int c = 0; c < channels; ++c)
    {
        const float* src = buffer.getReadPointer (c);
        for (int i = 0; i < frames; ++i)
            out.samples[(std::size_t) i * (std::size_t) channels + (std::size_t) c] = src[i];
    }
    return out;
}

} // namespace dp::plug
