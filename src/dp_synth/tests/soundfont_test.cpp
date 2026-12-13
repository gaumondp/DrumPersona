// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// SoundFont 2 kits: a file's presets and keys are read, a key's hit is the file's own sound
// (TinySoundFont, rendered off the audio thread), and the voice plays it back without
// allocating, louder for a harder hit.

#include "dp_synth/pad_mix.hpp"
#include "dp_synth/sound_board.hpp"
#include "dp_synth/sound_measure.hpp"
#include "dp_synth/soundfont.hpp"
#include "dp_synth/voice.hpp"

#include "alloc_counter.hpp"
#include "test_soundfont.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using namespace dp::synth;
using Catch::Approx;

namespace
{
constexpr float kRate = 48000.0f;

/** A temporary file name of this process alone: ctest runs the tests in parallel processes. */
std::filesystem::path ownTempFile (const std::string& stem)
{
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / (stem + "-" + std::to_string (ticks) + ".sf2");
}

/** The test SoundFont, written once to a temporary file and loaded under an id. */
std::string loadedTestFont()
{
    static const std::string id = [] {
        const auto path = ownTempFile ("dp-synth-test");
        const auto bytes = test::testSoundFont();
        std::ofstream (path, std::ios::binary).write ((const char*) bytes.data(), (std::streamsize) bytes.size());
        REQUIRE (loadSoundFont ("tstsf2aa", path.string()));
        return std::string ("tstsf2aa");
    }();
    return id;
}

dp::PatchDef sfPatch (int bank, int preset, int key)
{
    dp::PatchDef p;
    p.engine = dp::EngineKind::SoundFont;
    p.model = loadedTestFont();
    p.params = { { "bank", (float) bank }, { "preset", (float) preset }, { "key", (float) key } };
    return p;
}
} // namespace

TEST_CASE ("a SoundFont file's presets and the keys they cover are read; anything else is refused", "[soundfont]")
{
    const auto info = readSoundFont (test::testSoundFont());
    REQUIRE (info.error.empty());
    REQUIRE (info.presets.size() == 2);
    const auto& drums = info.presets[0].bank == 128 ? info.presets[0] : info.presets[1];
    const auto& melodic = info.presets[0].bank == 128 ? info.presets[1] : info.presets[0];
    CHECK (drums.name == "Test drums");
    CHECK (drums.bank == 128);
    CHECK (drums.preset == 0);
    CHECK (drums.keys == std::vector<int>{ 36, 38, 40, 41 });
    CHECK (melodic.name == "Test melodic");
    CHECK (melodic.bank == 0);
    CHECK (melodic.preset == 1);

    CHECK_FALSE (readSoundFont ({}).error.empty());
    const std::string text = "RIFF not a soundfont at all";
    CHECK_FALSE (readSoundFont (std::vector<std::uint8_t> (text.begin(), text.end())).error.empty());
    auto cut = test::testSoundFont();
    cut.resize (cut.size() / 2);
    CHECK_FALSE (readSoundFont (cut).error.empty());
}

TEST_CASE ("a SoundFont's drum kits come from its first drum bank, each once", "[soundfont]")
{
    const auto preset = [] (int bank, int number, const char* name) {
        SoundFontPreset p;
        p.bank = bank;
        p.preset = number;
        p.name = name;
        return p;
    };
    const auto names = [] (const std::vector<SoundFontPreset>& ps) {
        std::vector<std::string> out;
        for (const auto& p : ps) out.push_back (p.name);
        return out;
    };
    // As GeneralUser GS: every kit in bank 120 and again in 128, among 270 melodic presets.
    SoundFontInfo gm;
    gm.presets = { preset (0, 0, "Piano"), preset (120, 0, "Standard 1 Kit"), preset (120, 8, "Room Kit"),
                   preset (128, 0, "Standard 1"), preset (128, 8, "Room") };
    CHECK (names (drumPresets (gm)) == std::vector<std::string>{ "Standard 1", "Room" });
    SoundFontInfo gs; // kits in 120 only
    gs.presets = { preset (0, 0, "Piano"), preset (120, 0, "Standard") };
    CHECK (names (drumPresets (gs)) == std::vector<std::string>{ "Standard" });
    SoundFontInfo xg;
    xg.presets = { preset (120, 0, "GS"), preset (127, 0, "XG") };
    CHECK (names (drumPresets (xg)) == std::vector<std::string>{ "XG" });
    SoundFontInfo kitOnly; // a drum kit file that keeps its kit in bank 0
    kitOnly.presets = { preset (0, 0, "MuldjordKit") };
    CHECK (names (drumPresets (kitOnly)) == std::vector<std::string>{ "MuldjordKit" });
}

