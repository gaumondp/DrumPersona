// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A 16-bit mono WAV file, written so a person can listen to a sound.

#include "dp_synth/wav.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::uint32_t le32 (const std::string& s, std::size_t at)
{
    return (std::uint8_t) s[at] | ((std::uint8_t) s[at + 1] << 8) | ((std::uint8_t) s[at + 2] << 16)
        | ((std::uint32_t) (std::uint8_t) s[at + 3] << 24);
}
std::int16_t sample (const std::string& s, std::size_t index)
{ return (std::int16_t) ((std::uint8_t) s[44 + 2 * index] | ((std::uint8_t) s[45 + 2 * index] << 8)); }
} // namespace

TEST_CASE ("a WAV has the canonical 44-byte header and the right lengths", "[wav]")
{
    std::ostringstream out;
    dp::synth::writeWav16 (out, { 0.0f, 0.5f, -0.5f }, 48000);
    const auto s = out.str();

    REQUIRE (s.size() == 44 + 3 * 2);
    CHECK (s.substr (0, 4) == "RIFF");
    CHECK (le32 (s, 4) == 36 + 6); // file size - 8
    CHECK (s.substr (8, 8) == "WAVEfmt ");
    CHECK (le32 (s, 16) == 16);    // PCM format chunk
    CHECK (le32 (s, 24) == 48000); // sample rate
    CHECK (le32 (s, 28) == 96000); // bytes per second
    CHECK (s.substr (36, 4) == "data");
    CHECK (le32 (s, 40) == 6);
}

TEST_CASE ("samples are scaled to 16 bits and never wrap past full scale", "[wav]")
{
    std::ostringstream out;
    dp::synth::writeWav16 (out, { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 3.0f, -3.0f }, 44100);
    const auto s = out.str();
    CHECK (sample (s, 0) == 0);
    CHECK (sample (s, 1) == 16384); // 0.5 * 32768
    CHECK (sample (s, 2) == -16384);
    CHECK (sample (s, 3) == 32767); // 1.0 clips to the largest value, not -32768
    CHECK (sample (s, 4) == -32768);
    CHECK (sample (s, 5) == 32767); // beyond full scale holds, it does not wrap
    CHECK (sample (s, 6) == -32768);
}

