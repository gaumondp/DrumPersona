// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/soundfont.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <tuple>

// TinySoundFont, kept as published; its implementation lives in this file only.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#endif
#define TSF_IMPLEMENTATION
#include "tinysoundfont/tsf.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace dp::synth
{
namespace
{
constexpr int kRenderRate = 48000;           // the board's internal rate (SoundBoard::kInternalRate)
constexpr int kMaxSeconds = 10;              // a hit longer than this is cut (a looping sample that never ends)
constexpr float kSilent = 1.0e-5f;           // under this the tail is trimmed
// A General MIDI kit is recorded near full scale; rendered 6 dB down, a hard hit stays clear of
// the -1 dBFS ceiling every voice keeps (measured on a GM SoundFont: at 0 dB every pad clipped).
constexpr float kRenderGainDb = -6.0f;
constexpr int kRenderLayers = 4; // a SoundFont hit is rendered at this many velocities

struct Font
{
    tsf* f{ nullptr };
    ~Font()
    {
        if (f != nullptr) tsf_close (f);
    }
};

struct Library
{
    std::mutex mutex;
    std::map<std::string, std::unique_ptr<Font>> fonts;
    // A key the file leaves silent is kept as nullptr, so it is not rendered again.
    std::map<std::tuple<std::string, int, int, int>, std::unique_ptr<SampleHit>> hits;
};

Library& library()
{
    static Library
        lib; // shortcut: never freed, every loaded file stays for the process; free unused ones if memory is a problem
    return lib;
}

/** The presets of a loaded font, each with the keys its regions cover. */
std::vector<SoundFontPreset> presetsOf (const tsf* f)
{
    std::vector<SoundFontPreset> out;
    for (int i = 0; i < f->presetNum; ++i)
    {
        const auto& p = f->presets[i];
        SoundFontPreset sp;
        sp.bank = p.bank;
        sp.preset = p.preset;
        sp.name = std::string (p.presetName, strnlen (p.presetName, sizeof p.presetName));
        std::set<int> keys;
        for (int r = 0; r < p.regionNum; ++r)
            for (int k = p.regions[r].lokey; k <= std::min<int> (127, p.regions[r].hikey); ++k) keys.insert (k);
        sp.keys.assign (keys.begin(), keys.end());
        out.push_back (std::move (sp));
    }
    return out;
}

/**
 * How long a stroke holds its key: through its amplitude envelope's delay, attack and hold, so
 * a note-off never lands before the drum has reached its level (a kit's softer layers often ramp
 * in over a few ms; released one sample after the strike, they fade out from almost nothing).
 * @param f the font.
 * @param presetIndex the preset.
 * @param key the MIDI key.
 * @param velocity 0..1.
 * @return samples at the render rate, at least 1.
 */
int gateSamples (const tsf* f, int presetIndex, int key, float velocity)
{
    const int vel = (int) (velocity * 127.0f);
    float seconds = 0.0f;
    const auto& p = f->presets[presetIndex];
    for (int r = 0; r < p.regionNum; ++r)
    {
        const auto& g = p.regions[r];
        if (key < g.lokey || key > g.hikey || vel < g.lovel || vel > g.hivel) continue;
        seconds = std::max (seconds, g.ampenv.delay + g.ampenv.attack + g.ampenv.hold);
    }
    return std::max (1, (int) std::ceil (std::min (seconds, 1.0f) * (float) kRenderRate));
}

/** One hit at one velocity: note-on, held through its attack (gateSamples), then note-off. */
std::vector<float> render (tsf* f, int presetIndex, int key, float velocity)
{
    // The hit before may still be fading (tsf_reset only ends a voice quickly): render it out to
    // silence first, so a hit never depends on what was rendered before it.
    tsf_reset (f);
    float block[512];
    for (int guard = 0; tsf_active_voice_count (f) > 0 && guard < 2 * kRenderRate / 512; ++guard) // 2 s at most
        tsf_render_float (f, block, 512, 0);
    tsf_set_output (f, TSF_MONO, kRenderRate, kRenderGainDb);
    std::vector<float> out;
    const auto cap = (std::size_t) kMaxSeconds * (std::size_t) kRenderRate;
    if (! tsf_note_on (f, presetIndex, key, velocity)) return out;
    out.resize ((std::size_t) gateSamples (f, presetIndex, key, velocity));
    tsf_render_float (f, out.data(), (int) out.size(), 0);
    tsf_note_off (f, presetIndex, key);
    while (tsf_active_voice_count (f) > 0 && out.size() < cap)
    {
        tsf_render_float (f, block, 512, 0);
        out.insert (out.end(), block, block + 512);
    }
    if (out.size() >= cap)
    {
        // A sound longer than the cap: cut there, with a 50 ms fade so it does not click.
        out.resize (cap);
        const auto fade = (std::size_t) (0.05 * kRenderRate);
        for (std::size_t i = 0; i < fade; ++i) out[cap - fade + i] *= 1.0f - (float) (i + 1) / (float) fade;
    }
    std::size_t end = out.size();
    while (end > 0 && std::abs (out[end - 1]) < kSilent) --end;
    out.resize (end);
    return out;
}
} // namespace

SampleClip toClip (const std::vector<float>& samples)
{
    SampleClip clip;
    float peak = 0.0f;
    for (const float v : samples) peak = std::max (peak, std::abs (v));
    if (peak <= 0.0f || ! std::isfinite (peak)) return clip;
    clip.pcm.reserve (samples.size());
    const float toInt = 32767.0f / peak;
    for (const float v : samples) clip.pcm.push_back ((std::int16_t) std::lround (v * toInt));
    clip.scale = peak / 32767.0f;
    return clip;
}

SoundFontInfo readSoundFont (const std::vector<std::uint8_t>& bytes)
{
    SoundFontInfo info;
    tsf* f = bytes.empty() ? nullptr
                           : tsf_load_memory (bytes.data(), (int) std::min<std::size_t> (bytes.size(), 0x7fffffff));
    if (f == nullptr)
    {
        info.error = "not a SoundFont 2 file";
        return info;
    }
    info.presets = presetsOf (f);
    tsf_close (f);
    if (info.presets.empty()) info.error = "a SoundFont with no preset";
    return info;
}

std::vector<SoundFontPreset> drumPresets (const SoundFontInfo& info)
{
    for (const int bank : { 128, 127, 120 })
    {
        std::vector<SoundFontPreset> out;
        for (const auto& p : info.presets)
            if (p.bank == bank) out.push_back (p);
        if (! out.empty()) return out;
    }
    return info.presets; // a kit file that keeps its kits in bank 0
}

bool loadSoundFont (const std::string& id, const std::string& path)
{
    auto& lib = library();
    const std::lock_guard<std::mutex> lock (lib.mutex);
    if (lib.fonts.count (id)) return true;
    tsf* f = tsf_load_filename (path.c_str());
    if (f == nullptr) return false;
    auto font = std::make_unique<Font>();
    font->f = f;
    lib.fonts[id] = std::move (font);
    return true;
}

bool soundFontLoaded (const std::string& id)
{
    auto& lib = library();
    const std::lock_guard<std::mutex> lock (lib.mutex);
    return lib.fonts.count (id) > 0;
}

const SampleHit* soundFontHit (const std::string& id, int bank, int preset, int key)
{
    auto& lib = library();
    const std::lock_guard<std::mutex> lock (lib.mutex);
    const auto at = std::make_tuple (id, bank, preset, key);
    if (const auto it = lib.hits.find (at); it != lib.hits.end()) return it->second.get();
    const auto font = lib.fonts.find (id);
    if (font == lib.fonts.end() || key < 0 || key > 127) return nullptr;
    tsf* f = font->second->f;
    const int index = tsf_get_presetindex (f, bank, preset);
    if (index < 0) return nullptr;
    // Four layers, rendered at a quarter, a half, three quarters and all of the full velocity.
    auto hit = std::make_unique<SampleHit>();
    bool sounds = false;
    for (int l = 0; l < kRenderLayers; ++l)
    {
        SampleLayer layer;
        layer.hiVel = std::min (127, 32 * (l + 1)); // a quarter of 127 is 31.75: velocity 32 is the first layer's
        layer.velocity = (float) (l + 1) / (float) kRenderLayers;
        layer.clips.push_back (toClip (render (f, index, key, layer.velocity)));
        sounds = sounds || ! layer.clips.front().pcm.empty();
        hit->layers.push_back (std::move (layer));
    }
    tsf_reset (f);
    auto& slot = lib.hits[at];
    if (sounds) slot = std::move (hit);
    return slot.get();
}

std::optional<SampleParams> sampleParamsFromPatch (const dp::PatchDef& patch)
{
    if (patch.engine != dp::EngineKind::SoundFont || patch.model.empty()) return std::nullopt;
    int bank = -1, preset = -1, key = -1;
    for (const auto& [name, value] : patch.params)
    {
        if (value != std::floor (value) || value < 0.0f || value > 16383.0f) return std::nullopt;
        if (name == "bank")
            bank = (int) value;
        else if (name == "preset")
            preset = (int) value;
        else if (name == "key")
            key = (int) value;
        else
            return std::nullopt;
    }
    if (bank < 0 || preset < 0 || key < 0 || key > 127) return std::nullopt;
    SampleParams out;
    out.hit = soundFontHit (patch.model, bank, preset, key);
    if (out.hit == nullptr) return std::nullopt;
    out.macros = patch.macros;
    return out;
}

float sampleRandom (std::uint32_t seed) noexcept
{
    // splitmix32's finaliser: the voice bank's seeds are a counter, so they are mixed first.
    std::uint32_t z = seed + 0x9E3779B9u;
    z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
    z = (z ^ (z >> 13)) * 0xC2B2AE35u;
    z ^= z >> 16;
    return (float) (z >> 8) / 16777216.0f; // 24 bits: exact in a float, under 1
}

void SampleEngine::start (float velocity, float, std::uint32_t seed, const Params& params)
{
    done_ = true;
    if (params.hit == nullptr || params.hit->layers.empty()) return;
    const float v = std::min (1.0f, std::max (0.0f, velocity));
    const int vel = std::max (1, (int) std::lround (v * 127.0f));
    const SampleLayer* layer = &params.hit->layers.back();
    for (const auto& l : params.hit->layers)
        if (l.hiVel >= vel)
        {
            layer = &l;
            break;
        }
    // The round robin: the step from the pad's strikes, the slice from the seed.
    const std::size_t slices = std::max<std::size_t> (1, layer->randHi.size());
    std::size_t slice = slices - 1;
    if (slices > 1)
    {
        const float r = sampleRandom (seed);
        for (std::size_t i = 0; i < slices; ++i)
            if (r < layer->randHi[i])
            {
                slice = i;
                break;
            }
    }
    const auto step = (std::size_t) (params.strike % (std::uint32_t) std::max (1, layer->seqLength));
    const std::size_t at = step * slices + slice;
    if (at >= layer->clips.size()) return;
    const auto& clip = layer->clips[at];
    if (clip.pcm.empty()) return; // a silent step
    data_ = clip.pcm.data();
    size_ = clip.pcm.size();
    pos_ = 0;
    // Level 0.5 is the file's own level. A SoundFont layer: a softer hit is the layer it falls in,
    // turned down. An SFZ layer: the amp_veltrack curve, (v)^2 at 100 %.
    // shortcut: a negative amp_veltrack (loud at low velocities) plays as 0; read it if a kit uses one.
    const float curve = layer->velocity > 0.0f ? v / layer->velocity
                                               : std::pow (v, 2.0f * std::min (1.0f, std::max (0.0f, layer->veltrack)));
    gain_ = std::min (1.0f, std::max (0.0f, params.macros.level)) * 2.0f * curve * clip.scale;
    // Decay: shorter only. The sample fades so it is 60 dB down at stretch times its length.
    const float stretch = std::min (8.0f, std::max (0.125f, params.decayStretch))
        * std::pow (2.0f, (std::min (1.0f, std::max (0.0f, params.macros.decay)) - 0.5f) * 2.0f);
    fade_ = 1.0f;
    fadeStep_ = 1.0f;
    if (stretch < 1.0f)
    {
        const auto keep = std::max<std::size_t> (1, (std::size_t) ((float) size_ * stretch));
        fadeStep_ = std::exp (-6.9f / (float) keep);
        size_ = std::min (size_, keep);
    }
    done_ = false;
}

float SampleEngine::next()
{
    if (done_) return 0.0f;
    const float s = (float) data_[pos_] * gain_ * fade_;
    fade_ *= fadeStep_;
    if (++pos_ >= size_) done_ = true;
    return std::min (0.89f, std::max (-0.89f, s)); // under -1 dBFS, as the other engines
}

} // namespace dp::synth
