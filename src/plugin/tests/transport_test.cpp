// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The real processBlock under a host transport with meter AND tempo changes:
// a fake play head reports what VST3 (bar start, no bar number) or CLAP (bar
// start + bar number) send, block by block, as Reaper would play a song.

#include "PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <functional>
#include <thread>
#include <vector>

namespace
{
// 4 bars 4/4 at 120, 3 bars 7/8 at 140, 3 bars 3/4 at 90, 2 bars 5/4 at 110:
// three meter AND tempo changes.
struct Section
{
    int fromBar;
    int num, den;
    double bpm;
};
const Section kSong[] = { { 0, 4, 4, 120.0 }, { 4, 7, 8, 140.0 }, { 7, 3, 4, 90.0 }, { 10, 5, 4, 110.0 } };
constexpr int kBars = 12;

const Section& sectionOf (int bar)
{
    const Section* s = &kSong[0];
    for (const auto& k : kSong)
        if (k.fromBar <= bar) s = &k;
    return *s;
}
double quarters (int bar) { return sectionOf (bar).num * 4.0 / sectionOf (bar).den; }
double barStartPpq (int bar)
{
    double p = 0.0;
    for (int b = 0; b < bar; ++b) p += quarters (b);
    return p;
}

// The play head a host gives the plugin for the block starting at `ppq`.
struct FakeHost : juce::AudioPlayHead
{
    double ppq = 0.0;
    bool sendsBarNumber = false; // CLAP yes, VST3 no
    juce::Optional<PositionInfo> getPosition() const override
    {
        int bar = 0;
        while (bar + 1 < kBars && barStartPpq (bar + 1) <= ppq + 1e-9) ++bar;
        const auto& s = sectionOf (bar);
        PositionInfo p;
        p.setIsPlaying (true);
        p.setPpqPosition (ppq);
        p.setBpm (s.bpm);
        p.setTimeSignature (TimeSignature{ s.num, s.den });
        p.setPpqPositionOfLastBarStart (barStartPpq (bar));
        if (sendsBarNumber) p.setBarCount (bar);
        return p;
    }
};

/**
 * Play the whole song through processBlock, realtime-paced so the worker keeps
 * up, and return every note-on's host position (quarter notes).
 * @param sendsBarNumber CLAP-like (true) or VST3-like (false) transport.
 * @return note-on positions.
 */
std::vector<double> playSong (bool sendsBarNumber,
                              const std::function<void (DrumPersonaProcessor&)>& afterPlay = nullptr)
{
    DrumPersonaProcessor proc;
    FakeHost host;
    host.sendsBarNumber = sendsBarNumber;
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);
    std::vector<double> hits;
    while (host.ppq < barStartPpq (kBars))
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        const double bpm = host.getPosition()->getBpm().orFallback (120.0);
        const double quartersPerSample = bpm / 60.0 / sr;
        for (const auto m : midi)
            if (m.getMessage().isNoteOn()) hits.push_back (host.ppq + m.samplePosition * quartersPerSample);
        host.ppq += block * quartersPerSample;
        std::this_thread::sleep_for (std::chrono::milliseconds (2)); // let the worker compose ahead
    }
    proc.releaseResources();
    if (afterPlay) afterPlay (proc);
    return hits;
}
} // namespace

TEST_CASE ("three meter and tempo changes: every host downbeat gets its hit", "[transport]")
{
    for (const bool clap : { false, true })
    {
        INFO ((clap ? "CLAP-like (bar number sent)" : "VST3-like (bar start only)"));
        const auto hits = playSong (clap);
        REQUIRE_FALSE (hits.empty());
        // From bar 1 on (bar 0 may land before the worker's first window), a
        // hit within a feel's reach (40 ms) of each host bar start. The old
        // ppq / quarters-per-bar count put the 7/8 downbeats half a beat off.
        for (int bar = 1; bar < kBars; ++bar)
        {
            const double at = barStartPpq (bar);
            const double tol = 0.040 * sectionOf (bar).bpm / 60.0; // 40 ms in quarter notes
            bool hit = false;
            for (const double h : hits) hit = hit || std::abs (h - at) <= tol;
            INFO ("bar " << bar + 1 << " (" << sectionOf (bar).num << "/" << sectionOf (bar).den << ")");
            CHECK (hit);
        }
    }
}

