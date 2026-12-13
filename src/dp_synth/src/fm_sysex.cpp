// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/fm_sysex.hpp"

#include "dp_synth/fm_engine.hpp"
#include "msfa/patch.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace dp::synth
{
namespace
{
constexpr std::uint8_t kSysexStart = 0xf0, kYamaha = 0x43;
constexpr std::size_t kBankData = 4096, kVoiceData = 155;

/** The DX7 checksum: the two's complement of the 7-bit sum of the data. */
std::uint8_t checksumOf (const std::uint8_t* data, std::size_t n)
{
    unsigned sum = 0;
    for (std::size_t i = 0; i < n; ++i) sum += data[i];
    return (std::uint8_t) ((128 - (sum & 0x7f)) & 0x7f);
}

/** A voice name as shown: printable ASCII, trimmed. */
std::string nameOf (const std::uint8_t* name)
{
    std::string out;
    for (int i = 0; i < 10; ++i) out += (name[i] >= 0x20 && name[i] < 0x7f) ? (char) name[i] : ' ';
    const auto a = out.find_first_not_of (' '), b = out.find_last_not_of (' ');
    return a == std::string::npos ? std::string() : out.substr (a, b - a + 1);
}

/** An unpacked 156-byte voice as an FM patch, every value held in its DX7 range. */
dp::PatchDef patchOf (const std::uint8_t* voice, int& outOfRange)
{
    dp::PatchDef p;
    p.engine = dp::EngineKind::Fm;
    p.model = "dx7";
    p.origin = dp::PatchOrigin::Imported;
    p.displayName = nameOf (voice + 145);
    if (p.displayName.empty()) p.displayName = "DX7 voice";
    p.category = guessCategory (p.displayName);
    for (const auto& spec : fmParamTable())
    {
        if (spec.offset < 0) continue; // the note a hit plays is ours: its default
        int v = voice[spec.offset] + (spec.name == "algorithm" ? 1 : 0);
        if (v < spec.min || v > spec.max)
        {
            ++outOfRange;
            v = std::clamp (v, spec.min, spec.max);
        }
        p.params.emplace_back (spec.name, (float) v);
    }
    return p;
}
} // namespace

dp::PatchCategory guessCategory (const std::string& name)
{
    std::string n;
    for (const char c : name) n += (char) std::toupper ((unsigned char) c);
    const auto has = [&n] (std::initializer_list<const char*> words) {
        return std::any_of (words.begin(), words.end(),
                            [&n] (const char* w) { return n.find (w) != std::string::npos; });
    };
    // Most specific first: "BELL" before a cymbal word, "TOM" before "BD".
    if (has ({ "KICK", "BD", "BASS DR", "BASSDR", "B.DR", "B.DRM" })) return dp::PatchCategory::Kick;
    if (has ({ "SNAR", "SD", "SNR" })) return dp::PatchCategory::Snare;
    if (has ({ "HAT", "HH", "HI-H", "HIH" })) return dp::PatchCategory::HiHat;
    if (has ({ "TOM", "TIMP" })) return dp::PatchCategory::Tom;
    if (has ({ "CYM", "CRASH", "RIDE", "SPLASH", "CHINA", "GONG" })) return dp::PatchCategory::Cymbal;
    return dp::PatchCategory::Percussion;
}

SysexBank readDx7Sysex (const std::vector<std::uint8_t>& bytes)
{
    SysexBank out;
    for (std::size_t i = 0; i + 6 <= bytes.size(); ++i)
    {
        if (bytes[i] != kSysexStart || bytes[i + 1] != kYamaha || (bytes[i + 2] & 0xf0) != 0) continue;
        const std::uint8_t format = bytes[i + 3];
        const std::size_t count = ((std::size_t) bytes[i + 4] << 7) | bytes[i + 5];
        const std::uint8_t* data = bytes.data() + i + 6;
        if (format == 9 && count == kBankData && i + 6 + kBankData + 2 <= bytes.size())
        {
            if (checksumOf (data, kBankData) != (bytes[i + 6 + kBankData] & 0x7f)) out.badChecksum = true;
            for (int v = 0; v < 32; ++v)
            {
                std::array<char, 128> packed{};
                for (int k = 0; k < 128; ++k) packed[(std::size_t) k] = (char) (data[v * 128 + k] & 0x7f);
                std::array<char, 156> unpacked{};
                UnpackPatch (packed.data(), unpacked.data());
                std::array<std::uint8_t, 156> voice{};
                for (int k = 0; k < 156; ++k) voice[(std::size_t) k] = (std::uint8_t) unpacked[(std::size_t) k] & 0x7f;
                out.voices.push_back (patchOf (voice.data(), out.outOfRange));
            }
            i += 6 + kBankData + 1;
        }
        else if (format == 0 && count == kVoiceData && i + 6 + kVoiceData + 2 <= bytes.size())
        {
            if (checksumOf (data, kVoiceData) != (bytes[i + 6 + kVoiceData] & 0x7f)) out.badChecksum = true;
            std::array<std::uint8_t, 156> voice{};
            for (std::size_t k = 0; k < kVoiceData; ++k) voice[k] = data[k] & 0x7f;
            out.voices.push_back (patchOf (voice.data(), out.outOfRange));
            i += 6 + kVoiceData + 1;
        }
    }
    if (out.voices.empty()) out.error = "not a DX7 voice or 32-voice bank";
    return out;
}

} // namespace dp::synth
