// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The two players of an instance: the drums and the percussion, each with its kit, its MIDI channel,
// its Mute and Solo, its Power (linked to the drums' by default), played by the real processBlock.

#include "PluginProcessor.h"
#include "sound_fixture.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <map>
#include <set>
#include <thread>

namespace
{
const juce::String kTeo = "yyt5qm2s";            // a percussionist
const juce::String kPercussionKit = "zfq1qh92";  // Percussion (Latin / hand)

/** A host playing 4/4 at 120 from bar 0. */
struct Host4 : juce::AudioPlayHead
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

/** The note-ons of each bar, by MIDI channel: notes[channel][bar]. */
using Notes = std::map<int, std::map<int, int>>;

/**
 * Play `bars` bars through processBlock, realtime-paced so the workers keep up.
 * @param proc the processor.
 * @param bars how many bars.
 * @return the note-ons, by channel and bar.
 */
Notes play (DrumPersonaProcessor& proc, int bars)
{
    Host4 host;
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.prepareToPlay (sr, block);
    // Stopped first, so both workers compose the first bars before the downbeat.
    juce::AudioBuffer<float> audio (2, block);
    Notes out;
    const double quartersPerSample = 120.0 / 60.0 / sr;
    while (host.ppq < bars * 4.0)
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        for (const auto m : midi)
            if (m.getMessage().isNoteOn())
            {
                const int bar = (int) ((host.ppq + m.samplePosition * quartersPerSample) / 4.0);
                ++out[m.getMessage().getChannel()][bar];
            }
        host.ppq += block * quartersPerSample;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    proc.setPlayHead (nullptr);
    return out;
}

/** @return the note-ons on `channel` from bar `from` on (bar 0 may beat the workers). */
int count (const Notes& n, int channel, int from = 1)
{
    int total = 0;
    if (const auto it = n.find (channel); it != n.end())
        for (const auto& [bar, k] : it->second)
            if (bar >= from) total += k;
    return total;
}

/** A processor with Teo on the percussion layer and its kit. */
void addTeo (DrumPersonaProcessor& proc)
{
    proc.setLayerPersona (DrumPersonaProcessor::LayerId::Percussion, kTeo);
    proc.setLayerKit (DrumPersonaProcessor::LayerId::Percussion, kPercussionKit);
}
} // namespace

using LayerId = DrumPersonaProcessor::LayerId;

TEST_CASE ("a new project has the drums only; a percussionist adds its own layer on channel 11", "[layers]")
{
    DrumPersonaProcessor proc;
    CHECK_FALSE (proc.hasLayer (LayerId::Percussion));
    CHECK (proc.layerChannel (LayerId::Drums) == 10);
    CHECK (proc.layerChannel (LayerId::Percussion) == 11);
    const auto alone = play (proc, 3);
    CHECK (count (alone, 10) > 0);
    CHECK (count (alone, 11) == 0);

    DrumPersonaProcessor both;
    addTeo (both);
    REQUIRE (both.hasLayer (LayerId::Percussion));
    CHECK (both.layer (LayerId::Percussion).loadedKit == kPercussionKit);
    CHECK (both.drums().loadedKit != kPercussionKit); // each layer its own kit
    const auto n = play (both, 3);
    CHECK (count (n, 10) > 0);
    CHECK (count (n, 11) > 0);

    both.setLayerPersona (LayerId::Percussion, {}); // taken out: the layer is empty again
    CHECK_FALSE (both.hasLayer (LayerId::Percussion));
}

