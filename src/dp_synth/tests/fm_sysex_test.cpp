// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// DX7 sysex files: a 32-voice bank and a single voice become FM patches with every DX7
// parameter, read from an untrusted file. The test files are built here from the DX7's own
// layout (the packed 128-byte bank voice, the 155-byte single voice), so nothing is copied.

#include "dp_synth/fm_engine.hpp"
#include "dp_synth/fm_sysex.hpp"
#include "dp_synth/voice.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using namespace dp::synth;

namespace
{
/** A test voice, unpacked (156 bytes, operators 6..1 then the voice's own), its name at 145. */
std::array<std::uint8_t, 156> voiceNamed (const std::string& name, int seed)
{
    std::array<std::uint8_t, 156> v{};
    for (const auto& spec : fmParamTable())
        if (spec.offset >= 0) // a value inside each range, different per parameter and voice
            v[(std::size_t) spec.offset] = (std::uint8_t) ((spec.offset * 7 + seed) % (spec.max - spec.min + 1)
                                                           + spec.min - (spec.name == "algorithm" ? 1 : 0));
    for (std::size_t i = 0; i < 10; ++i) v[145 + i] = i < name.size() ? (std::uint8_t) name[i] : ' ';
    return v;
}

/** The DX7 bank layout of a voice: 128 bytes, some fields packed two to a byte. */
std::array<std::uint8_t, 128> pack (const std::array<std::uint8_t, 156>& p)
{
    std::array<std::uint8_t, 128> b{};
    for (std::size_t op = 0; op < 6; ++op)
    {
        const std::size_t u = op * 21, k = op * 17;
        for (std::size_t i = 0; i < 11; ++i) b[k + i] = p[u + i];
        b[k + 11] = (std::uint8_t) (p[u + 11] | (p[u + 12] << 2));
        b[k + 12] = (std::uint8_t) (p[u + 13] | (p[u + 20] << 3));
        b[k + 13] = (std::uint8_t) (p[u + 14] | (p[u + 15] << 2));
        b[k + 14] = p[u + 16];
        b[k + 15] = (std::uint8_t) (p[u + 17] | (p[u + 18] << 1));
        b[k + 16] = p[u + 19];
    }
    for (std::size_t i = 0; i < 9; ++i) b[102 + i] = p[126 + i];
    b[111] = (std::uint8_t) (p[135] | (p[136] << 3));
    for (std::size_t i = 0; i < 4; ++i) b[112 + i] = p[137 + i];
    b[116] = (std::uint8_t) (p[141] | (p[142] << 1) | (p[143] << 4));
    for (std::size_t i = 0; i < 11; ++i) b[117 + i] = p[144 + i];
    return b;
}

std::uint8_t checksum (const std::vector<std::uint8_t>& data, std::size_t from, std::size_t n)
{
    unsigned sum = 0;
    for (std::size_t i = from; i < from + n; ++i) sum += data[i];
    return (std::uint8_t) ((128 - (sum & 0x7f)) & 0x7f);
}

std::vector<std::uint8_t> bankOf (const std::vector<std::array<std::uint8_t, 156>>& voices)
{
    std::vector<std::uint8_t> f{ 0xf0, 0x43, 0x00, 0x09, 0x20, 0x00 };
    for (int v = 0; v < 32; ++v)
    {
        const auto packed = pack (voices[(std::size_t) v % voices.size()]);
        f.insert (f.end(), packed.begin(), packed.end());
    }
    f.push_back (checksum (f, 6, 4096));
    f.push_back (0xf7);
    return f;
}

float valueOf (const dp::PatchDef& p, const std::string& name)
{
    for (const auto& [n, v] : p.params)
        if (n == name) return v;
    return -1.0f;
}
} // namespace