TEST_CASE ("a SoundFont key plays the file's own sound: a low kick on 36, a noise snare on 38, none elsewhere",
           "[soundfont]")
{
    const auto kick = voiceParamsFromPatch (sfPatch (128, 0, 36));
    const auto snare = voiceParamsFromPatch (sfPatch (128, 0, 38));
    REQUIRE (kick.has_value());
    REQUIRE (snare.has_value());
    const auto k = measure (renderHit (*kick, 1.0f, kRate), kRate);
    const auto s = measure (renderHit (*snare, 1.0f, kRate), kRate);
    INFO ("kick: pitch " << k.pitch << " Hz, length " << k.length << " s; snare: flatness " << s.flatness
                         << ", centroid " << s.centroid);
    CHECK (k.pitch >= 40.0f);
    CHECK (k.pitch <= 80.0f);       // the sample settles at 50 Hz
    CHECK (k.length >= 0.25f);      // the 2 s release lets it ring out (released once its attack is done)
    CHECK (k.flatness < 0.05f);
    CHECK (s.flatness > 0.3f);
    CHECK (s.centroid > 2000.0f);
    CHECK (k.peak < 0.89f);

    CHECK_FALSE (voiceParamsFromPatch (sfPatch (128, 0, 42)).has_value()); // no sample there
    CHECK_FALSE (voiceParamsFromPatch (sfPatch (128, 9, 36)).has_value()); // no such preset
    auto unknown = sfPatch (128, 0, 36);
    unknown.model = "notloadd";
    CHECK_FALSE (voiceParamsFromPatch (unknown).has_value());
    auto odd = sfPatch (128, 0, 36);
    odd.params.emplace_back ("algorithm", 3.0f);
    CHECK_FALSE (voiceParamsFromPatch (odd).has_value()); // not a SoundFont parameter
}

TEST_CASE ("a sample patch's Tune plays it higher or lower, as an FM patch's, and adds to the card's", "[soundfont]")
{
    const auto at = [] (float patchTune, float cardTune) {
        auto patch = sfPatch (128, 0, 36); // the 50 Hz kick
        patch.macros.tune = patchTune;
        auto params = *voiceParamsFromPatch (patch);
        params.speed = tuneSpeed (cardTune);
        return measure (renderHit (params, 1.0f, kRate), kRate);
    };
    const auto base = at (0.5f, 0.5f), up = at (0.75f, 0.5f), down = at (0.25f, 0.5f);
    INFO ("pitch " << down.pitch << " / " << base.pitch << " / " << up.pitch << " Hz");
    // +-6 semitones (the kick sweeps, so its measured pitch moves a little less than x1.41)
    CHECK (up.pitch > 1.2f * base.pitch);
    CHECK (down.pitch < base.pitch / 1.2f);
    CHECK (down.length > 1.3f * base.length); // slower: longer
    CHECK (at (0.75f, 0.25f).pitch == Catch::Approx (base.pitch).epsilon (0.05));     // the card's undoes it
}