TEST_CASE ("after playing it, the .mid and the analysis JSON carry the three changes", "[transport][export]")
{
    for (const bool clap : { false, true })
    {
        INFO ((clap ? "CLAP-like" : "VST3-like"));
        juce::MidiFile mid;
        juce::var json;
        playSong (clap, [&] (DrumPersonaProcessor& proc) {
            const auto file = juce::File::createTempFile (".mid");
            INFO (proc.exportMidiFile (file, 120.0).toStdString());
            juce::FileInputStream in (file);
            REQUIRE (in.openedOk());
            REQUIRE (mid.readFrom (in));
            file.deleteFile();
            json = juce::JSON::parse (proc.describeSongJson());
        });

        // The .mid: SMF 1.0 time signature + tempo metas at each change.
        const int ppq = mid.getTimeFormat();
        REQUIRE (ppq > 0);
        std::vector<std::pair<double, int>> sigs; // (tick, num * 100 + den)
        std::vector<std::pair<double, double>> tempos;
        std::vector<double> noteOns;
        for (int t = 0; t < mid.getNumTracks(); ++t)
            for (const auto* e : *mid.getTrack (t))
            {
                const auto& m = e->message;
                if (m.isTimeSignatureMetaEvent())
                {
                    int n = 0, d = 0;
                    m.getTimeSignatureInfo (n, d);
                    sigs.push_back ({ m.getTimeStamp(), n * 100 + d });
                }
                if (m.isTempoMetaEvent())
                    tempos.push_back ({ m.getTimeStamp(), 60.0 / m.getTempoSecondsPerQuarterNote() });
                if (m.isNoteOn()) noteOns.push_back (m.getTimeStamp() / ppq); // quarter notes
            }
        REQUIRE (sigs.size() >= 4);
        for (std::size_t k = 0; k < 4; ++k)
        {
            const auto& s = kSong[k];
            INFO ("change at bar " << s.fromBar + 1);
            CHECK (std::abs (sigs[k].first - barStartPpq (s.fromBar) * ppq) < 0.5); // on the bar's tick
            CHECK (sigs[k].second == s.num * 100 + s.den);
            REQUIRE (k < tempos.size());
            CHECK (std::abs (tempos[k].first - barStartPpq (s.fromBar) * ppq) < 0.5);
            CHECK (std::abs (tempos[k].second - s.bpm) < 0.01);
        }
        // Its notes sit on the same downbeats playback hit.
        for (int bar = 1; bar < kBars; ++bar)
        {
            const double tol = 0.040 * sectionOf (bar).bpm / 60.0;
            bool hit = false;
            for (const double q : noteOns) hit = hit || std::abs (q - barStartPpq (bar)) <= tol;
            INFO ("bar " << bar + 1);
            CHECK (hit);
        }

        // The JSON: each bar says its own meter, tempo and grid.
        bool seen7 = false, seen3 = false;
        for (const auto& part : *json["partsData"].getArray())
            for (const auto& b : *part["barsData"].getArray())
            {
                const int bar = b["bar"];
                if (bar >= kBars) continue;
                const auto& s = sectionOf (bar);
                INFO ("json bar " << bar + 1);
                CHECK ((int) b["meterNum"] == s.num);
                CHECK ((int) b["meterDen"] == s.den);
                CHECK (std::abs ((double) b["bpm"] - s.bpm) < 0.01);
                seen7 = seen7 || s.num == 7;
                seen3 = seen3 || s.num == 3;
            }
        CHECK ((seen7 && seen3));
    }
}

TEST_CASE ("every MIDI event stays inside its block, note-offs included", "[transport][midi]")
{
    // A hit on the last sample of a block used to get its note-off one past the
    // end. Small odd blocks make that happen often.
    DrumPersonaProcessor proc;
    FakeHost host;
    constexpr double sr = 48000.0;
    constexpr int block = 37;
    proc.setPlayHead (&host);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);
    int events = 0, outside = 0;
    for (int n = 0; host.ppq < 8.0; ++n)
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        for (const auto m : midi)
        {
            ++events;
            if (m.samplePosition < 0 || m.samplePosition >= block) ++outside;
        }
        host.ppq += block * 120.0 / 60.0 / sr;
        if (n % 14 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (2)); // let the worker compose ahead
    }
    CHECK (events > 0);
    CHECK (outside == 0);
}