namespace
{
/**
 * A WAV file built by hand: its format chunk (format tag, channels, rate, bits) and its data bytes.
 * @param tag 1 PCM, 3 float, 0xFFFE extensible (its sub-format then says PCM or float).
 * @param channels the channel count.
 * @param rate Hz.
 * @param bits bits per sample.
 * @param data the frames, little-endian.
 * @param subFormat for 0xFFFE: 1 PCM or 3 float.
 * @return the file's bytes, with a chunk the reader must skip before the data.
 */
std::vector<std::uint8_t> wavFile (std::uint16_t tag, std::uint16_t channels, std::uint32_t rate, std::uint16_t bits,
                                   const std::vector<std::uint8_t>& data, std::uint16_t subFormat = 1)
{
    std::vector<std::uint8_t> f;
    const auto put = [&f] (std::uint32_t v, int n) {
        for (int i = 0; i < n; ++i) f.push_back ((std::uint8_t) ((v >> (8 * i)) & 255));
    };
    const auto tagStr = [&f] (const char* s) {
        f.insert (f.end(), s, s + 4);
    };
    tagStr ("RIFF");
    put (0, 4); // the size, set below
    tagStr ("WAVE");
    tagStr ("fmt ");
    const bool ext = tag == 0xFFFE;
    put (ext ? 40 : 16, 4);
    put (tag, 2);
    put (channels, 2);
    put (rate, 4);
    put (rate * channels * bits / 8, 4);
    put (channels * bits / 8, 2);
    put (bits, 2);
    if (ext)
    {
        put (22, 2);   // cbSize
        put (bits, 2); // valid bits
        put (0, 4);    // channel mask
        put (subFormat, 2);
        const std::uint8_t guid[14] = { 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80,
                                        0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
        f.insert (f.end(), guid, guid + 14);
    }
    tagStr ("LIST"); // a chunk of no interest, odd-sized (padded)
    put (3, 4);
    f.insert (f.end(), { 'a', 'b', 'c', 0 });
    tagStr ("data");
    put ((std::uint32_t) data.size(), 4);
    f.insert (f.end(), data.begin(), data.end());
    const auto size = (std::uint32_t) f.size() - 8;
    for (int i = 0; i < 4; ++i) f[4 + (std::size_t) i] = (std::uint8_t) ((size >> (8 * i)) & 255);
    return f;
}
} // namespace

TEST_CASE ("a WAV written here reads back, sample for sample", "[wav]")
{
    std::ostringstream out;
    dp::synth::writeWav16 (out, { 0.0f, 0.5f, -0.5f, -1.0f }, 44100);
    const auto s = out.str();
    const auto a = dp::synth::readWav (std::vector<std::uint8_t> (s.begin(), s.end()));
    REQUIRE (a.has_value());
    CHECK (a->sampleRate == 44100);
    CHECK (a->channels == 1);
    REQUIRE (a->frames() == 4);
    CHECK (a->samples == std::vector<float>{ 0.0f, 0.5f, -0.5f, -1.0f });
}

TEST_CASE ("a WAV of 24-bit stereo, 32-bit float or the extensible header reads as floats", "[wav]")
{
    // 24-bit stereo: left 0.5, right -0.25, one frame.
    const auto pcm24 = dp::synth::readWav (wavFile (1, 2, 48000, 24, { 0x00, 0x00, 0x40, 0x00, 0x00, 0xE0 }));
    REQUIRE (pcm24.has_value());
    CHECK (pcm24->channels == 2);
    CHECK (pcm24->samples == std::vector<float>{ 0.5f, -0.25f });

    // 32-bit float behind WAVE_FORMAT_EXTENSIBLE: 0.75.
    std::vector<std::uint8_t> f32 (4);
    const float v = 0.75f;
    std::memcpy (f32.data(), &v, 4);
    const auto ext = dp::synth::readWav (wavFile (0xFFFE, 1, 96000, 32, f32, 3));
    REQUIRE (ext.has_value());
    CHECK (ext->sampleRate == 96000);
    CHECK (ext->samples == std::vector<float>{ 0.75f });

    // 8-bit is unsigned: 0x80 is silence, 0xC0 is +0.5.
    const auto u8 = dp::synth::readWav (wavFile (1, 1, 22050, 8, { 0x80, 0xC0 }));
    REQUIRE (u8.has_value());
    CHECK (u8->samples == std::vector<float>{ 0.0f, 0.5f });
}

TEST_CASE ("anything that is not a WAV the reader understands is refused, never guessed", "[wav]")
{
    CHECK_FALSE (dp::synth::readWav ({}).has_value());
    CHECK_FALSE (dp::synth::readWav ({ 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'A', 'V', 'I', ' ' }).has_value());
    CHECK_FALSE (dp::synth::readWav (wavFile (2, 1, 44100, 4, { 1, 2 })).has_value()); // ADPCM
    CHECK_FALSE (dp::synth::readWav (wavFile (1, 0, 44100, 16, { 1, 2 })).has_value()); // no channel
    CHECK_FALSE (dp::synth::readWav (wavFile (1, 1, 0, 16, { 1, 2 })).has_value());     // no rate
    auto cut = wavFile (1, 1, 44100, 16, { 1, 2, 3, 4 });
    cut.resize (cut.size() - 3); // the data chunk says 4 bytes, 1 is there: what is there is read
    const auto partial = dp::synth::readWav (cut);
    REQUIRE (partial.has_value());
    CHECK (partial->frames() == 0); // half a frame is no frame
}
