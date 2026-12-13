// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// An SFZ kit on disk becomes what a pad plays: each key's regions, as velocity layers holding
// their round robins, mixed to mono at 48 kHz, at the file's levels and pitch. The files are
// generated here (WAV, the format the core reads without the plug-in), in a folder of the test.

#include "dp_synth/sfz_kit.hpp"
#include "dp_synth/voice.hpp"
#include "dp_synth/wav.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace dp::synth;
using Catch::Approx;
namespace fs = std::filesystem;

namespace
{
/** A folder of its own for one test, removed with it. */
struct KitFolder
{
    fs::path dir;
    KitFolder()
    {
        static std::atomic<int> n{ 0 };
        dir = fs::temp_directory_path()
            / ("dp-sfz-kit-" + std::to_string (std::chrono::steady_clock::now().time_since_epoch().count()) + "-"
               + std::to_string (n++));
        fs::create_directories (dir / "Samples");
    }
    ~KitFolder()
    {
        std::error_code ec;
        fs::remove_all (dir, ec);
    }
    /** Write a mono WAV of `n` samples at `value` (a level the hit is recognised by). */
    void flat (const std::string& name, float value, int n = 4800, std::uint32_t rate = 48000) const
    { wav (name, std::vector<float> ((std::size_t) n, value), rate); }
    void wav (const std::string& name, const std::vector<float>& s, std::uint32_t rate) const
    {
        std::ofstream out (dir / name, std::ios::binary);
        writeWav16 (out, s, rate);
    }
    /** Write the .sfz and load it under `id`. */
    bool load (const std::string& id, const std::string& text) const
    {
        std::ofstream (dir / "kit.sfz") << text;
        return loadSfz (id, (dir / "kit.sfz").string(), dir.string());
    }
};

/** A clip's level in its middle (the clips here are flat). */
float level (const SampleClip& c) { return c.pcm.empty() ? 0.0f : (float) c.pcm[c.pcm.size() / 2] * c.scale; }

std::string uniqueId (const char* stem)
{
    static std::atomic<int> n{ 0 };
    return std::string (stem) + std::to_string (n++);
}
} // namespace

TEST_CASE ("an SFZ key's velocity layers, at the file's levels", "[sfz][kit]")
{
    KitFolder k;
    k.flat ("Samples/soft.wav", 0.25f);
    k.flat ("Samples/hard.wav", 0.5f);
    const auto id = uniqueId ("vel");
    REQUIRE (k.load (id,
                     "<group> key=38 amp_veltrack=100\n<region> hivel=63 sample=Samples/soft.wav\n"
                     "<region> lovel=64 sample=Samples/hard.wav volume=-6.0206\n"));
    const auto* hit = sfzHit (id, 38);
    REQUIRE (hit != nullptr);
    REQUIRE (hit->layers.size() == 2);
    CHECK (hit->layers[0].hiVel == 63);
    CHECK (hit->layers[1].hiVel == 127);
    CHECK (level (hit->layers[0].clips.at (0)) == Approx (0.25f).margin (1e-3));
    CHECK (level (hit->layers[1].clips.at (0)) == Approx (0.25f).margin (1e-3)); // 0.5 at -6 dB
    CHECK (hit->layers[1].veltrack == Approx (1.0f));
    CHECK (hit->layers[0].velocity < 0.0f); // the SFZ curve, not a rendered velocity
    CHECK (sfzHit (id, 40) == nullptr);     // a key with no region is silent
    CHECK (sfzHit (id, 38) == hit);         // made once, kept
}

TEST_CASE ("an SFZ key's round robin: sequence steps times random slices", "[sfz][kit]")
{
    KitFolder k;
    for (int i = 1; i <= 4; ++i) k.flat ("Samples/rr" + std::to_string (i) + ".wav", 0.1f * (float) i);
    const auto id = uniqueId ("rr");
    REQUIRE (k.load (id,
                     "<group> key=36 seq_length=2 amp_veltrack=0\n"
                     "<region> seq_position=1 hirand=0.5 sample=Samples/rr1.wav\n"
                     "<region> seq_position=1 lorand=0.5 sample=Samples/rr2.wav\n"
                     "<region> seq_position=2 hirand=0.5 sample=Samples/rr3.wav\n"
                     "<region> seq_position=2 lorand=0.5 sample=Samples/rr4.wav\n"));
    const auto* hit = sfzHit (id, 36);
    REQUIRE (hit != nullptr);
    REQUIRE (hit->layers.size() == 1);
    const auto& l = hit->layers[0];
    CHECK (l.seqLength == 2);
    CHECK (l.randHi == std::vector<float>{ 0.5f, 1.0f });
    REQUIRE (l.clips.size() == 4);
    for (int i = 0; i < 4; ++i)
        CHECK (level (l.clips[(std::size_t) i]) == Approx (0.1f * (float) (i + 1)).margin (1e-3));
}

