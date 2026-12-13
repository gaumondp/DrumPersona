// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The rhythm visualizer's data under a real host transport: the processor
// publishes the playhead's place in the bar, and rhythmFrame() turns the
// sounding bar into polygons in the HOST's signature.

#include "PluginProcessor.h"
#include "RhythmPanel.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <optional>
#include <thread>

namespace
{
// A host playing 5/4 at 120 BPM from ppq 0 (VST3-like: bar start, no bar number).
struct FiveFourHost : juce::AudioPlayHead
{
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (true);
        p.setPpqPosition (ppq);
        p.setBpm (120.0);
        p.setTimeSignature (TimeSignature{ 5, 4 });
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 5.0) * 5.0);
        return p;
    }
};
} // namespace

TEST_CASE ("before the first play the visualizer shows pale pads in the style's signature", "[rhythm]")
{
    DrumPersonaProcessor proc;
    const auto f = proc.rhythmFrame();
    CHECK_FALSE (f.hasBar);
    CHECK_FALSE (f.playing);
    CHECK_FALSE (f.view.pads.empty());
    CHECK (f.view.beats > 0);
    for (const auto& pad : f.view.pads) CHECK (pad.beats.empty());
}

TEST_CASE ("while a 5/4 host plays, the frame is a pentagon with the sounding bar's hits and a moving playhead",
           "[rhythm]")
{
    DrumPersonaProcessor proc;
    FiveFourHost host;
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);

    // Play to the middle of the second bar (ppq 7.5 = half of bar 5..10).
    const double quartersPerSample = 120.0 / 60.0 / sr;
    float lastPhase = -1.0f;
    bool phaseOnlyGrows = true;
    while (host.ppq < 7.5)
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        const float phase = proc.barPhase_.load();
        if (host.ppq >= 5.0)
        {
            phaseOnlyGrows = phaseOnlyGrows && phase >= lastPhase;
            lastPhase = phase;
        }
        host.ppq += block * quartersPerSample;
        std::this_thread::sleep_for (std::chrono::milliseconds (2)); // let the worker compose ahead
    }
    proc.releaseResources();

    const auto f = proc.rhythmFrame();
    CHECK (f.playing);
    CHECK (f.hasBar);
    CHECK (f.view.beats == 5);
    CHECK (f.view.groupStart.size() == 5);
    CHECK (f.phase == Catch::Approx (0.5f).margin (0.05f));
    CHECK (phaseOnlyGrows);
    std::size_t hits = 0;
    for (const auto& pad : f.view.pads) hits += pad.beats.size();
    CHECK (hits > 0);
}

TEST_CASE ("the panel draws the playing frame (PNG for review when DP_UI_SNAPSHOT_DIR is set)", "[rhythm][snapshot]")
{
    DrumPersonaProcessor proc;
    FiveFourHost host;
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);
    while (host.ppq < 7.0)
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        host.ppq += block * 120.0 / 60.0 / sr;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    proc.releaseResources();

    dp::ui::RhythmPanel panel (proc,
                               [] (dp::Piece p) { return juce::String (std::string (dp::toString (p)).c_str()); });
    panel.setSize (720, 520);
    const auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
    REQUIRE (img.isValid());
    bool varied = false;
    const auto first = img.getPixelAt (0, 0);
    for (int y = 0; y < img.getHeight() && ! varied; y += 5)
        for (int x = 0; x < img.getWidth() && ! varied; x += 5) varied = img.getPixelAt (x, y) != first;
    CHECK (varied);

    const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (outDir.isNotEmpty())
    {
        const auto file = juce::File (outDir).getChildFile ("rhythm-visualizer-5-4.png");
        juce::File (outDir).createDirectory();
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
    }
}

TEST_CASE ("when the host stops calling processBlock the visualizer stops playing", "[rhythm][stop]")
{
    DrumPersonaProcessor proc;
    FiveFourHost host;
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);
    for (int i = 0; i < 20; ++i)
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        host.ppq += block * 120.0 / 60.0 / sr;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    CHECK (proc.rhythmFrame().playing); // blocks keep coming: playing

    // Some hosts stop processing an idle instrument: playing_ stays true as it was
    // left, but no block arrives any more. The visualizer must notice.
    std::this_thread::sleep_for (std::chrono::milliseconds (500));
    CHECK_FALSE (proc.rhythmFrame().playing);

    // The host runs again: playing again.
    juce::MidiBuffer midi;
    audio.clear();
    proc.processBlock (audio, midi);
    CHECK (proc.rhythmFrame().playing);
}

