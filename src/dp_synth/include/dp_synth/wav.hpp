// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// WAV files: written as 16-bit mono PCM (the form a person can listen to), read in the forms
// sample libraries use (PCM 8, 16, 24 or 32 bits, float 32 or 64, plain or extensible header).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <ostream>
#include <vector>

namespace dp::synth
{

/** Decoded audio: interleaved -1..1 floats. */
struct DecodedAudio
{
    std::uint32_t sampleRate{ 0 };
    int channels{ 0 };
    std::vector<float> samples; // frame after frame, a sample per channel
    /** @return the number of frames. */
    std::size_t frames() const { return channels > 0 ? samples.size() / (std::size_t) channels : 0; }
};

/**
 * Read a WAV file. A truncated data chunk gives the whole frames that are there.
 * @param bytes the file.
 * @return its audio, or nothing for a file that is not a WAV of a form listed above.
 */
inline std::optional<DecodedAudio> readWav (const std::vector<std::uint8_t>& bytes)
{
    const auto u16 = [&bytes] (std::size_t at) {
        return (std::uint32_t) bytes[at] | ((std::uint32_t) bytes[at + 1] << 8);
    };
    const auto u32 = [&] (std::size_t at) {
        return u16 (at) | (u16 (at + 2) << 16);
    };
    if (bytes.size() < 12 || std::memcmp (bytes.data(), "RIFF", 4) != 0
        || std::memcmp (bytes.data() + 8, "WAVE", 4) != 0)
        return std::nullopt;
    std::uint32_t tag = 0, channels = 0, rate = 0, bits = 0;
    bool haveFormat = false;
    for (std::size_t at = 12; at + 8 <= bytes.size();)
    {
        const std::uint32_t size = u32 (at + 4);
        const std::size_t body = at + 8;
        if (std::memcmp (bytes.data() + at, "fmt ", 4) == 0 && size >= 16 && body + 16 <= bytes.size())
        {
            tag = u16 (body);
            channels = u16 (body + 2);
            rate = u32 (body + 4);
            bits = u16 (body + 14);
            if (tag == 0xFFFE && size >= 40 && body + 26 <= bytes.size()) tag = u16 (body + 24); // the sub-format
            haveFormat = true;
        }
        else if (std::memcmp (bytes.data() + at, "data", 4) == 0 && haveFormat)
        {
            const bool pcm = tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
            const bool flt = tag == 3 && (bits == 32 || bits == 64);
            if ((! pcm && ! flt) || channels == 0 || channels > 64 || rate == 0) return std::nullopt;
            const std::size_t width = bits / 8;
            const std::size_t have = std::min<std::size_t> (size, bytes.size() - body);
            const std::size_t count = have / (width * channels) * channels;
            DecodedAudio out;
            out.sampleRate = rate;
            out.channels = (int) channels;
            out.samples.resize (count);
            for (std::size_t i = 0; i < count; ++i)
            {
                const std::uint8_t* p = bytes.data() + body + i * width;
                float v = 0.0f;
                if (flt && bits == 32)
                    std::memcpy (&v, p, 4);
                else if (flt)
                {
                    double d = 0.0;
                    std::memcpy (&d, p, 8);
                    v = (float) d;
                }
                else if (bits == 8)
                    v = ((float) p[0] - 128.0f) / 128.0f; // 8-bit WAV is unsigned
                else
                {
                    std::uint32_t raw = 0;
                    for (std::size_t b = 0; b < width; ++b) raw |= (std::uint32_t) p[b] << (8 * b);
                    raw <<= 32 - bits; // to the top of 32 bits: the sign lands where it belongs
                    std::int32_t s = 0;
                    std::memcpy (&s, &raw, 4);
                    v = (float) ((double) s / 2147483648.0);
                }
                out.samples[i] = std::isfinite (v) ? v : 0.0f;
            }
            return out;
        }
        at = body + size + (size & 1); // chunks are padded to an even size
    }
    return std::nullopt;
}

/**
 * Write mono samples as a 16-bit PCM WAV (44-byte header, little-endian).
 * Samples past full scale hold at the largest value; they do not wrap.
 * @param out the stream, opened in binary mode.
 * @param samples -1..1 floats.
 * @param sampleRate Hz.
 */
inline void writeWav16 (std::ostream& out, const std::vector<float>& samples, std::uint32_t sampleRate)
{
    const auto put32 = [&out] (std::uint32_t v) {
        const char b[4] = { (char) (v & 255), (char) ((v >> 8) & 255), (char) ((v >> 16) & 255),
                            (char) ((v >> 24) & 255) };
        out.write (b, 4);
    };
    const auto put16 = [&out] (std::uint16_t v) {
        const char b[2] = { (char) (v & 255), (char) ((v >> 8) & 255) };
        out.write (b, 2);
    };
    const std::uint32_t dataBytes = static_cast<std::uint32_t> (samples.size() * 2);
    out.write ("RIFF", 4);
    put32 (36 + dataBytes);
    out.write ("WAVEfmt ", 8);
    put32 (16);
    put16 (1); // PCM
    put16 (1); // mono
    put32 (sampleRate);
    put32 (sampleRate * 2);
    put16 (2);  // bytes per frame
    put16 (16); // bits per sample
    out.write ("data", 4);
    put32 (dataBytes);
    for (float v : samples)
    {
        const float scaled = std::floor (v * 32768.0f + 0.5f);
        put16 (
            static_cast<std::uint16_t> (static_cast<std::int16_t> (std::min (32767.0f, std::max (-32768.0f, scaled)))));
    }
}

} // namespace dp::synth