TEST_CASE ("an SFZ key's regions under a controller: the pad's value, the file's default, else 0", "[sfz][kit]")
{
    KitFolder k;
    k.flat ("Samples/closed.wav", 0.2f);
    k.flat ("Samples/open.wav", 0.6f);
    const auto id = uniqueId ("cc");
    REQUIRE (k.load (id,
                     "<group> key=42\n<region> locc4=64 sample=Samples/closed.wav\n"
                     "<region> hicc4=63 sample=Samples/open.wav\n"));
    const auto* open = sfzHit (id, 42); // CC4 at 0 before any is sent: the open one
    const auto* closed = sfzHit (id, 42, { { 4, 127 } });
    REQUIRE (open != nullptr);
    REQUIRE (closed != nullptr);
    CHECK (level (open->layers.at (0).clips.at (0)) == Approx (0.6f).margin (1e-3));
    CHECK (level (closed->layers.at (0).clips.at (0)) == Approx (0.2f).margin (1e-3));
}

TEST_CASE ("an SFZ region's offset, end, amplitude and layered regions mixed", "[sfz][kit]")
{
    KitFolder k;
    std::vector<float> ramp (1000);
    for (std::size_t i = 0; i < ramp.size(); ++i) ramp[i] = 0.5f;
    for (std::size_t i = 0; i < 100; ++i) ramp[i] = 0.9f; // the attack the offset skips
    k.wav ("Samples/body.wav", ramp, 48000);
    k.flat ("Samples/top.wav", 0.2f, 400);
    const auto id = uniqueId ("mix");
    REQUIRE (k.load (id,
                     "<group> key=40\n<region> sample=Samples/body.wav offset=100 end=599 amplitude=50\n"
                     "<region> sample=Samples/top.wav\n"));
    const auto* hit = sfzHit (id, 40);
    REQUIRE (hit != nullptr);
    const auto& c = hit->layers.at (0).clips.at (0);
    REQUIRE (c.pcm.size() == 500);                                    // offset..end, both included
    CHECK ((float) c.pcm[0] * c.scale == Approx (0.25f + 0.2f).margin (1e-3)); // both regions sound together
    CHECK ((float) c.pcm[450] * c.scale == Approx (0.25f).margin (1e-3));      // the shorter one is over
}

TEST_CASE ("an SFZ region in another key or rate is played at its pitch, at 48 kHz", "[sfz][kit]")
{
    KitFolder k;
    // 441 Hz at 44.1 kHz: 100 samples a cycle. Played a fifth... an octave up at 48 kHz: 882 Hz.
    std::vector<float> sine (44100);
    for (std::size_t i = 0; i < sine.size(); ++i)
        sine[i] = 0.5f * std::sin (6.2831853f * 441.0f * (float) i / 44100.0f);
    k.wav ("Samples/tone.wav", sine, 44100);
    const auto id = uniqueId ("pitch");
    REQUIRE (k.load (id, "<region> lokey=48 hikey=72 pitch_keycenter=60 sample=Samples/tone.wav\n"));
    const auto zeroCrossings = [] (const SampleClip& c) {
        int n = 0;
        for (std::size_t i = 1000; i + 1 < c.pcm.size() - 1000; ++i) n += (c.pcm[i] < 0) != (c.pcm[i + 1] < 0);
        return n;
    };
    const auto* centre = sfzHit (id, 60);
    const auto* up = sfzHit (id, 72);
    REQUIRE (centre != nullptr);
    REQUIRE (up != nullptr);
    const auto& c = centre->layers.at (0).clips.at (0);
    const auto& u = up->layers.at (0).clips.at (0);
    CHECK ((double) c.pcm.size() == Approx (48000.0).margin (2)); // one second, now at 48 kHz
    CHECK ((double) u.pcm.size() == Approx (24000.0).margin (2)); // an octave up: half as long
    // 441 Hz over (48000 - 2000) samples at 48 kHz: 2 x 441 x 46000 / 48000 crossings.
    CHECK ((double) zeroCrossings (c) == Approx (2.0 * 441.0 * 46000.0 / 48000.0).margin (3));
    CHECK ((double) zeroCrossings (u) == Approx (2.0 * 882.0 * 22000.0 / 48000.0).margin (3));
    CHECK (level (c) <= 0.51f); // the resampler does not ring over the level
}