TEST_CASE ("a layer's Mute and Solo silence the other player, its MIDI included", "[layers]")
{
    DrumPersonaProcessor proc;
    addTeo (proc);
    proc.setLayerMuted (LayerId::Drums, true);
    auto n = play (proc, 3);
    CHECK (count (n, 10) == 0);
    CHECK (count (n, 11) > 0);

    proc.setLayerMuted (LayerId::Drums, false);
    proc.setLayerSoloed (LayerId::Drums, true);
    n = play (proc, 3);
    CHECK (count (n, 10) > 0);
    CHECK (count (n, 11) == 0);
    // Mute wins over Solo.
    proc.setLayerMuted (LayerId::Drums, true);
    CHECK_FALSE (proc.layerHeard (LayerId::Drums));
    CHECK_FALSE (proc.layerHeard (LayerId::Percussion));
}

TEST_CASE ("a part can leave the percussion out", "[layers]")
{
    DrumPersonaProcessor proc;
    addTeo (proc);
    // The default song starts with a 2-bar intro: no percussion in it.
    proc.setPartPercussionPlays (0, false);
    const auto n = play (proc, 4);
    CHECK (count (n, 11, 1) - count (n, 11, 2) == 0); // bar 1, in the intro: none
    CHECK (count (n, 11, 2) > 0);                     // the verse: it plays
    CHECK (count (n, 10) > 0);
}

TEST_CASE ("linked, the percussion's Power follows the drums' with its offset", "[layers]")
{
    DrumPersonaProcessor proc;
    addTeo (proc);
    auto set = [&proc] (const char* id, float v) {
        auto* p = proc.apvts.getParameter (id);
        REQUIRE (p != nullptr);
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    };
    CHECK (proc.powerLinked());
    set ("power", 0.85f);
    proc.setPercussionPowerOffset (-0.10f);
    set ("percPower", 0.30f); // its own automation is not read while linked
    CHECK (proc.layerPower (LayerId::Percussion) == Catch::Approx (0.75f));
    set ("power", 0.95f);
    proc.setPercussionPowerOffset (0.20f); // held in 0..1
    CHECK (proc.layerPower (LayerId::Percussion) == Catch::Approx (1.0f));

    // Unlinked, it starts from what it played linked, then follows its own Power.
    proc.structure_.at (2)->powerOffset = 0.2f;
    proc.setPowerLinked (false);
    CHECK (proc.layerPower (LayerId::Percussion) == Catch::Approx (1.0f));
    CHECK (proc.structure_.parts()[2].percussion.powerOffset == Catch::Approx (0.2f));
    set ("percPower", 0.30f);
    CHECK (proc.layerPower (LayerId::Percussion) == Catch::Approx (0.30f));
    CHECK (proc.layerPower (LayerId::Drums) == Catch::Approx (0.95f));
}

TEST_CASE ("the project keeps the percussion layer", "[layers]")
{
    juce::MemoryBlock saved;
    {
        DrumPersonaProcessor proc;
        addTeo (proc);
        proc.setLayerChannel (LayerId::Percussion, 12);
        proc.setPowerLinked (false);
        proc.setPercussionPowerOffset (-0.2f);
        proc.setPartPercussionPlays (1, false);
        proc.getStateInformation (saved);
    }
    DrumPersonaProcessor back;
    back.setStateInformation (saved.getData(), (int) saved.getSize());
    REQUIRE (back.hasLayer (LayerId::Percussion));
    CHECK (back.layer (LayerId::Percussion).loadedPersona == kTeo);
    CHECK (back.layer (LayerId::Percussion).loadedKit == kPercussionKit);
    CHECK (back.layerChannel (LayerId::Percussion) == 12);
    CHECK_FALSE (back.powerLinked());
    CHECK (back.percussionPowerOffset() == Catch::Approx (-0.2f));
    REQUIRE (back.structure_.size() > 1);
    CHECK_FALSE (back.structure_.parts()[1].percussion.plays);

    // A project saved without percussion opens without it.
    juce::MemoryBlock plain;
    DrumPersonaProcessor a;
    a.getStateInformation (plain);
    DrumPersonaProcessor b;
    addTeo (b);
    b.setStateInformation (plain.getData(), (int) plain.getSize());
    CHECK_FALSE (b.hasLayer (LayerId::Percussion));
}