TEST_CASE ("each block publishes where the playhead is, when, and how fast the bar goes", "[rhythm][playclock]")
{
    DrumPersonaProcessor proc;
    FiveFourHost host;
    host.ppq = 7.5; // the middle of the bar that starts at ppq 5
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);
    juce::MidiBuffer midi;
    const double before = juce::Time::getMillisecondCounterHiRes() * 0.001;
    proc.processBlock (audio, midi);
    const double after = juce::Time::getMillisecondCounterHiRes() * 0.001;

    const auto p = proc.playClock_.read();
    CHECK (p.bar == 1);
    CHECK (p.phase == Catch::Approx (0.5).margin (1e-6));
    CHECK (p.barsPerSecond == Catch::Approx (0.4)); // 120 BPM = 2 quarters/s, 5 quarters a bar
    CHECK (p.horizonSeconds == Catch::Approx (block / sr));
    CHECK (p.atSeconds >= before);
    CHECK (p.atSeconds <= after);
}

TEST_CASE ("the visualizer's playhead moves on from the last block with the clock, never past the next one",
           "[rhythm][playclock]")
{
    DrumPersonaProcessor proc;
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    // A block that started 5 ms ago and lasts 10 ms, a bar every 2 s.
    proc.playClock_.publish (dp::PlayPoint{ 1, 0.25, 0.5, now - 0.005, 0.010 });
    const auto f = proc.rhythmFrame();
    CHECK (f.phase >= 0.25f + 0.0025f - 1e-6f); // at least the 5 ms since the block
    CHECK (f.phase <= 0.25f + 0.0050f + 1e-6f); // never beyond the block's own end
    // A host that has gone quiet: the playhead holds at the end of the block, it does not run on.
    proc.playClock_.publish (dp::PlayPoint{ 1, 0.25, 0.5, now - 10.0, 0.010 });
    CHECK (proc.rhythmFrame().phase == Catch::Approx (0.255f).margin (1e-6f));
}

TEST_CASE ("the visualizer's offset is this computer's: kept for every project, and Prefs does not reset it",
           "[rhythm][playclock][prefs]")
{
    // The suite's data folder (tests/main.cpp sets DP_DATA_DIR): start and end with no prefs file.
    const auto prefsFile =
        juce::File (juce::SystemStats::getEnvironmentVariable ("DP_DATA_DIR", {})).getChildFile ("prefs.xml");
    REQUIRE (prefsFile.getParentDirectory().getFullPathName().isNotEmpty());
    prefsFile.deleteFile();
    {
        DrumPersonaProcessor proc;
        CHECK (proc.visualOffsetMs() == 0);
        proc.setVisualOffsetMs (40);
        proc.setVisualOffsetMs (999); // clamped to the range
        CHECK (proc.visualOffsetMs() == 500);
        proc.setVisualOffsetMs (40);
        auto p = proc.prefs();
        p.visualOffsetMs = 0; // the Prefs window knows nothing of it
        proc.setPrefs (p, DrumPersonaProcessor::PrefsScope::Global);
        CHECK (proc.visualOffsetMs() == 40);
        proc.setPrefs (p, DrumPersonaProcessor::PrefsScope::Project);
        CHECK (proc.visualOffsetMs() == 40);
    }
    DrumPersonaProcessor again; // another project, the same computer
    CHECK (again.visualOffsetMs() == 40);
    prefsFile.deleteFile();
}

TEST_CASE ("the visualizer draws ahead of the block by the screen's delay plus the offset", "[rhythm][playclock]")
{
    DrumPersonaProcessor proc;
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    proc.playClock_.publish (dp::PlayPoint{ 1, 0.25, 0.5, now, 0.010 });
    // A lead of 100 ms at half a bar a second: 0.05 ahead of the block's start, at least.
    const auto f = proc.rhythmFrame (0.100);
    CHECK (f.phase >= 0.25f + 0.05f - 1e-4f);
    CHECK (f.phase <= 0.25f + 0.05f + 0.005f + 1e-4f);
}