TEST_CASE ("incoming MIDI is consumed, not passed through to the output", "[transport][midi]")
{
    DrumPersonaProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 10);
    midi.addEvent (juce::MidiMessage::noteOff (1, 36), 20);
    proc.processBlock (audio, midi);
    CHECK (midi.isEmpty());
}

namespace
{
// A plain 4/4 song at 120 (no meter change): the host bar is ppq / 4.
struct PlainHost : juce::AudioPlayHead
{
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (true);
        p.setPpqPosition (ppq);
        p.setBpm (120.0);
        p.setTimeSignature (TimeSignature{ 4, 4 });
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        return p;
    }
};

/**
 * Bounce [fromBar, toBar) of the default song, its Verse lengthened to 40
 * repeats so bar 40 is far past the window composed at start-up.
 * @return the note-ons per bar.
 */
std::vector<int> bounce (int fromBar, int toBar, std::vector<int>* expected = nullptr)
{
    DrumPersonaProcessor proc;
    for (std::size_t i = 0; i < proc.structure_.size(); ++i) proc.setPartReps (i, 16);
    PlainHost host;
    host.ppq = fromBar * 4.0;
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.setNonRealtime (true);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);
    std::vector<int> perBar ((std::size_t) (toBar - fromBar), 0);
    const double quartersPerSample = 120.0 / 60.0 / sr;
    while (host.ppq < toBar * 4.0)
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi); // as fast as it goes: no pause for the worker
        for (const auto m : midi)
            if (m.getMessage().isNoteOn())
            {
                const auto bar = (int) std::floor ((host.ppq + m.samplePosition * quartersPerSample) / 4.0 + 1e-9);
                if (bar >= fromBar && bar < toBar) ++perBar[(std::size_t) (bar - fromBar)];
            }
        host.ppq += block * quartersPerSample;
    }
    proc.releaseResources();
    if (expected)
    {
        // What the engine composes for those bars (the analysis JSON: the playback path).
        expected->assign (perBar.size(), 0);
        const auto json = juce::JSON::parse (proc.describeSongJson());
        int absBar = 0;
        for (const auto& part : *json["partsData"].getArray())
            for (const auto& b : *part["barsData"].getArray())
            {
                if (absBar >= fromBar && absBar < toBar)
                    (*expected)[(std::size_t) (absBar - fromBar)] = b["events"].getArray()->size();
                ++absBar;
            }
    }
    return perBar;
}
} // namespace

TEST_CASE ("a bounce started mid-song, as fast as it goes, plays every note, the same each time",
           "[transport][offline]")
{
    std::vector<int> expected;
    const auto first = bounce (40, 44, &expected);
    const auto second = bounce (40, 44);
    CHECK (first == second);
    // Every composed hit played, none lost to a worker that could not keep up
    // (before the fix this bounce was silent: 0 notes). Counted per bar by play
    // time, a hit pulled ahead of a bar line lands in the bar before: compare
    // the totals, within that one stray at each end of the range.
    int played = 0, composed = 0;
    for (std::size_t b = 0; b < first.size(); ++b)
    {
        CHECK (first[b] > 0);
        played += first[b];
        composed += expected[b];
    }
    CHECK (std::abs (played - composed) <= 2);
}

namespace
{
struct StoppableHost : PlainHost
{
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        auto p = PlainHost::getPosition();
        p->setIsPlaying (playing);
        return p;
    }
};
} // namespace

TEST_CASE ("located while stopped, play starts with its downbeat", "[transport][locate]")
{
    DrumPersonaProcessor proc;
    for (std::size_t i = 0; i < proc.structure_.size(); ++i) proc.setPartReps (i, 16);
    StoppableHost host;
    host.ppq = 40 * 4.0; // the user clicks bar 40, far from the window composed at start-up
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.prepareToPlay (48000.0, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);
    juce::MidiBuffer midi;
    proc.processBlock (audio, midi); // stopped: a block or two while the user reaches for play
    std::this_thread::sleep_for (std::chrono::milliseconds (100));
    proc.processBlock (audio, midi);

    host.playing = true;
    midi.clear();
    proc.processBlock (audio, midi); // the very first block of play
    bool downbeat = false;
    for (const auto m : midi) downbeat = downbeat || (m.getMessage().isNoteOn() && m.samplePosition < 32);
    CHECK (downbeat);
    proc.releaseResources();
}