TEST_CASE ("each layer has its volume, and the plug-in has 16 stereo outputs", "[layers][outputs]")
{
    DrumPersonaProcessor proc;
    REQUIRE (proc.getBusCount (false) == dp::kNumOutputs);
    CHECK (proc.getBus (false, 15)->getName() == "Out 16");
    CHECK_FALSE (proc.getBus (false, 1)->isEnabledByDefault()); // summed into the main output until the host asks
    auto layout = proc.getBusesLayout();
    layout.outputBuses.getReference (1) = juce::AudioChannelSet::stereo();
    CHECK (proc.checkBusesLayoutSupported (layout));
    layout.outputBuses.getReference (15) = juce::AudioChannelSet::create5point1();
    CHECK_FALSE (proc.checkBusesLayoutSupported (layout));

    CHECK (proc.layerGain (LayerId::Drums) == Catch::Approx (1.0f));
    auto* vol = proc.apvts.getParameter ("percVolume");
    REQUIRE (vol != nullptr);
    vol->setValueNotifyingHost (vol->convertTo0to1 (-6.0f));
    CHECK (proc.layerGain (LayerId::Percussion) == Catch::Approx (0.501f).margin (0.002));
    vol->setValueNotifyingHost (0.0f); // the bottom of the range is silence
    CHECK (proc.layerGain (LayerId::Percussion) == Catch::Approx (0.0f).margin (1e-6));
}

TEST_CASE ("the part tabs edit the edited layer: the percussion's pocket, fill and accents apart from the drums'",
           "[layers]")
{
    DrumPersonaProcessor proc;
    addTeo (proc);
    proc.setEditedLayer (LayerId::Percussion);
    dp::PartPocket pk;
    pk.pocketMs = 15.0f;
    proc.setPartPocketOverride (1, pk);
    proc.setPartAccents (1, 1.5f);
    dp::FillDials fill;
    fill.densityScale = 0.3f;
    proc.setPartFillOverride (1, fill);
    const auto& part = proc.structure_.parts()[1];
    REQUIRE (part.percussion.pocketOverride);
    CHECK (part.percussion.pocketOverride->pocketMs == Catch::Approx (15.0f));
    CHECK_FALSE (part.pocketOverride); // the drums' untouched
    CHECK_FALSE (part.accents);
    CHECK_FALSE (part.fillOverride);
    CHECK (proc.resolvedPocket (1).pocketMs == Catch::Approx (15.0f));
    CHECK (proc.resolvedAccents (1) == Catch::Approx (1.5f));
    CHECK (proc.partHasFillOverride (1));

    proc.setEditedLayer (LayerId::Drums);
    CHECK_FALSE (proc.partHasFillOverride (1));
    CHECK (proc.resolvedAccents (1) == Catch::Approx (1.0f));
}

TEST_CASE ("the song's .mid holds both layers, each on its channel, or one alone", "[layers][midi]")
{
    DrumPersonaProcessor proc;
    addTeo (proc);
    const auto channels = [&proc] (DrumPersonaProcessor::MidiLayers which) {
        const auto file = juce::File::createTempFile (".mid");
        proc.exportMidiFile (file, 120.0, which);
        juce::FileInputStream in (file);
        juce::MidiFile mf;
        REQUIRE (mf.readFrom (in));
        std::set<int> out;
        for (int t = 0; t < mf.getNumTracks(); ++t)
            for (const auto* e : *mf.getTrack (t))
                if (e->message.isNoteOn()) out.insert (e->message.getChannel());
        file.deleteFile();
        return out;
    };
    CHECK (channels (DrumPersonaProcessor::MidiLayers::Both) == std::set<int>{ 10, 11 });
    CHECK (channels (DrumPersonaProcessor::MidiLayers::Drums) == std::set<int>{ 10 });
    CHECK (channels (DrumPersonaProcessor::MidiLayers::Percussion) == std::set<int>{ 11 });

    // The drums' kick on an output with MIDI channel 5: exported on 5, as it plays.
    proc.editLayout (LayerId::Drums, [] (dp::OutputLayoutDef& l) {
        dp::setPadOutput (l, dp::Piece::Kick, 2);
        dp::LayoutOutput out;
        out.number = 2;
        out.midiChannel = 5;
        l.outputs.push_back (out);
    });
    CHECK (channels (DrumPersonaProcessor::MidiLayers::Drums) == std::set<int>{ 5, 10 });
}