TEST_CASE ("a SoundFont hit is the same every time, louder for a harder hit, and shorter with Decay", "[soundfont]")
{
    const auto kick = *voiceParamsFromPatch (sfPatch (128, 0, 36));
    CHECK (renderHit (kick, 0.8f, kRate) == renderHit (kick, 0.8f, kRate));
    const auto hard = measure (renderHit (kick, 1.0f, kRate), kRate);
    const auto soft = measure (renderHit (kick, 0.3f, kRate), kRate);
    CHECK (soft.peak < 0.8f * hard.peak);
    auto shortest = kick;
    setDecayStretch (shortest, decayStretch (0.0f));
    const auto cut = measure (renderHit (shortest, 1.0f, kRate), kRate);
    CHECK (cut.length < 0.5f * hard.length);
    CHECK (cut.tailEnd <= 0.002f); // faded, not cut
}

TEST_CASE ("a SoundFont drum with an attack sounds at every velocity, not only the hardest", "[soundfont]")
{
    // Found on a real kit (a Power kit's snare): its layers below velocity 121 ramp in over a few
    // ms. Released one sample after the strike, they faded out from almost nothing (-60 dB): the
    // pad flashed and the ghost notes were silent. The note is held through the attack.
    const auto plain = *voiceParamsFromPatch (sfPatch (128, 0, 38));
    const auto ramped = *voiceParamsFromPatch (sfPatch (128, 0, 41)); // the same snare, a 10 ms attack
    for (const float v : { 0.2f, 0.5f, 0.75f, 1.0f })
    {
        INFO ("velocity " << v);
        CHECK (measure (renderHit (ramped, v, kRate), kRate).peak
               > 0.5f * measure (renderHit (plain, v, kRate), kRate).peak);
    }
}

TEST_CASE ("a SoundFont pad on the board does not allocate on the audio path", "[soundfont][rt]")
{
    Voicing voicing;
    voicing.pads[0].hasVoice = true;
    voicing.pads[0].params = *voiceParamsFromPatch (sfPatch (128, 0, 36));
    voicing.pads[1].hasVoice = true;
    voicing.pads[1].params = *voiceParamsFromPatch (sfPatch (128, 0, 38));
    SoundBoard board;
    board.prepare (44100.0f, 512);
    std::vector<float> l (512), r (512);
    gAllocations = 0;
    gCounting = true;
    for (int b = 0; b < 60; ++b)
    {
        board.beginBlock();
        board.queue (0, 1.0f, b * 7 % 512);
        board.queue (1, 0.6f, b * 13 % 512);
        board.render (voicing, true, dp::PieceMask::all(), l.data(), r.data(), 512);
    }
    gCounting = false;
    CHECK (gAllocations == 0);
}

TEST_CASE ("a hit that never ends is cut at 10 s, faded, and leaks nothing into the next hit rendered", "[soundfont]")
{
    // Found on a real kit: a cymbal cut at the cap kept fading into the next key rendered, so a
    // key sounded a little different depending on which key had been rendered before it.
    const auto path = ownTempFile ("dp-synth-test-order");
    const auto bytes = test::testSoundFont();
    std::ofstream (path, std::ios::binary).write ((const char*) bytes.data(), (std::streamsize) bytes.size());
    REQUIRE (loadSoundFont ("tstorder", path.string()));
    REQUIRE (loadSoundFont ("tstfresh", path.string()));
    const auto* looping = soundFontHit ("tstorder", 128, 0, 40); // first: the loop that hits the cap
    const auto* after = soundFontHit ("tstorder", 128, 0, 36);
    const auto* fresh = soundFontHit ("tstfresh", 128, 0, 36); // the same key, nothing rendered before it
    REQUIRE (looping != nullptr);
    REQUIRE (after != nullptr);
    REQUIRE (fresh != nullptr);
    REQUIRE (after->layers.size() == 4);
    REQUIRE (fresh->layers.size() == 4);
    REQUIRE (looping->layers.size() == 4);
    for (std::size_t l = 0; l < 4; ++l)
    {
        INFO ("layer " << l);
        const auto& a = after->layers[l].clips.at (0);
        const auto& f = fresh->layers[l].clips.at (0);
        CHECK (a.pcm == f.pcm);
        CHECK (a.scale == f.scale);
        const auto& cut = looping->layers[l].clips.at (0);
        REQUIRE_FALSE (cut.pcm.empty());
        CHECK (cut.pcm.size() >= (std::size_t) (9 * 48000)); // it did reach the cap
        CHECK (cut.pcm.size() <= (std::size_t) (10 * 48000));
        CHECK (std::abs ((float) cut.pcm.back() * cut.scale) < 1.0e-3f); // faded, not cut
    }
}