TEST_CASE ("a missing file, or one outside the kit's folder, is not played; the rest is", "[sfz][kit]")
{
    KitFolder k;
    k.flat ("Samples/kick.wav", 0.4f);
    const auto id = uniqueId ("missing");
    REQUIRE (k.load (id,
                     "<region> key=36 sample=Samples/kick.wav\n<region> key=36 sample=Samples/gone.wav\n"
                     "<region> key=37 sample=../../outside.wav\n"));
    const auto* kick = sfzHit (id, 36);
    REQUIRE (kick != nullptr);
    CHECK (level (kick->layers.at (0).clips.at (0)) == Approx (0.4f).margin (1e-3));
    CHECK (sfzHit (id, 37) == nullptr);
    const auto problems = sfzProblems (id);
    std::string all;
    for (const auto& p : problems) all += p + "\n";
    CHECK (all.find ("gone.wav") != std::string::npos);
    CHECK (all.find ("outside.wav") != std::string::npos);
}

TEST_CASE ("a velocity no region covers is a silent layer, not another layer's sound", "[sfz][kit]")
{
    KitFolder k;
    k.flat ("Samples/hard.wav", 0.5f);
    const auto id = uniqueId ("gap");
    REQUIRE (k.load (id, "<region> key=38 lovel=100 sample=Samples/hard.wav\n"));
    const auto* hit = sfzHit (id, 38);
    REQUIRE (hit != nullptr);
    REQUIRE (hit->layers.size() == 2);
    CHECK (hit->layers[0].hiVel == 99);
    CHECK (hit->layers[0].clips.at (0).pcm.empty());
}

TEST_CASE ("an SFZ patch plays through the voice: engine Sfz, the kit's id, a key and its controllers",
           "[sfz][kit][patch]")
{
    KitFolder k;
    k.flat ("Samples/closed.wav", 0.2f);
    k.flat ("Samples/open.wav", 0.6f);
    const auto id = uniqueId ("patch");
    REQUIRE (k.load (id,
                     "<group> key=42 amp_veltrack=0\n<region> locc4=64 sample=Samples/closed.wav\n"
                     "<region> hicc4=63 sample=Samples/open.wav\n"));
    dp::PatchDef p;
    p.engine = dp::EngineKind::Sfz;
    p.model = id;
    p.params = { { "key", 42.0f }, { "cc4", 127.0f } };
    const auto v = voiceParamsFromPatch (p);
    REQUIRE (v.has_value());
    Voice voice;
    voice.start (1.0f, 48000.0f, 1, *v);
    CHECK (voice.next() == Approx (0.2f).margin (1e-3)); // the closed one: CC4 at 127
    p.params = { { "key", 42.0f }, { "colour", 1.0f } };
    CHECK_FALSE (voiceParamsFromPatch (p).has_value()); // a parameter it does not know: refused
    p.params = { { "key", 41.0f } };
    CHECK_FALSE (voiceParamsFromPatch (p).has_value()); // a silent key
}

TEST_CASE ("a pitch past six octaves either way is no sound, not a huge table", "[sfzkit][robust]")
{
    const std::vector<float> in (4800, 0.5f);
    CHECK_FALSE (dp::synth::resampleOffline (in, 2.0).empty()); // an octave up plays
    CHECK_FALSE (dp::synth::resampleOffline (in, 1.0 / 64.0).empty());
    // pitch_keytrack=1200 at key 127 asks 2^127: refused before a filter of that width.
    CHECK (dp::synth::resampleOffline (in, std::pow (2.0, 127.0)).empty());
    CHECK (dp::synth::resampleOffline (in, std::pow (2.0, -127.0)).empty());
    CHECK (dp::synth::resampleOffline (in, 65.0).empty());
}