TEST_CASE ("the percussion's kit sounds: its pads and its playing, soloed, through the main output", "[layers][sound]")
{
    const auto kitId = installSoundKit();
    DrumPersonaProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    addTeo (proc);
    proc.setLayerKit (LayerId::Percussion, kitId);
    proc.setLayerSoloed (LayerId::Percussion, true);
    proc.setEditedLayer (LayerId::Percussion);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    proc.auditionPiece ((int) dp::Piece::Kick);
    audio.clear();
    proc.processBlock (audio, midi);
    CHECK (audio.getMagnitude (0, 0, 512) > 0.05f);
    removeSoundKit();
}

TEST_CASE ("with every host output on, both layers stay on output 1 until Mix all to output 1 is off",
           "[layers][sound][outputs]")
{
    const auto kitId = installSoundKit();
    DrumPersonaProcessor proc;
    auto layout = proc.getBusesLayout();
    for (auto& bus : layout.outputBuses) bus = juce::AudioChannelSet::stereo(); // as Reaper turns every output on
    REQUIRE (proc.setBusesLayout (layout));
    proc.prepareToPlay (48000.0, 512);
    addTeo (proc);
    proc.setLayerKit (LayerId::Percussion, kitId);
    proc.setEditedLayer (LayerId::Percussion);
    CHECK (proc.mixAllToOne()); // the default
    CHECK (proc.firstOutput (LayerId::Percussion) == 9);
    const auto strike = [&proc] {
        juce::AudioBuffer<float> audio (2 * dp::kNumOutputs, 512);
        juce::MidiBuffer midi;
        audio.clear();
        proc.auditionPiece ((int) dp::Piece::Kick);
        proc.processBlock (audio, midi);
        return std::pair{ audio.getMagnitude (0, 0, 512), audio.getMagnitude (16, 0, 512) };
    };
    auto [main, own] = strike();
    CHECK (main > 0.05f); // heard with the drums
    CHECK (own == Catch::Approx (0.0f).margin (1e-6));
    proc.setMixAllToOne (false);
    std::tie (main, own) = strike();
    CHECK (own > 0.01f); // now on output 9, the percussion's first
    CHECK (proc.takeOutputPeak (8) > 0.01f); // its meter
    removeSoundKit();
}