namespace
{
/** A clip of one sample at `value` (its first sample names it). */
SampleClip oneSample (float value) { return toClip ({ value }); }

/**
 * The first sample a hit plays.
 * @param hit the hit.
 * @param velocity 0..1.
 * @param strike the pad's strikes so far.
 * @param seed the voice's seed.
 * @return the sample, or nothing when the engine plays nothing.
 */
std::optional<float> firstSample (const SampleHit& hit, float velocity, std::uint32_t strike = 0,
                                  std::uint32_t seed = 1)
{
    SampleParams p;
    p.hit = &hit;
    p.strike = strike;
    SampleEngine e;
    e.start (velocity, 48000.0f, seed, p);
    if (e.done()) return std::nullopt;
    return e.next();
}
} // namespace

TEST_CASE ("an SFZ hit: its velocity layers, its round robin in sequence, and its veltrack curve", "[sample][sfz]")
{
    SampleHit hit;
    SampleLayer soft; // velocities 1..63: two strikes alternate
    soft.hiVel = 63;
    soft.seqLength = 2;
    soft.veltrack = 0.0f; // amp_veltrack=0: the same level whatever the velocity
    soft.clips = { oneSample (0.1f), oneSample (0.2f) };
    SampleLayer hard;
    hard.veltrack = 1.0f; // the SFZ default: (v)^2
    hard.clips = { oneSample (0.8f) };
    hit.layers = { soft, hard };

    // Level 0.5 (the default macro) is the file's own level: x 2 x 0.5.
    CHECK (*firstSample (hit, 0.3f, 0) == Approx (0.1f).margin (1e-4));
    CHECK (*firstSample (hit, 0.3f, 1) == Approx (0.2f).margin (1e-4)); // the next strike, the next clip
    CHECK (*firstSample (hit, 0.3f, 2) == Approx (0.1f).margin (1e-4));
    CHECK (*firstSample (hit, 0.45f, 0) == Approx (0.1f).margin (1e-4)); // veltrack 0: no softer
    CHECK (*firstSample (hit, 1.0f) == Approx (0.8f).margin (1e-4));
    CHECK (*firstSample (hit, 0.75f) == Approx (0.8f * 0.75f * 0.75f).margin (1e-3)); // (v)^2
}

TEST_CASE ("an SFZ hit's random round robin follows the seed and its slices' widths", "[sample][sfz]")
{
    SampleHit hit;
    SampleLayer l;
    l.veltrack = 0.0f;
    l.randHi = { 0.25f, 1.0f };
    l.clips = { oneSample (0.1f), oneSample (0.6f) };
    hit.layers = { l };
    int first = 0;
    for (std::uint32_t seed = 0; seed < 4000; ++seed) first += *firstSample (hit, 1.0f, 0, seed) < 0.3f ? 1 : 0;
    CHECK (first > 800); // a quarter of 4000, within a few percent
    CHECK (first < 1200);
    CHECK (firstSample (hit, 1.0f, 0, 77) == firstSample (hit, 1.0f, 0, 77)); // the same seed, the same clip
}

TEST_CASE ("a silent round robin step plays nothing, never another step", "[sample][sfz]")
{
    SampleHit hit;
    SampleLayer l;
    l.seqLength = 2;
    l.clips = { oneSample (0.5f), SampleClip{} };
    hit.layers = { l };
    CHECK (firstSample (hit, 1.0f, 0).has_value());
    CHECK_FALSE (firstSample (hit, 1.0f, 1).has_value());
}
