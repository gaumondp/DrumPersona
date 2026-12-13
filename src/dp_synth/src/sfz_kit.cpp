// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/sfz_kit.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>
#include <tuple>

namespace dp::synth
{
namespace
{
namespace fs = std::filesystem;

constexpr double kRate = 48000.0;                          // the board's internal rate (SoundBoard::kInternalRate)
constexpr std::size_t kMaxSamples = 20 * 48000;            // a hit longer than 20 s is cut (with a fade)
constexpr std::uintmax_t kMaxTextBytes = 8u * 1024u * 1024u; // an .sfz or an #include file
constexpr std::uintmax_t kMaxAudioBytes = 512u * 1024u * 1024u;

struct Kit
{
    SfzInstrument instrument;
    fs::path dir, root;
    std::set<std::string> problems; // the samples it could not read
};

struct Library
{
    std::mutex mutex;
    AudioFileReader reader;
    std::map<std::string, std::unique_ptr<Kit>> kits;
    // A silent key is kept as nullptr, so it is not made again.
    std::map<std::tuple<std::string, int, std::map<int, int>>, std::unique_ptr<SampleHit>> hits;
};

Library& library()
{
    static Library
        lib; // shortcut: never freed, every loaded kit and hit stays for the process; free unused ones if memory is a problem
    return lib;
}

/** Whether `p` is inside `root` (both made absolute and normal; no file system access). */
bool inside (const fs::path& root, const fs::path& p)
{
    const auto r = fs::absolute (root).lexically_normal();
    const auto q = fs::absolute (p).lexically_normal();
    auto ri = r.begin(), qi = q.begin();
    for (; ri != r.end(); ++ri, ++qi)
    {
        if (ri->empty() && std::next (ri) == r.end()) break; // a trailing separator
        if (qi == q.end() || *ri != *qi) return false;
    }
    return true;
}

std::optional<std::vector<std::uint8_t>> readBytes (const fs::path& p, std::uintmax_t cap)
{
    std::error_code ec;
    const auto size = fs::file_size (p, ec);
    if (ec || size > cap) return std::nullopt;
    std::ifstream in (p, std::ios::binary);
    if (! in) return std::nullopt;
    std::vector<std::uint8_t> bytes ((std::size_t) size);
    if (size > 0 && ! in.read ((char*) bytes.data(), (std::streamsize) size)) return std::nullopt;
    return bytes;
}

std::optional<DecodedAudio> readAudio (const Library& lib, const fs::path& p)
{
    if (lib.reader) return lib.reader (p.string());
    const auto bytes = readBytes (p, kMaxAudioBytes);
    return bytes ? readWav (*bytes) : std::nullopt;
}

/** A region of a key as heard alone: mono, 48 kHz, its level, offset, end and pitch. */
std::vector<float> renderRegion (const Library& lib, Kit& kit, const SfzRegion& r, int key)
{
    if (r.sample.empty() || r.sample[0] == '*' || r.end == -1) return {}; // a generated sound, or silence
    const auto path = (kit.dir / fs::path (r.sample)).lexically_normal();
    if (! inside (kit.root, path))
    {
        kit.problems.insert ("a sample outside the kit's folder, not played: " + r.sample);
        return {};
    }
    const auto audio = readAudio (lib, path);
    if (! audio || audio->channels <= 0 || audio->sampleRate == 0)
    {
        kit.problems.insert ("a sample that could not be read, not played: " + r.sample);
        return {};
    }
    const std::size_t frames = audio->frames();
    if (frames == 0) return {};
    const auto from = (std::size_t) std::min<std::int64_t> (r.offset, (std::int64_t) frames);
    const auto last = r.end < 0 ? frames - 1 : (std::size_t) std::min<std::int64_t> (r.end, (std::int64_t) frames - 1);
    if (from > last) return {};
    std::vector<float> mono (last - from + 1);
    const auto ch = (std::size_t) audio->channels;
    for (std::size_t i = 0; i < mono.size(); ++i)
    {
        float sum = 0.0f;
        for (std::size_t c = 0; c < ch; ++c) sum += audio->samples[(from + i) * ch + c];
        mono[i] = sum
            / (float)
                ch; // shortcut: stereo is summed to mono, as every pad is; keep both sides if a pad gets a stereo voice
    }
    const double cents = (double) (key - r.keyCenter) * r.pitchKeytrack + r.tune + 100.0 * r.transpose;
    auto out = resampleOffline (mono, (double) audio->sampleRate / kRate * std::pow (2.0, cents / 1200.0));
    const float gain =
        std::pow (10.0f, (r.volume + r.groupVolume + r.masterVolume + r.globalVolume) / 20.0f) * r.amplitude / 100.0f;
    for (auto& v : out) v *= gain;
    if (out.size() > kMaxSamples)
    {
        out.resize (kMaxSamples); // a 50 ms fade, so the cut does not click
        const std::size_t fade = (std::size_t) (0.05 * kRate);
        for (std::size_t i = 0; i < fade; ++i) out[kMaxSamples - fade + i] *= 1.0f - (float) (i + 1) / (float) fade;
    }
    return out;
}

bool plays (const SfzRegion& r, int key, const std::map<int, int>& cc, const std::map<int, int>& defaults)
{
    if (! r.onAttack || key < r.loKey || key > r.hiKey) return false;
    for (const auto& c : r.cc)
    {
        const auto given = cc.find (c.cc);
        const auto preset = defaults.find (c.cc);
        const int v = given != cc.end() ? given->second : (preset != defaults.end() ? preset->second : 0);
        if (v < c.lo || v > c.hi) return false;
    }
    return true;
}

std::unique_ptr<SampleHit> build (const Library& lib, Kit& kit, int key, const std::map<int, int>& cc)
{
    const auto& all = kit.instrument.regions;
    std::vector<std::size_t> regions;
    for (std::size_t i = 0; i < all.size(); ++i)
        if (plays (all[i], key, cc, kit.instrument.ccDefaults)) regions.push_back (i);
    if (regions.empty()) return nullptr;

    // The velocity ranges where the same regions sound: each becomes a layer.
    std::set<int> cuts{ 1, 128 };
    for (const auto i : regions)
    {
        cuts.insert (std::clamp (all[i].loVel, 1, 128));
        cuts.insert (std::clamp (all[i].hiVel + 1, 1, 128));
    }
    std::map<std::size_t, std::vector<float>> rendered; // each region once, whatever layers and steps share it
    const auto sound = [&] (std::size_t i) -> const std::vector<float>& {
        auto it = rendered.find (i);
        if (it == rendered.end()) it = rendered.emplace (i, renderRegion (lib, kit, all[i], key)).first;
        return it->second;
    };

    auto hit = std::make_unique<SampleHit>();
    std::vector<std::size_t> previous;
    bool sounds = false;
    for (auto c = cuts.begin(); std::next (c) != cuts.end(); ++c)
    {
        const int lo = *c, hi = *std::next (c) - 1;
        std::vector<std::size_t> active;
        for (const auto i : regions)
            if (all[i].loVel <= lo && all[i].hiVel >= hi) active.push_back (i);
        if (! hit->layers.empty() && active == previous)
        {
            hit->layers.back().hiVel = hi; // the same regions: the layer reaches further
            continue;
        }
        previous = active;
        SampleLayer layer;
        layer.hiVel = hi;
        int seq = 1;
        std::set<float> bounds{ 0.0f, 1.0f };
        float loudest = -1.0f;
        for (const auto i : active)
        {
            seq = std::min (100, std::lcm (seq, std::max (1, all[i].seqLength)));
            bounds.insert (std::clamp (all[i].loRand, 0.0f, 1.0f));
            bounds.insert (std::clamp (all[i].hiRand, 0.0f, 1.0f));
            const float level = all[i].amplitude
                * std::pow (10.0f,
                            (all[i].volume + all[i].groupVolume + all[i].masterVolume + all[i].globalVolume) / 20.0f);
            if (level > loudest)
            {
                // shortcut: a layer follows the velocity curve of its loudest region; mixed regions with
                // other curves are not told apart. Keep one clip per region if a kit mixes curves.
                loudest = level;
                layer.veltrack = all[i].ampVeltrack / 100.0f;
            }
        }
        const std::vector<float> edges (bounds.begin(), bounds.end());
        layer.seqLength = seq;
        if (edges.size() > 2) layer.randHi.assign (edges.begin() + 1, edges.end());
        for (int step = 0; step < seq; ++step)
            for (std::size_t j = 0; j + 1 < edges.size(); ++j)
            {
                std::vector<float> mix;
                for (const auto i : active)
                {
                    const auto& r = all[i];
                    if ((step % std::max (1, r.seqLength)) + 1 != r.seqPosition) continue;
                    if (r.loRand > edges[j] || r.hiRand < edges[j + 1]) continue;
                    const auto& s = sound (i);
                    if (s.size() > mix.size()) mix.resize (s.size(), 0.0f);
                    for (std::size_t n = 0; n < s.size(); ++n) mix[n] += s[n];
                }
                layer.clips.push_back (toClip (mix));
                sounds = sounds || ! layer.clips.back().pcm.empty();
            }
        hit->layers.push_back (std::move (layer));
    }
    return sounds ? std::move (hit) : nullptr;
}
} // namespace

void setAudioFileReader (AudioFileReader reader)
{
    auto& lib = library();
    const std::lock_guard<std::mutex> lock (lib.mutex);
    lib.reader = std::move (reader);
}

bool loadSfz (const std::string& id, const std::string& path, const std::string& root)
{
    auto& lib = library();
    const std::lock_guard<std::mutex> lock (lib.mutex);
    if (lib.kits.count (id)) return true;
    const fs::path file (path);
    if (! inside (root, file)) return false;
    const auto bytes = readBytes (file, kMaxTextBytes);
    if (! bytes) return false;
    auto kit = std::make_unique<Kit>();
    kit->dir = file.parent_path();
    kit->root = fs::path (root);
    const auto readInclude = [&kit] (const std::string& relative) -> std::optional<std::string> {
        const auto p = (kit->dir / fs::path (relative)).lexically_normal();
        if (! inside (kit->root, p)) return std::nullopt;
        const auto b = readBytes (p, kMaxTextBytes);
        if (! b) return std::nullopt;
        return std::string (b->begin(), b->end());
    };
    kit->instrument = parseSfz (std::string (bytes->begin(), bytes->end()), readInclude);
    if (! kit->instrument.error.empty()) return false;
    lib.kits[id] = std::move (kit);
    return true;
}

const SfzInstrument* sfzInstrument (const std::string& id)
{
    auto& lib = library();
    const std::lock_guard<std::mutex> lock (lib.mutex);
    const auto it = lib.kits.find (id);
    return it == lib.kits.end() ? nullptr : &it->second->instrument;
}

const SampleHit* sfzHit (const std::string& id, int key, const std::map<int, int>& cc)
{
    auto& lib = library();
    const std::lock_guard<std::mutex> lock (lib.mutex);
    const auto at = std::make_tuple (id, key, cc);
    if (const auto it = lib.hits.find (at); it != lib.hits.end()) return it->second.get();
    const auto kit = lib.kits.find (id);
    if (kit == lib.kits.end() || key < 0 || key > 127) return nullptr;
    auto& slot = lib.hits[at];
    slot = build (lib, *kit->second, key, cc);
    return slot.get();
}

std::vector<std::string> sfzProblems (const std::string& id)
{
    auto& lib = library();
    const std::lock_guard<std::mutex> lock (lib.mutex);
    const auto it = lib.kits.find (id);
    if (it == lib.kits.end()) return {};
    auto out = it->second->instrument.warnings;
    out.insert (out.end(), it->second->problems.begin(), it->second->problems.end());
    return out;
}

std::vector<float> resampleOffline (const std::vector<float>& in, double ratio)
{
    // Six octaves either way (a 192 kHz file, transposed far): past that the filter's table
    // would grow without bound (2^127 for pitch_keytrack=1200 at key 127). No sound instead.
    if (! (ratio >= 1.0 / 64.0 && ratio <= 64.0) || in.empty()) return {};
    if (std::abs (ratio - 1.0) < 1e-9) return in;
    // A sinc low-passed at 95 % of the lower Nyquist, under a Blackman window of kHalf zero
    // crossings each side. The kernel is a table of kPhases rows between two input samples, each
    // row summing to 1 (a steady level stays); an output sample is one row times its 2W inputs.
    constexpr double kHalf = 16.0;
    constexpr int kPhases = 1024;
    constexpr double pi = 3.14159265358979323846;
    const double cutoff = 0.95 * std::min (1.0, 1.0 / ratio); // in input-sample units
    const double width = kHalf / cutoff; // input samples each side
    const int w = (int) std::ceil (width);
    const auto taps = 2 * (std::size_t) w;
    std::vector<float> table ((std::size_t) (kPhases + 1) * taps);
    for (int p = 0; p <= kPhases; ++p)
    {
        const double frac = (double) p / kPhases;
        float* row = table.data() + (std::size_t) p * taps;
        double sum = 0.0;
        for (std::size_t m = 0; m < taps; ++m)
        {
            const double x = frac + (double) (w - 1) - (double) m; // input n0 - w + 1 + m, to the output's time
            const double a = pi * cutoff * x;
            const double win = std::abs (x) >= width
                ? 0.0
                : 0.42 + 0.5 * std::cos (pi * x / width) + 0.08 * std::cos (2.0 * pi * x / width);
            const double h = (std::abs (a) < 1e-12 ? 1.0 : std::sin (a) / a) * win;
            row[m] = (float) h;
            sum += h;
        }
        for (std::size_t m = 0; m < taps; ++m) row[m] = (float) (row[m] / sum);
    }
    const auto outLen = (std::size_t) std::floor ((double) in.size() / ratio);
    std::vector<float> out (outLen);
    const auto n = (std::ptrdiff_t) in.size();
    for (std::size_t j = 0; j < outLen; ++j)
    {
        const double t = (double) j * ratio;
        const auto n0 = (std::ptrdiff_t) std::floor (t);
        const float* row = table.data() + (std::size_t) std::lround ((t - (double) n0) * kPhases) * taps;
        const std::ptrdiff_t first = n0 - w + 1;
        float acc = 0.0f;
        if (first >= 0 && first + (std::ptrdiff_t) taps <= n) // inside: no bounds to check
        {
            const float* x = in.data() + first;
            for (std::size_t m = 0; m < taps; ++m) acc += row[m] * x[m];
        }
        else
            for (std::size_t m = 0; m < taps; ++m)
                if (const auto i = first + (std::ptrdiff_t) m; i >= 0 && i < n) acc += row[m] * in[(std::size_t) i];
        out[j] = acc;
    }
    return out;
}

std::optional<SampleParams> sampleParamsFromSfzPatch (const dp::PatchDef& patch)
{
    if (patch.engine != dp::EngineKind::Sfz || patch.model.empty()) return std::nullopt;
    int key = -1;
    std::map<int, int> cc;
    for (const auto& [name, value] : patch.params)
    {
        if (value != std::floor (value) || value < 0.0f || value > 127.0f) return std::nullopt;
        if (name == "key")
            key = (int) value;
        else if (name.rfind ("cc", 0) == 0 && name.size() > 2 && name.size() <= 5
                 && std::all_of (name.begin() + 2, name.end(), [] (char c) { return c >= '0' && c <= '9'; })
                 && std::stoi (name.substr (2)) <= 127)
            cc[std::stoi (name.substr (2))] = (int) value;
        else
            return std::nullopt;
    }
    if (key < 0) return std::nullopt;
    SampleParams out;
    out.hit = sfzHit (patch.model, key, cc);
    if (out.hit == nullptr) return std::nullopt;
    out.macros = patch.macros;
    return out;
}

} // namespace dp::synth