TEST_CASE ("a layout puts a pad on its own output, with that output's MIDI channel", "[layers][sound][outputs]")
{
    const auto kitId = installSoundKit();
    DrumPersonaProcessor proc;
    auto layout = proc.getBusesLayout();
    for (auto& bus : layout.outputBuses) bus = juce::AudioChannelSet::stereo();
    REQUIRE (proc.setBusesLayout (layout));
    proc.prepareToPlay (48000.0, 512);
    proc.setKit (kitId);
    proc.setMixAllToOne (false);
    proc.editLayout (LayerId::Drums, [] (dp::OutputLayoutDef& l) {
        dp::setPadOutput (l, dp::Piece::Kick, 3);
        dp::LayoutOutput out;
        out.number = 3;
        out.midiChannel = 5;
        l.outputs.push_back (out);
    });
    CHECK (proc.layoutModified (LayerId::Drums));
    CHECK (proc.padRoute (LayerId::Drums, dp::Piece::Kick).output == 2);
    juce::AudioBuffer<float> audio (2 * dp::kNumOutputs, 512);
    juce::MidiBuffer midi;
    audio.clear();
    proc.auditionPiece ((int) dp::Piece::Kick);
    proc.processBlock (audio, midi);
    CHECK (audio.getMagnitude (4, 0, 512) > 0.01f);                            // output 3
    CHECK (audio.getMagnitude (0, 0, 512) == Catch::Approx (0.0f).margin (1e-6)); // not output 1
    int channel = 0;
    for (const auto m : midi)
        if (m.getMessage().isNoteOn()) channel = m.getMessage().getChannel();
    CHECK (channel == 5);
    // Kept with the project, retouches and all.
    juce::MemoryBlock saved;
    proc.getStateInformation (saved);
    DrumPersonaProcessor back;
    back.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK_FALSE (back.mixAllToOne());
    CHECK (back.padRoute (LayerId::Drums, dp::Piece::Kick).output == 2);
    CHECK (back.padRoute (LayerId::Drums, dp::Piece::Kick).midiChannel == 5);
    proc.revertLayout (LayerId::Drums);
    CHECK_FALSE (proc.layoutModified (LayerId::Drums));
    removeSoundKit();
}

TEST_CASE ("a layout is saved as the user's, then deleted; a shipped one is never overwritten", "[layers][outputs]")
{
    DrumPersonaProcessor proc;
    const auto shipped = DrumPersonaProcessor::layoutIds();
    REQUIRE (shipped.contains ("y0jjasd1")); // Acoustic studio
    proc.setLayerLayout (LayerId::Drums, "y0jjasd1");
    CHECK_FALSE (proc.saveLayout (LayerId::Drums)); // shipped
    proc.editLayout (LayerId::Drums, [] (dp::OutputLayoutDef& l) { dp::setPadOutput (l, dp::Piece::Snare, 7); });
    const auto id = proc.saveLayoutAsNew (LayerId::Drums, "My test layout");
    REQUIRE (id.isNotEmpty());
    CHECK (DrumPersonaProcessor::isUserLayout (id));
    CHECK (DrumPersonaProcessor::layoutLabel (id) == "My test layout");
    CHECK_FALSE (proc.layoutModified (LayerId::Drums));
    CHECK (proc.padRoute (LayerId::Drums, dp::Piece::Snare).output == 6);
    CHECK (proc.deleteLayout (id));
    CHECK (proc.layerLayout (LayerId::Drums).id == dp::allOnOneLayout().id); // back to every pad on output 1
    CHECK_FALSE (DrumPersonaProcessor::layoutIds().contains (id));
}

TEST_CASE ("an output's reverb in its layout rings with the pads that send to it", "[layers][sound][outputs]")
{
    const auto kitId = installSoundKit();
    // The tail a second after a kick, its pad sending `send` to output 1's reverb (the layout's Hall).
    const auto tail = [&kitId] (float send) {
        DrumPersonaProcessor proc;
        proc.prepareToPlay (48000.0, 512);
        proc.setKit (kitId);
        proc.editLayout (LayerId::Drums, [] (dp::OutputLayoutDef& l) {
            dp::LayoutOutput out;
            out.number = 1;
            out.reverbType = dp::LayoutReverb::Hall;
            out.reverbSize = 1.0f;
            out.reverbLevel = 1.0f;
            l.outputs.push_back (out);
        });
        auto entry = proc.padMix().pads[(std::size_t) dp::Piece::Kick];
        entry.reverbSend = send;
        proc.setPadMix (dp::Piece::Kick, entry);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        proc.auditionPiece ((int) dp::Piece::Kick);
        float late = 0.0f;
        for (int b = 0; b < 48000 * 3 / 2 / 512; ++b)
        {
            audio.clear();
            proc.processBlock (audio, midi);
            if (b > 48000 / 512) late = std::max (late, audio.getMagnitude (0, 0, 512));
        }
        return late;
    };
    const float dry = tail (0.0f), wet = tail (1.0f);
    INFO ("dry " << dry << " wet " << wet);
    CHECK (wet > 10.0f * dry + 1.0e-4f);
    removeSoundKit();
}