TEST_CASE ("a 32-voice DX7 bank becomes 32 FM patches, every parameter as the file has it", "[fm][sysex]")
{
    const auto kick = voiceNamed ("BD DEEP 1", 3), bell = voiceNamed ("TUB BELL", 11);
    const auto bank = readDx7Sysex (bankOf ({ kick, bell }));
    REQUIRE (bank.error.empty());
    CHECK_FALSE (bank.badChecksum);
    CHECK (bank.outOfRange == 0);
    REQUIRE (bank.voices.size() == 32);
    const auto& first = bank.voices[0];
    CHECK (first.displayName == "BD DEEP 1");
    CHECK (first.category == dp::PatchCategory::Kick);
    CHECK (first.origin == dp::PatchOrigin::Imported);
    CHECK (bank.voices[1].displayName == "TUB BELL");
    // Every DX7 parameter, 1:1 with the voice it was packed from (the algorithm counted from 1).
    for (const auto& spec : fmParamTable())
    {
        if (spec.offset < 0) continue;
        INFO (spec.name);
        CHECK (valueOf (first, spec.name)
               == (float) kick[(std::size_t) spec.offset] + (spec.name == "algorithm" ? 1.0f : 0.0f));
    }
    // And the engine plays exactly that voice.
    const auto params = fmParamsFromPatch (first);
    REQUIRE (params.has_value());
    for (int i = 0; i < 145; ++i)
    {
        INFO ("byte " << i);
        CHECK (params->voice[(std::size_t) i] == kick[(std::size_t) i]);
    }
}

TEST_CASE ("a single DX7 voice dump becomes one FM patch", "[fm][sysex]")
{
    const auto v = voiceNamed ("SNARE 2", 5);
    std::vector<std::uint8_t> f{ 0xf0, 0x43, 0x00, 0x00, 0x01, 0x1b };
    f.insert (f.end(), v.begin(), v.begin() + 155);
    f.push_back (checksum (f, 6, 155));
    f.push_back (0xf7);
    const auto bank = readDx7Sysex (f);
    REQUIRE (bank.voices.size() == 1);
    CHECK (bank.voices[0].displayName == "SNARE 2");
    CHECK (bank.voices[0].category == dp::PatchCategory::Snare);
    CHECK (valueOf (bank.voices[0], "op1_output_level") == (float) v[5 * 21 + 16]);
}

TEST_CASE ("a damaged or foreign sysex file is held in range or refused, never half-read", "[fm][sysex][robust]")
{
    CHECK_FALSE (readDx7Sysex ({}).error.empty());
    CHECK_FALSE (readDx7Sysex ({ 0xf0, 0x41, 0x10, 0x42, 0x12, 0xf7 }).error.empty()); // another maker's
    auto truncated = bankOf ({ voiceNamed ("X", 1) });
    truncated.resize (2000);
    CHECK_FALSE (readDx7Sysex (truncated).error.empty());

    auto bad = bankOf ({ voiceNamed ("WILD", 2) });
    bad[6 + 14] = 127;  // op6 output level 127 (DX7: 0..99)
    bad[6 + 110] = 40;  // algorithm 41
    bad[6 + 4096] ^= 1; // and a wrong checksum
    const auto bank = readDx7Sysex (bad);
    REQUIRE (bank.voices.size() == 32);
    CHECK (bank.badChecksum);
    CHECK (bank.outOfRange >= 2);
    CHECK (valueOf (bank.voices[0], "op6_output_level") == 99.0f);
    CHECK (valueOf (bank.voices[0], "algorithm") == 32.0f);
    CHECK (voiceParamsFromPatch (bank.voices[0]).has_value()); // what is read always plays
}

TEST_CASE ("a voice name says which pad it suits", "[fm][sysex]")
{
    using C = dp::PatchCategory;
    CHECK (guessCategory ("KickDrm.3") == C::Kick);
    CHECK (guessCategory ("B.DRM-SNAR") == C::Kick);
    CHECK (guessCategory ("K SNARE  7") == C::Snare);
    CHECK (guessCategory ("AutoHi-Hat") == C::HiHat);
    CHECK (guessCategory ("4BD-SD-TD") == C::Kick);
    CHECK (guessCategory ("R CYMBAL B") == C::Cymbal);
    CHECK (guessCategory ("TIMPANI") == C::Tom);
    CHECK (guessCategory ("COWBELL") == C::Percussion);
}