TEST_CASE ("an output both layers play on has one set of effects: the layout that names it, the drums' first",
           "[layers][sound][outputs]")
{
    const auto kitId = installSoundKit();
    DrumPersonaProcessor proc;
    auto layout = proc.getBusesLayout();
    for (auto& bus : layout.outputBuses) bus = juce::AudioChannelSet::stereo();
    REQUIRE (proc.setBusesLayout (layout));
    proc.prepareToPlay (48000.0, 512);
    addTeo (proc);
    proc.setLayerKit (LayerId::Percussion, kitId);
    proc.setMixAllToOne (false);
    proc.setFirstOutput (LayerId::Percussion, 1);
    // The drums' layout names output 3, at the bottom of its fader (silence); the percussion's does not.
    proc.editLayout (LayerId::Drums, [] (dp::OutputLayoutDef& l) {
        dp::LayoutOutput out;
        out.number = 3;
        out.volumeDb = -30.0f;
        l.outputs.push_back (out);
    });
    proc.editLayout (LayerId::Percussion, [] (dp::OutputLayoutDef& l) { dp::setPadOutput (l, dp::Piece::Kick, 3); });
    proc.setEditedLayer (LayerId::Percussion);
    juce::AudioBuffer<float> audio (2 * dp::kNumOutputs, 512);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    proc.auditionPiece ((int) dp::Piece::Kick);
    for (int b = 0; b < 8; ++b)
    {
        audio.clear();
        proc.processBlock (audio, midi);
        peak = std::max (peak, audio.getMagnitude (4, 0, 512));
    }
    CHECK (peak < 1.0e-3f); // the percussion's kick on output 3 takes the drums' settings for it
    removeSoundKit();
}

TEST_CASE ("the .mid export plays each bar as it was played: its Simplify automation included",
           "[layers][midi][simplify]")
{
    DrumPersonaProcessor proc;
    dp::Part verse;
    verse.kind = dp::SectionKind::Verse;
    verse.bars = 8;
    proc.structure_ = dp::SongStructure ({ verse });
    proc.setPartKind (0, dp::SectionKind::Verse); // hands the song to the workers
    auto* simplify = proc.apvts.getParameter ("simplify");
    REQUIRE (simplify != nullptr);
    // The song's first four bars, Simplify at the top from bar 2 on (an automation would do it).
    Host4 host;
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (2, block);
    const double quartersPerSample = 120.0 / 60.0 / sr;
    while (host.ppq < 16.0)
    {
        simplify->setValueNotifyingHost (host.ppq >= 8.0 - 2.0 ? 1.0f : 0.0f); // set a little ahead, as a host does
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        host.ppq += block * quartersPerSample;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    proc.setPlayHead (nullptr);
    simplify->setValueNotifyingHost (0.0f); // the dial back down: the export still plays bars 2 and 3 simple

    const auto file = juce::File::createTempFile (".mid");
    proc.exportMidiFile (file, 120.0, DrumPersonaProcessor::MidiLayers::Drums);
    juce::FileInputStream in (file);
    juce::MidiFile mf;
    REQUIRE (mf.readFrom (in));
    std::map<int, int> perBar;
    const double tpq = mf.getTimeFormat();
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (const auto* e : *mf.getTrack (t))
            if (e->message.isNoteOn()) ++perBar[(int) (e->message.getTimeStamp() / tpq / 4.0)];
    file.deleteFile();
    INFO ("bar 1: " << perBar[1] << ", bar 2: " << perBar[2] << ", bar 3: " << perBar[3]);
    CHECK (perBar[2] < perBar[1]);
    CHECK (perBar[3] < perBar[1]);
}
