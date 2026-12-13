// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The internal sound inside the processor, headless: a kit whose pads have
// voices makes audio when its pads are struck, the MIDI is emitted all the
// same, and the global switch silences the sound and nothing else.

#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "SampleFiles.h"
#include "sound_fixture.h"
#include "dp_model/kit_edit.hpp"
#include "dp_synth/wav.hpp"
#include "../../dp_synth/tests/test_soundfont.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <sstream>

using namespace dp::plug;

namespace
{
using Proc = DrumPersonaProcessor;

struct Block
{
    juce::AudioBuffer<float> audio{ 2, 512 };
    juce::MidiBuffer midi;
    float peak() const
    {
        float m = 0;
        for (int c = 0; c < audio.getNumChannels(); ++c)
            m = std::max (m, audio.getMagnitude (c, 0, audio.getNumSamples()));
        return m;
    }
    int noteOns() const
    {
        int n = 0;
        for (const auto m : midi)
            if (m.getMessage().isNoteOn()) ++n;
        return n;
    }
};

Block play (Proc& proc, int piece)
{
    Block b;
    proc.auditionPiece (piece);
    proc.processBlock (b.audio, b.midi);
    return b;
}
} // namespace

TEST_CASE ("a struck pad of a sound kit makes sound and MIDI; the switch silences only the sound", "[sound][processor]")
{
    const auto kitId = installSoundKit();
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    proc.setKit (kitId);
    REQUIRE (proc.drums().loadedKit == kitId);

    const auto kick = play (proc, (int) dp::Piece::Kick);
    CHECK (kick.noteOns() == 1);
    CHECK (kick.peak() > 0.05f);

    const auto snare = play (proc, (int) dp::Piece::Snare); // a pad with no voice
    CHECK (snare.noteOns() == 1);
    // The kick's tail may still ring from the block before; judge a fresh processor.
    Proc other;
    other.prepareToPlay (48000.0, 512);
    other.setKit (kitId);
    CHECK (play (other, (int) dp::Piece::Snare).peak() <= 0.0f);

    Proc silent;
    silent.prepareToPlay (48000.0, 512);
    silent.setKit (kitId);
    silent.setInternalSound (false);
    const auto muted = play (silent, (int) dp::Piece::Kick);
    CHECK (muted.noteOns() == 1); // the MIDI is still emitted
    CHECK (muted.peak() <= 0.0f);

    removeSoundKit();
}

TEST_CASE ("the output is mono or stereo, and a block with no channel plays nothing and holds", "[sound][processor]")
{
    Proc proc;
    auto layout = proc.getBusesLayout(); // the main output, and the percussion's (off)
    layout.outputBuses.getReference (0) = juce::AudioChannelSet::disabled();
    CHECK_FALSE (proc.checkBusesLayoutSupported (layout));
    layout.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
    CHECK (proc.checkBusesLayoutSupported (layout));
    layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    CHECK (proc.checkBusesLayoutSupported (layout));

    // A host that hands no channel anyway: no write through a null channel.
    proc.prepareToPlay (48000.0, 512);
    proc.auditionPiece ((int) dp::Piece::Kick);
    juce::AudioBuffer<float> none (0, 512);
    juce::MidiBuffer midi;
    proc.processBlock (none, midi);
    CHECK (midi.getNumEvents() == 2); // the MIDI still goes out
}

TEST_CASE ("a sound ringing when the host bypasses dies out meanwhile, not when it comes back", "[sound][processor]")
{
    const auto kitId = installSoundKit();
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    proc.setKit (kitId);
    REQUIRE (play (proc, (int) dp::Piece::Kick).peak() > 0.05f); // ringing
    for (int i = 0; i < 48000 * 4 / 512; ++i) // four seconds bypassed
    {
        Block b;
        b.midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 0); // the host's notes
        proc.processBlockBypassed (b.audio, b.midi);
        CHECK (b.peak() <= 0.0f);
        CHECK (b.midi.isEmpty()); // a generator lets no stray note through
    }
    Block back;
    proc.processBlock (back.audio, back.midi);
    CHECK (back.peak() < 1.0e-3f); // the tail ran out while bypassed
    removeSoundKit();
}

TEST_CASE ("a pad struck before an empty block sounds in the next one", "[sound][processor]")
{
    const auto kitId = installSoundKit();
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    proc.setKit (kitId);
    proc.auditionPiece ((int) dp::Piece::Kick);
    juce::AudioBuffer<float> empty (2, 0); // a host's flush call
    juce::MidiBuffer midi;
    proc.processBlock (empty, midi);
    CHECK (midi.isEmpty()); // nothing at a sample the block does not have
    Block b;
    proc.processBlock (b.audio, b.midi);
    CHECK (b.noteOns() == 1);
    CHECK (b.peak() > 0.05f);
    for (const auto m : b.midi) CHECK (m.samplePosition >= 0);
    removeSoundKit();
}

TEST_CASE ("a kit with no voice makes no sound", "[sound][processor]")
{
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    const auto b = play (proc, (int) dp::Piece::Kick); // the default kit is MIDI only
    CHECK (b.noteOns() == 1);
    CHECK (b.peak() <= 0.0f);
}

namespace
{
/** A processor with the test sound kit loaded; the caller removes the kit files. */
struct SoundRig
{
    Proc proc;
    SoundRig()
    {
        installSoundKit();
        proc.prepareToPlay (48000.0, 512);
        proc.setKit ("tstsndk1");
    }
    ~SoundRig() { removeSoundKit(); }
};

float peakOf (const juce::AudioBuffer<float>& b, int channel) { return b.getMagnitude (channel, 0, b.getNumSamples()); }
} // namespace

TEST_CASE ("a pad routed to MIDI only makes no sound, one routed to the internal sound only sends no note",
           "[sound][mix][processor]")
{
    {
        SoundRig rig;
        rig.proc.setPadMix (dp::Piece::Kick, { false, true, 0.0f, 0.5f });
        const auto b = play (rig.proc, (int) dp::Piece::Kick);
        CHECK (b.noteOns() == 1);
        CHECK (b.peak() <= 0.0f);
    }
    {
        SoundRig rig;
        rig.proc.setPadMix (dp::Piece::Kick, { true, false, 0.0f, 0.5f });
        const auto b = play (rig.proc, (int) dp::Piece::Kick);
        CHECK (b.noteOns() == 0);
        CHECK (b.peak() > 0.05f);
    }
}

TEST_CASE ("a pad's level and pan shape the sound", "[sound][mix][processor]")
{
    auto struck = [] (float levelDb, float pan) {
        SoundRig rig;
        rig.proc.setPadMix (dp::Piece::Kick, { true, true, levelDb, pan });
        return play (rig.proc, (int) dp::Piece::Kick);
    };
    const auto unity = struck (0.0f, 0.5f);
    const auto quieter = struck (-6.0206f, 0.5f);
    CHECK (quieter.peak() == Catch::Approx (0.5f * unity.peak()).epsilon (0.02));
    CHECK (struck (dp::synth::kMinPadDb, 0.5f).peak() <= 0.0f); // the bottom of the fader is off

    const auto left = struck (0.0f, 0.0f);
    CHECK (peakOf (left.audio, 0) > 0.05f);
    CHECK (peakOf (left.audio, 1) <= 0.0f);
}

TEST_CASE ("Mute silences a pad's internal sound, Solo leaves only the soloed pads; the MIDI never changes",
           "[sound][solo][processor]")
{
    {
        SoundRig rig;
        rig.proc.setPadMute (dp::Piece::Kick, true);
        const auto b = play (rig.proc, (int) dp::Piece::Kick);
        CHECK (b.peak() <= 0.0f);
        CHECK (b.noteOns() == 1);
    }
    {
        SoundRig rig;
        rig.proc.setPadSolo (dp::Piece::Snare, true); // another pad soloed: the kick is not heard
        const auto b = play (rig.proc, (int) dp::Piece::Kick);
        CHECK (b.peak() <= 0.0f);
        CHECK (b.noteOns() == 1);
    }
    {
        SoundRig rig;
        rig.proc.setPadSolo (dp::Piece::Kick, true);
        CHECK (play (rig.proc, (int) dp::Piece::Kick).peak() > 0.05f); // the soloed pad is heard
    }
    {
        SoundRig rig;
        rig.proc.setPadSolo (dp::Piece::Kick, true);
        rig.proc.setPadMute (dp::Piece::Kick, true); // mute wins over solo, as in a DAW
        CHECK (play (rig.proc, (int) dp::Piece::Kick).peak() <= 0.0f);
    }
}

TEST_CASE ("Solo and Mute are for listening now: they are not saved with the project", "[sound][solo][processor]")
{
    Proc a;
    a.setPadMute (dp::Piece::Kick, true);
    a.setPadSolo (dp::Piece::Snare, true);
    CHECK (a.padMuted (dp::Piece::Kick));
    CHECK (a.padSoloed (dp::Piece::Snare));
    juce::MemoryBlock saved;
    a.getStateInformation (saved);

    Proc b;
    b.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK_FALSE (b.padMuted (dp::Piece::Kick));
    CHECK_FALSE (b.padSoloed (dp::Piece::Snare));
}

TEST_CASE ("the main output's volume shapes the internal sound", "[sound][master][processor]")
{
    auto struck = [] (float volumeDb) {
        SoundRig rig;
        dp::synth::MasterSettings m;
        m.volumeDb = volumeDb;
        rig.proc.setMaster (m);
        return play (rig.proc, (int) dp::Piece::Kick);
    };
    const auto unity = struck (0.0f);
    CHECK (struck (-6.0206f).peak() == Catch::Approx (0.5f * unity.peak()).epsilon (0.03));
    CHECK (struck (dp::synth::kMinMasterDb).peak() <= 0.0f);
    CHECK (struck (dp::synth::kMinMasterDb).noteOns() == 1); // the MIDI does not care
}

TEST_CASE ("the main output's settings are saved with the project and come back", "[sound][master][processor]")
{
    Proc a;
    dp::synth::MasterSettings m;
    m.noEffect = true;
    m.compressor = 0.6f;
    m.reverbType = dp::synth::ReverbType::Plate;
    m.reverbSize = 0.8f;
    m.reverbLevel = 0.15f;
    m.volumeDb = -4.0f;
    a.setMaster (m);
    juce::MemoryBlock saved;
    a.getStateInformation (saved);

    Proc b;
    b.setStateInformation (saved.getData(), (int) saved.getSize());
    const auto back = b.master();
    CHECK (back.noEffect);
    CHECK (back.compressor == Catch::Approx (0.6f));
    CHECK (back.reverbType == dp::synth::ReverbType::Plate);
    CHECK (back.reverbSize == Catch::Approx (0.8f));
    CHECK (back.reverbLevel == Catch::Approx (0.15f));
    CHECK (back.volumeDb == Catch::Approx (-4.0f));
}

TEST_CASE ("the mix of the pads is saved with the project and comes back", "[sound][mix][processor]")
{
    SoundRig rig;
    rig.proc.setPadMix (dp::Piece::Snare, { true, false, -9.0f, 0.25f, 0.4f, 0.7f, 0.2f, 0.9f });
    juce::MemoryBlock saved;
    rig.proc.getStateInformation (saved);

    Proc other;
    other.setStateInformation (saved.getData(), (int) saved.getSize());
    const auto mix = other.padMix().pads[(std::size_t) dp::Piece::Snare];
    CHECK (mix.internal);
    CHECK_FALSE (mix.midi);
    CHECK (mix.levelDb == Catch::Approx (-9.0f));
    CHECK (mix.pan == Catch::Approx (0.25f));
    CHECK (mix.reverbSend == Catch::Approx (0.4f));
    CHECK (mix.tune == Catch::Approx (0.7f));
    CHECK (mix.decay == Catch::Approx (0.2f));
    CHECK (mix.tone == Catch::Approx (0.9f));
    CHECK (other.padMix().pads[(std::size_t) dp::Piece::Kick].midi); // untouched pads stay default
}

namespace
{
constexpr const char* kFmKit = "r8557n6v";        // shipped: eKit-Persona-1
constexpr const char* kFmSnarePatch = "ng6htet4"; // shipped, on its snare and rimshot pads

/** Remove every user patch the test wrote. */
void removeUserPatches()
{
    userAssetDir ("patches").deleteRecursively();
    userAssetDir ("soundfonts").deleteRecursively();
}

/** The level macro of a patch, as the editor sets it. */
void setLevel (dp::PatchDef& p, float v) { p.macros.level = v; }
} // namespace

TEST_CASE ("changing a shipped sound makes a user copy the pad plays; the shipped one is untouched", "[sound][patch]")
{
    removeUserPatches();
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    proc.setKit (kFmKit);
    REQUIRE (proc.padPatch (dp::Piece::Snare).has_value());
    REQUIRE (proc.padPatch (dp::Piece::Snare)->id == kFmSnarePatch);
    const auto shippedXml = assetXml (kFmSnarePatch, "patches");
    const float loud = play (proc, (int) dp::Piece::Snare).peak();

    REQUIRE (
        proc.editPadPatch (dp::Piece::Snare, [] (dp::PatchDef& p) { setLevel (p, 0.1f); }, "eKit-P1 snare (copy)"));
    const auto copy = *proc.padPatch (dp::Piece::Snare);
    CHECK (copy.id != kFmSnarePatch);
    CHECK (copy.displayName == "eKit-P1 snare (copy)");
    CHECK (copy.origin == dp::PatchOrigin::User);
    CHECK (copy.macros.level == Catch::Approx (0.1f));
    CHECK (Proc::isUserPatch (juce::String (copy.id)));
    CHECK_FALSE (Proc::isUserPatch (kFmSnarePatch));
    CHECK (assetXml (kFmSnarePatch, "patches") == shippedXml);              // never changed in place
    CHECK (proc.padPatch (dp::Piece::SnareRimshot)->id == kFmSnarePatch);  // only the pad edited
    CHECK (proc.kitModified());

    // Heard at once: let the snare's tail die, then hit it again.
    for (int i = 0; i < 400; ++i)
    {
        juce::AudioBuffer<float> a (2, 512);
        juce::MidiBuffer m;
        proc.processBlock (a, m);
    }
    CHECK (play (proc, (int) dp::Piece::Snare).peak() < 0.5f * loud);

    // The next change goes to the same copy, and lands on disk.
    REQUIRE (proc.editPadPatch (dp::Piece::Snare, [] (dp::PatchDef& p) { setLevel (p, 0.2f); }, "unused"));
    CHECK (proc.padPatch (dp::Piece::Snare)->id == copy.id);
    auto onDisk = dp::loadPatchXml (assetXml (juce::String (copy.id), "patches"));
    REQUIRE (std::holds_alternative<dp::PatchDef> (onDisk));
    CHECK (std::get<dp::PatchDef> (onDisk).macros.level == Catch::Approx (0.2f));

    // The project keeps the pad on the copy.
    juce::MemoryBlock saved;
    proc.getStateInformation (saved);
    Proc reopened;
    reopened.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK (reopened.padPatch (dp::Piece::Snare)->id == copy.id);
    removeUserPatches();
}

TEST_CASE ("a pad's user sound is renamed, duplicated, replaced and deleted; a shipped one only replaced",
           "[sound][patch]")
{
    removeUserPatches();
    Proc proc;
    proc.setKit (kFmKit);
    CHECK_FALSE (proc.renamePadPatch (dp::Piece::Snare, "Mine")); // shipped
    CHECK_FALSE (proc.deletePadPatch (dp::Piece::Snare));

    const auto dup = proc.duplicatePadPatch (dp::Piece::Snare, "My snare");
    REQUIRE (dup.isNotEmpty());
    CHECK (proc.padPatch (dp::Piece::Snare)->id == dup.toStdString());
    CHECK (proc.renamePadPatch (dp::Piece::Snare, "  Crack  "));
    CHECK (proc.padPatch (dp::Piece::Snare)->displayName == "Crack");
    CHECK_FALSE (proc.renamePadPatch (dp::Piece::Snare, "   "));

    const auto fresh = proc.newPadPatch (dp::Piece::Cowbell, dp::EngineKind::Fm, "dx7", "Bell");
    REQUIRE (fresh.isNotEmpty());
    CHECK (proc.padPatch (dp::Piece::Cowbell)->displayName == "Bell");
    CHECK (proc.padPatch (dp::Piece::Cowbell)->engine == dp::EngineKind::Fm);

    CHECK (proc.setPadPatch (dp::Piece::Snare, kFmSnarePatch));
    CHECK (proc.padPatch (dp::Piece::Snare)->id == kFmSnarePatch);
    CHECK_FALSE (proc.setPadPatch (dp::Piece::Snare, "nosuchid"));
    CHECK (proc.setPadPatch (dp::Piece::Snare, dup));

    const auto list = Proc::patchList();
    CHECK (std::any_of (list.begin(), list.end(), [&] (const auto& e) { return e.id == dup && e.name == "Crack"; }));
    CHECK (std::any_of (list.begin(), list.end(), [&] (const auto& e) {
        return e.id == kFmSnarePatch && e.category == dp::PatchCategory::Snare;
    })); // the picker groups by kind
    CHECK (std::is_sorted (list.begin(), list.end(),
                           [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name, false) < 0; }));

    CHECK (proc.deletePadPatch (dp::Piece::Snare));
    CHECK_FALSE (Proc::isUserPatch (dup));
    CHECK (proc.padPatch (dp::Piece::Snare)->id == kFmSnarePatch); // back to the kit's own sound
    removeUserPatches();
}

TEST_CASE ("a pad's settings reset to the card's defaults, and its sound to the kit's own", "[sound][patch]")
{
    removeUserPatches();
    Proc proc;
    proc.setKit (kFmKit);
    const auto piece = dp::Piece::Crash1; // a pad whose default level is not 0 dB
    proc.setPadMix (piece, { false, false, 3.0f, 0.1f, 0.7f, 0.9f, 0.2f, 0.8f });
    proc.setPadSolo (piece, true);
    proc.setPadMute (piece, true);
    proc.setPadMix (dp::Piece::Kick, { true, true, -6.0f, 0.5f, 0.0f, 0.5f, 0.5f, 0.5f }); // another pad: left alone
    const auto own = proc.padPatch (dp::Piece::Snare)->id;
    const auto dup = proc.duplicatePadPatch (dp::Piece::Snare, "My snare");
    REQUIRE (dup.isNotEmpty());

    proc.resetPadSettings (piece);
    const auto e = proc.padMix().pads[(std::size_t) piece];
    const auto def = dp::synth::defaultPadMix (piece);
    CHECK (e.internal);
    CHECK (e.midi);
    CHECK (e.levelDb == Catch::Approx (def.levelDb));
    CHECK (e.pan == Catch::Approx (0.5f));
    CHECK (e.reverbSend == Catch::Approx (0.0f));
    CHECK (e.tune == Catch::Approx (0.5f));
    CHECK (e.decay == Catch::Approx (0.5f));
    CHECK (e.tone == Catch::Approx (0.5f));
    CHECK_FALSE (proc.padSoloed (piece));
    CHECK_FALSE (proc.padMuted (piece));
    CHECK (proc.padMix().pads[(std::size_t) dp::Piece::Kick].levelDb == Catch::Approx (-6.0f));

    proc.resetPadSettings (dp::Piece::Snare); // the settings only: the sound stays the copy
    CHECK (proc.padPatch (dp::Piece::Snare)->id == dup.toStdString());
    proc.resetPadSound (dp::Piece::Snare);
    CHECK (proc.padPatch (dp::Piece::Snare)->id == own); // the kit's own sound again
    CHECK (Proc::isUserPatch (dup));                     // the copy stays in the library
    removeUserPatches();
}

TEST_CASE ("all pads reset at once: their settings, then also their sounds", "[sound][patch]")
{
    removeUserPatches();
    Proc proc;
    proc.setKit (kFmKit);
    proc.setPadMix (dp::Piece::Crash1, { false, false, 3.0f, 0.1f, 0.7f, 0.9f, 0.2f, 0.8f });
    proc.setPadMix (dp::Piece::Kick, { true, true, -6.0f, 0.2f, 0.5f, 0.5f, 0.5f, 0.5f });
    proc.setPadMute (dp::Piece::Kick, true);
    const auto own = proc.padPatch (dp::Piece::Snare)->id;
    const auto dup = proc.duplicatePadPatch (dp::Piece::Snare, "My snare");
    REQUIRE (dup.isNotEmpty());

    proc.resetAllPads (false);
    for (auto piece : { dp::Piece::Crash1, dp::Piece::Kick })
    {
        const auto e = proc.padMix().pads[(std::size_t) piece];
        CHECK (e.levelDb == Catch::Approx (dp::synth::defaultPadMix (piece).levelDb));
        CHECK (e.pan == Catch::Approx (0.5f));
        CHECK (e.internal);
    }
    CHECK_FALSE (proc.padMuted (dp::Piece::Kick));
    CHECK (proc.padPatch (dp::Piece::Snare)->id == dup.toStdString()); // the sound stays

    proc.resetAllPads (true);
    CHECK (proc.padPatch (dp::Piece::Snare)->id == own);
    CHECK_FALSE (proc.kitModified());
    removeUserPatches();
}

TEST_CASE ("a DX7 .syx file imports as user sounds, named as in the file; anything else is refused",
           "[sound][patch][sysex]")
{
    removeUserPatches();
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    // A single-voice dump: the 155 DX7 bytes as they are, op1 alone (a sine), named "MY BD".
    std::vector<std::uint8_t> voice (155, 0);
    for (std::size_t op = 0; op < 6; ++op)
        for (std::size_t i = 0; i < 4; ++i) voice[op * 21 + i] = 99; // rates
    voice[5 * 21 + 4] = 99;  // op1 L1
    voice[5 * 21 + 16] = 99; // op1 output level
    voice[5 * 21 + 18] = 1;  // op1 coarse 1
    for (std::size_t i = 0; i < 4; ++i) voice[126 + i] = 99;
    for (std::size_t i = 0; i < 4; ++i) voice[130 + i] = 50;
    voice[134] = 31; // algorithm 32
    voice[144] = 24; // transpose: none
    const std::string name = "MY BD     ";
    for (std::size_t i = 0; i < 10; ++i) voice[145 + i] = (std::uint8_t) name[i];
    std::vector<std::uint8_t> file{ 0xf0, 0x43, 0x00, 0x00, 0x01, 0x1b };
    file.insert (file.end(), voice.begin(), voice.end());
    unsigned sum = 0;
    for (const auto b : voice) sum += b;
    file.push_back ((std::uint8_t) ((128 - (sum & 0x7f)) & 0x7f));
    file.push_back (0xf7);
    const auto syx = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-voice.syx");
    REQUIRE (syx.replaceWithData (file.data(), file.size()));

    const auto result = proc.importSysex (syx);
    CHECK (result.error.isEmpty());
    CHECK_FALSE (result.badChecksum);
    REQUIRE (result.ids.size() == 1);
    CHECK (Proc::isUserPatch (result.ids[0]));
    const auto list = Proc::patchList();
    CHECK (std::any_of (list.begin(), list.end(), [&] (const auto& e) {
        return e.id == result.ids[0] && e.name == "MY BD" && e.category == dp::PatchCategory::Kick;
    }));
    proc.setKit (kFmKit);
    REQUIRE (proc.setPadPatch (dp::Piece::Kick, result.ids[0])); // a pad plays it
    CHECK (play (proc, (int) dp::Piece::Kick).peak() > 0.05f);

    const auto text = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-not.syx");
    REQUIRE (text.replaceWithText ("hello"));
    CHECK (proc.importSysex (text).error.isNotEmpty());
    CHECK (proc.importSysex (juce::File()).error.isNotEmpty());
    syx.deleteFile();
    text.deleteFile();
    removeUserPatches();
}

TEST_CASE ("a .sf2 file imports as a user kit whose pads play its samples; anything else is refused",
           "[sound][soundfont]")
{
    removeUserPatches();
    const auto bytes = dp::synth::test::testSoundFont();
    const auto sf2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-kit.sf2");
    REQUIRE (sf2.replaceWithData (bytes.data(), bytes.size()));
    Proc proc;
    proc.prepareToPlay (48000.0, 512);

    const auto result = proc.importSoundFont (sf2);
    INFO (result.error);
    REQUIRE (result.kitIds.size() == 1); // the drum preset only (bank 128), not the melodic one
    CHECK (result.kitNames[0] == "dp-test-kit - Test drums");
    // The file is in the library: the kit plays even if the original goes.
    CHECK (sf2.deleteFile());
    proc.setKit (result.kitIds[0]);
    REQUIRE (proc.drums().loadedKit == result.kitIds[0]);
    CHECK (proc.loadedKitIsUser());
    const auto kick = proc.padPatch (dp::Piece::Kick);
    REQUIRE (kick.has_value());
    CHECK (kick->engine == dp::EngineKind::SoundFont);
    CHECK (kick->category == dp::PatchCategory::Kick);
    CHECK (proc.padPatch (dp::Piece::Snare).has_value());
    CHECK_FALSE (proc.padPatch (dp::Piece::ClosedHat).has_value()); // no sample on 42: MIDI only
    {
        const auto r = dp::loadKitXml (assetXml (result.kitIds[0], "kits"));
        REQUIRE (std::holds_alternative<dp::KitDef> (r));
        const auto& kit = std::get<dp::KitDef> (r);
        CHECK (kit.origin.file == "dp-test-kit"); // the kit picker's sub-menu
        for (const auto& pad : kit.pieces)
            CHECK_FALSE (pad.voicePatch.empty()); // no silent pad: a stand-in plays instead
        CHECK (dp::findKitPiece (kit, dp::Piece::ClosedHat) == nullptr);
    }
    const auto hit = play (proc, (int) dp::Piece::Kick);
    CHECK (hit.noteOns() == 1);
    CHECK (hit.peak() > 0.05f);

    // A project keeps the kit and its sound.
    juce::MemoryBlock saved;
    proc.getStateInformation (saved);
    Proc reopened;
    reopened.prepareToPlay (48000.0, 512);
    reopened.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK (reopened.drums().loadedKit == result.kitIds[0]);
    CHECK (play (reopened, (int) dp::Piece::Kick).peak() > 0.05f);

    const auto text = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-not.sf2");
    REQUIRE (text.replaceWithText ("RIFF hello, not a soundfont"));
    CHECK (proc.importSoundFont (text).error.isNotEmpty());
    CHECK (proc.importSoundFont (juce::File()).error.isNotEmpty());
    text.deleteFile();

    CHECK (proc.deleteUserKit (result.kitIds[0]));
    removeUserPatches();
}

TEST_CASE ("a kit from the catalogue imports with its key map and keeps its origin", "[sound][soundfont][catalog]")
{
    removeUserPatches();
    const auto bytes = dp::synth::test::testSoundFont(); // samples on keys 36, 38, 40
    const auto sf2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-cat.sf2");
    REQUIRE (sf2.replaceWithData (bytes.data(), bytes.size()));
    Proc proc;
    proc.prepareToPlay (48000.0, 512);

    dp::CatalogKit from;
    from.id = "nemfgz5n";
    from.name = "Catalogue Kit";
    from.author = "An Author";
    from.licence = "CC-BY-SA-3.0";
    from.source = "https://example.org/kits/";
    from.sha256 = std::string (64, 'c');
    from.keys = { { dp::Piece::ClosedHat, 40 }, { dp::Piece::Snare, -1 } };
    const auto result = proc.importSoundFont (sf2, &from);
    INFO (result.error);
    REQUIRE (result.kitIds.size() == 1);
    CHECK (result.kitNames[0] == "Catalogue Kit"); // the catalogue's name, not the file's
    proc.setKit (result.kitIds[0]);
    const auto hat = proc.padPatch (dp::Piece::ClosedHat);
    REQUIRE (hat.has_value()); // 42 has no sample, but the map sends the hat to 40
    const auto key =
        std::find_if (hat->params.begin(), hat->params.end(), [] (const auto& p) { return p.first == "key"; });
    REQUIRE (key != hat->params.end());
    CHECK ((int) key->second == 40);
    CHECK_FALSE (proc.padPatch (dp::Piece::Snare).has_value()); // the map says the snare has no sound
    CHECK (proc.padPatch (dp::Piece::Kick).has_value());        // a piece the map omits keeps its GM key

    const auto kit = dp::loadKitXml (assetXml (result.kitIds[0], "kits"));
    REQUIRE (std::holds_alternative<dp::KitDef> (kit));
    const auto& o = std::get<dp::KitDef> (kit).origin;
    CHECK (o.catalogId == "nemfgz5n");
    CHECK (o.author == "An Author");
    CHECK (o.licence == "CC-BY-SA-3.0");
    CHECK (o.source == "https://example.org/kits/");
    CHECK (o.sha256 == std::string (64, 'c'));
    CHECK (o.file == "Catalogue Kit");
    CHECK (dp::installStateOf (from, DrumPersonaProcessor::installedCatalogKits()) == dp::KitInstallState::Installed);

    // Installing again makes new kits and keeps the old ones.
    const auto again = proc.importSoundFont (sf2, &from);
    REQUIRE (again.kitIds.size() == 1);
    CHECK (again.kitIds[0] != result.kitIds[0]);
    CHECK_FALSE (assetXml (result.kitIds[0], "kits").empty());

    // A variant of the catalogue's: one more kit from the same file, its pads on the same sounds.
    auto withVariant = from;
    withVariant.variants.push_back (
        { "Deep", { { dp::Piece::Kick, 0.3f } }, { { dp::Piece::ClosedHat, dp::Piece::Kick } } });
    const auto twin = proc.importSoundFont (sf2, &withVariant);
    REQUIRE (twin.kitIds.size() == 2);
    CHECK (twin.kitNames[1] == "Catalogue Kit - Deep");
    const auto base = std::get<dp::KitDef> (dp::loadKitXml (assetXml (twin.kitIds[0], "kits")));
    const auto deep = std::get<dp::KitDef> (dp::loadKitXml (assetXml (twin.kitIds[1], "kits")));
    CHECK (dp::findKitPiece (deep, dp::Piece::Kick)->voicePatch
           == dp::findKitPiece (base, dp::Piece::Kick)->voicePatch);
    CHECK (dp::findKitPiece (deep, dp::Piece::Kick)->tune == Catch::Approx (0.3f));
    CHECK (dp::padRedirectTarget (deep, dp::Piece::ClosedHat) == dp::Piece::Kick);
    CHECK (deep.origin.catalogId == "nemfgz5n"); // removed and updated with its kit

    sf2.deleteFile();
    CHECK (proc.deleteUserKit (result.kitIds[0]));
    CHECK (proc.deleteUserKit (again.kitIds[0]));
    for (const auto& id : twin.kitIds) CHECK (proc.deleteUserKit (id));
    removeUserPatches();
}

TEST_CASE ("a percussion kit from the catalogue keeps only its pads that sound", "[sound][soundfont][catalog]")
{
    removeUserPatches();
    const auto bytes = dp::synth::test::testSoundFont(); // samples on keys 36, 38, 40
    const auto sf2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-perc.sf2");
    REQUIRE (sf2.replaceWithData (bytes.data(), bytes.size()));
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    dp::CatalogKit from;
    from.id = "pppppppp";
    from.name = "Perc Kit";
    from.percussion = true;
    from.sha256 = std::string (64, 'd');
    from.keys = { { dp::Piece::CongaHigh, 36 }, { dp::Piece::Claves, 38 } };
    const auto result = proc.importSoundFont (sf2, &from);
    REQUIRE (result.kitIds.size() == 1);
    const auto r = dp::loadKitXml (assetXml (result.kitIds[0], "kits"));
    REQUIRE (std::holds_alternative<dp::KitDef> (r));
    const auto& kit = std::get<dp::KitDef> (r);
    CHECK (kit.kind == dp::KitKind::PercussionOnly);
    // No silent drum pad for a drummer to play on: only the pads with a sample.
    for (const auto& pad : kit.pieces) CHECK_FALSE (pad.voicePatch.empty());
    CHECK (dp::findKitPiece (kit, dp::Piece::CongaHigh) != nullptr);
    CHECK (dp::findKitPiece (kit, dp::Piece::Claves) != nullptr);
    CHECK (dp::findKitPiece (kit, dp::Piece::ClosedHat) == nullptr);
    sf2.deleteFile();
    CHECK (proc.deleteUserKit (result.kitIds[0]));
    removeUserPatches();
}

TEST_CASE ("a catalogue kit plays the keys it puts on the percussion slots, under the instrument's name",
           "[sound][soundfont][catalog][slots]")
{
    removeUserPatches();
    const auto bytes = dp::synth::test::testSoundFont(); // samples on keys 36, 38, 40
    const auto sf2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-slots.sf2");
    REQUIRE (sf2.replaceWithData (bytes.data(), bytes.size()));
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    dp::CatalogKit from;
    from.id = "sssssss1";
    from.name = "Slot Kit";
    from.percussion = true;
    from.sha256 = std::string (64, 'f');
    from.keys = { { dp::Piece::HandDrum1Bass, 36 }, { dp::Piece::HandDrum1Slap, 38 }, { dp::Piece::Perc1Main, 40 } };
    from.labels = { { dp::Piece::HandDrum1Bass, "Darbouka" }, { dp::Piece::HandDrum1Slap, "Darbouka" } };
    const auto result = proc.importSoundFont (sf2, &from);
    INFO (result.error);
    REQUIRE (result.kitIds.size() == 1);
    const auto r = dp::loadKitXml (assetXml (result.kitIds[0], "kits"));
    REQUIRE (std::holds_alternative<dp::KitDef> (r));
    const auto& kit = std::get<dp::KitDef> (r);
    const auto* bass = dp::findKitPiece (kit, dp::Piece::HandDrum1Bass);
    REQUIRE (bass != nullptr);
    CHECK (bass->label == "Darbouka");
    CHECK_FALSE (bass->voicePatch.empty());
    REQUIRE (dp::findKitPiece (kit, dp::Piece::HandDrum1Slap) != nullptr);
    const auto* perc = dp::findKitPiece (kit, dp::Piece::Perc1Main);
    REQUIRE (perc != nullptr);
    CHECK (perc->label.empty()); // no label: the slot's own name shows
    CHECK (dp::findKitPiece (kit, dp::Piece::HandDrum2Bass) == nullptr); // a slot the map leaves out is not in the kit
    proc.setKit (result.kitIds[0]);
    const auto patch = proc.padPatch (dp::Piece::HandDrum1Slap);
    REQUIRE (patch.has_value());
    const auto key =
        std::find_if (patch->params.begin(), patch->params.end(), [] (const auto& p) { return p.first == "key"; });
    REQUIRE (key != patch->params.end());
    CHECK ((int) key->second == 38);
    sf2.deleteFile();
    CHECK (proc.deleteUserKit (result.kitIds[0]));
    removeUserPatches();
}

TEST_CASE ("an installed catalogue kit takes the pads a new map adds, keeps the user's own, downloads nothing",
           "[sound][soundfont][catalog][map]")
{
    removeUserPatches();
    const auto bytes = dp::synth::test::testSoundFont(); // samples on keys 36, 38, 40
    const auto sf2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-map.sf2");
    REQUIRE (sf2.replaceWithData (bytes.data(), bytes.size()));
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    dp::CatalogKit from;
    from.id = "mmmmmmm1";
    from.name = "Map Kit";
    from.sha256 = std::string (64, 'c');
    from.keys = { { dp::Piece::Perc1Main, 40 } }; // the map it is installed with
    const auto result = proc.importSoundFont (sf2, &from);
    REQUIRE (result.kitIds.size() == 1);
    const auto id = result.kitIds[0];
    sf2.deleteFile(); // a refresh reads the library's copy, not the download

    // The user's own retouches: a label, and the slot taken out.
    proc.setKit (id);
    REQUIRE (proc.editKit ([] (dp::KitDef& k) {
        dp::setPadLabel (k, dp::Piece::Kick, "My kick");
        dp::removePad (k, dp::Piece::Perc1Main);
    }));
    REQUIRE (proc.saveKit() == Proc::KitSaveResult::Ok);

    // The catalogue's map grows: a rototom on 38, the snare's brush on 36.
    auto newer = from;
    newer.keys.push_back ({ dp::Piece::Rototom1, 38 });
    newer.articulations = { { dp::Piece::Snare, dp::Articulation::Brush, 36 } };
    CHECK (dp::installStateOf (newer, Proc::installedCatalogKits()) == dp::KitInstallState::MapUpdated);
    CHECK (proc.refreshCatalogKitMap (newer) == 1);
    CHECK (dp::installStateOf (newer, Proc::installedCatalogKits()) == dp::KitInstallState::Installed);

    const auto r = dp::loadKitXml (assetXml (id, "kits")); // the same kit: projects find it again
    REQUIRE (std::holds_alternative<dp::KitDef> (r));
    const auto& kit = std::get<dp::KitDef> (r);
    const auto* roto = dp::findKitPiece (kit, dp::Piece::Rototom1);
    REQUIRE (roto != nullptr);
    CHECK_FALSE (roto->voicePatch.empty());
    const auto* snare = dp::findKitPiece (kit, dp::Piece::Snare);
    REQUIRE (snare != nullptr);
    REQUIRE (snare->articulations.size() == 1);
    CHECK_FALSE (snare->articulations[0].voicePatch.empty());
    const auto* kick = dp::findKitPiece (kit, dp::Piece::Kick);
    REQUIRE (kick != nullptr);
    CHECK (kick->label == "My kick"); // the user's label stays
    CHECK (dp::findKitPiece (kit, dp::Piece::Perc1Main) == nullptr); // and the pad taken out stays out
    CHECK (proc.deleteUserKit (id));
    removeUserPatches();
}

TEST_CASE ("a SoundFont catalogue kit gets the pieces and the brush strokes its map names, as an SFZ one does",
           "[sound][soundfont][catalog][articulation]")
{
    removeUserPatches();
    const auto bytes = dp::synth::test::testSoundFont(); // samples on keys 36, 38, 40
    const auto sf2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-roto.sf2");
    REQUIRE (sf2.replaceWithData (bytes.data(), bytes.size()));
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    dp::CatalogKit from;
    from.id = "rrrrrrr1";
    from.name = "Roto Kit";
    from.sha256 = std::string (64, 'e');
    from.keys = { { dp::Piece::Rototom1, 38 } }; // a piece no General MIDI kit has
    from.articulations = { { dp::Piece::Snare, dp::Articulation::Brush, 40 } };
    const auto result = proc.importSoundFont (sf2, &from);
    INFO (result.error);
    REQUIRE (result.kitIds.size() == 1);
    const auto r = dp::loadKitXml (assetXml (result.kitIds[0], "kits"));
    REQUIRE (std::holds_alternative<dp::KitDef> (r));
    const auto& kit = std::get<dp::KitDef> (r);
    const auto* roto = dp::findKitPiece (kit, dp::Piece::Rototom1);
    REQUIRE (roto != nullptr);
    CHECK_FALSE (roto->voicePatch.empty());
    const auto* snare = dp::findKitPiece (kit, dp::Piece::Snare);
    REQUIRE (snare != nullptr);
    REQUIRE (snare->articulations.size() == 1);
    CHECK (snare->articulations[0].articulation == dp::Articulation::Brush);
    CHECK ((int) snare->articulations[0].note == 40);
    CHECK_FALSE (snare->articulations[0].voicePatch.empty());
    sf2.deleteFile();
    CHECK (proc.deleteUserKit (result.kitIds[0]));
    removeUserPatches();
}

TEST_CASE ("the catalogue may name which presets of a file become kits", "[sound][soundfont][catalog]")
{
    removeUserPatches();
    const auto bytes = dp::synth::test::testSoundFont(); // bank 128 preset 0 (drums), bank 0 preset 1 (melodic)
    const auto sf2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-presets.sf2");
    REQUIRE (sf2.replaceWithData (bytes.data(), bytes.size()));
    Proc proc;
    dp::CatalogKit from;
    from.id = "qqqqqqqq";
    from.name = "Two Presets";
    from.sha256 = std::string (64, 'e');
    from.presets = { { 0, 1 }, { 128, 0 } }; // the melodic one first, though the file has drums
    const auto result = proc.importSoundFont (sf2, &from);
    REQUIRE (result.kitIds.size() == 2);
    CHECK (result.kitNames[0] == "Test melodic"); // the catalogue's order, the preset's own name
    CHECK (result.kitNames[1] == "Test drums");
    for (const auto& id : result.kitIds) CHECK (proc.deleteUserKit (id));
    sf2.deleteFile();
    removeUserPatches();
}

namespace
{
/**
 * An SFZ kit as one is found on a disk: Programs/kit.sfz beside Samples/, the samples WAV at 48 kHz.
 * Kick: two velocity layers. Snare: a round robin of two (0.2, then 0.6). Hi-hats: the closed one
 * cuts the open one in 40 ms. A region names a file that is not there.
 */
juce::File writeSfzKit (const juce::String& folder)
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (folder);
    root.deleteRecursively();
    root.getChildFile ("Samples").createDirectory();
    root.getChildFile ("Programs").createDirectory();
    const auto flat = [&root] (const char* name, float value) {
        std::ostringstream out;
        dp::synth::writeWav16 (out, std::vector<float> (9600, value), 48000);
        const auto s = out.str();
        REQUIRE (root.getChildFile ("Samples").getChildFile (name).replaceWithData (s.data(), s.size()));
    };
    flat ("kick_soft.wav", 0.2f);
    flat ("kick_hard.wav", 0.6f);
    flat ("snare_1.wav", 0.2f);
    flat ("snare_2.wav", 0.6f);
    flat ("hat_closed.wav", 0.3f);
    flat ("hat_open.wav", 0.3f);
    const auto sfz = root.getChildFile ("Programs").getChildFile ("Test Kit.sfz");
    REQUIRE (sfz.replaceWithText ("<control> default_path=../Samples/\n"
                                  "<group> key=36 amp_veltrack=0\n"
                                  "<region> hivel=63 sample=kick_soft.wav\n<region> lovel=64 sample=kick_hard.wav\n"
                                  "<group> key=38 seq_length=2 amp_veltrack=0\n"
                                  "<region> seq_position=1 sample=snare_1.wav\n"
                                  "<region> seq_position=2 sample=snare_2.wav\n"
                                  "<group> key=42 group=1\n<region> sample=hat_closed.wav\n"
                                  "<group> key=46 group=2 off_by=1 off_mode=time off_time=0.04\n"
                                  "<region> sample=hat_open.wav\n"
                                  "<region> key=49 sample=gone.wav\n"));
    return sfz;
}
} // namespace

TEST_CASE ("an .sfz kit imports with its samples, layers, round robin and chokes", "[sound][sfz]")
{
    removeUserPatches();
    const auto sfz = writeSfzKit ("dp-test-sfz-kit");
    Proc proc;
    proc.prepareToPlay (48000.0, 512);

    const auto result = proc.importSfz (sfz);
    INFO (result.error);
    REQUIRE (result.kitIds.size() == 1);
    CHECK (result.kitNames[0] == "Test Kit");
    CHECK (result.warnings.joinIntoString ("\n").contains ("gone.wav")); // said, not hidden
    // The files are in the library: the kit plays when the original folder is gone.
    CHECK (sfz.getParentDirectory().getParentDirectory().deleteRecursively());
    proc.setKit (result.kitIds[0]);
    REQUIRE (proc.drums().loadedKit == result.kitIds[0]);

    const auto kick = proc.padPatch (dp::Piece::Kick);
    REQUIRE (kick.has_value());
    CHECK (kick->engine == dp::EngineKind::Sfz);
    CHECK (kick->category == dp::PatchCategory::Kick);
    CHECK_FALSE (proc.padPatch (dp::Piece::Crash1).has_value()); // its file is gone: no silent pad

    const auto kit = proc.effectiveKit();
    CHECK (kit.genre == dp::kSfzGenre);
    REQUIRE (kit.chokeGroups.size() == 1); // group=2 off_by=1: the closed hat cuts the open one
    CHECK (kit.chokeGroups[0].pieces == std::vector<dp::Piece>{ dp::Piece::OpenHat });
    CHECK (kit.chokeGroups[0].cutBy == std::vector<dp::Piece>{ dp::Piece::ClosedHat });
    CHECK (kit.chokeGroups[0].fadeMs == Catch::Approx (40.0f));
    CHECK_FALSE (kit.chokeGroups[0].cutsItself);

    const auto first = play (proc, (int) dp::Piece::Snare);
    CHECK (first.noteOns() == 1);
    CHECK (first.peak() > 0.05f);
    Proc fresh; // the round robin's second step, on its own: the louder sample
    fresh.prepareToPlay (48000.0, 512);
    fresh.setKit (result.kitIds[0]);
    const auto ringOut = [&fresh] {
        for (int i = 0; i < 40; ++i) // 40 blocks: past the 0.2 s samples
        {
            juce::AudioBuffer<float> buffer (2, 512);
            juce::MidiBuffer midi;
            fresh.processBlock (buffer, midi);
        }
    };
    play (fresh, (int) dp::Piece::Kick); // another pad: its strikes are its own
    ringOut();
    const auto a = play (fresh, (int) dp::Piece::Snare).peak();
    ringOut();
    const auto b = play (fresh, (int) dp::Piece::Snare).peak();
    CHECK (b > a * 1.5f); // 0.6 after 0.2

    // A project keeps the kit and its sound.
    juce::MemoryBlock saved;
    proc.getStateInformation (saved);
    Proc reopened;
    reopened.prepareToPlay (48000.0, 512);
    reopened.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK (reopened.drums().loadedKit == result.kitIds[0]);
    CHECK (play (reopened, (int) dp::Piece::Kick).peak() > 0.05f);

    const auto text = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-not.sfz");
    REQUIRE (text.replaceWithText ("hello, not an instrument"));
    CHECK (proc.importSfz (text).error.isNotEmpty());
    CHECK (proc.importSfz (juce::File()).error.isNotEmpty());
    text.deleteFile();

    CHECK (proc.deleteUserKit (result.kitIds[0]));
    removeUserPatches();
}

TEST_CASE ("an .sfz kit installed from the catalogue goes, files and all, when uninstalled", "[sound][sfz][catalog]")
{
    removeUserPatches();
    const auto sfz = writeSfzKit ("dp-test-sfz-cat");
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    dp::CatalogKit from;
    from.id = "t4b1a5zz";
    from.name = "Tabla Test";
    from.percussion = true;
    from.keys = { { dp::Piece::HandDrum1Bass, 38 } };
    from.labels = { { dp::Piece::HandDrum1Bass, "Dayan" } };
    const auto result = proc.importSfz (sfz, &from);
    INFO (result.error);
    REQUIRE (result.kitIds.size() == 1);
    CHECK (result.kitNames[0] == "Tabla Test");
    proc.setKit (result.kitIds[0]);
    const auto kit = proc.effectiveKit();
    CHECK (kit.kind == dp::KitKind::PercussionOnly);
    CHECK (kit.origin.catalogId == "t4b1a5zz");
    const auto* dayan = dp::findKitPiece (kit, dp::Piece::HandDrum1Bass);
    REQUIRE (dayan != nullptr); // a slot the catalogue names: added, on its key, with its label
    CHECK (dayan->label == "Dayan");
    const auto patch = proc.padPatch (dp::Piece::HandDrum1Bass);
    REQUIRE (patch.has_value());
    const auto folder = userAssetDir ("samplekits")
                            .getChildFile (juce::String (patch->model).upToFirstOccurrenceOf ("/", false, false));
    CHECK (folder.isDirectory());

    CHECK (proc.uninstallCatalogKit ("t4b1a5zz") == 1);
    CHECK_FALSE (folder.exists()); // its samples went to the trash with it
    sfz.getParentDirectory().getParentDirectory().deleteRecursively();
    removeUserPatches();
}

TEST_CASE ("a catalogue key with a controller plays its region: the half-open hat on CC64", "[sound][sfz][catalog]")
{
    removeUserPatches();
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-sfz-cc");
    root.deleteRecursively();
    root.createDirectory();
    for (const auto& [name, value] : { std::pair{ "closed.wav", 0.2f }, std::pair{ "half.wav", 0.6f } })
    {
        std::ostringstream out;
        dp::synth::writeWav16 (out, std::vector<float> (9600, value), 48000);
        const auto s = out.str();
        REQUIRE (root.getChildFile (name).replaceWithData (s.data(), s.size()));
    }
    const auto sfz = root.getChildFile ("kit.sfz");
    REQUIRE (sfz.replaceWithText ("<group> key=42 amp_veltrack=0\n<region> hicc64=18 sample=closed.wav\n"
                                  "<region> locc64=19 sample=half.wav\n"));
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    dp::CatalogKit from;
    from.id = "cc64zzzz";
    from.name = "CC Test";
    from.keys = { { dp::Piece::HalfOpenHat, 42 } };
    from.controllers = { { dp::Piece::HalfOpenHat, 64, 60 } };
    const auto result = proc.importSfz (sfz, &from);
    INFO (result.error);
    REQUIRE (result.kitIds.size() == 1);
    proc.setKit (result.kitIds[0]);
    // A piece the General MIDI layout has not (the half-open hat): added, as a slot is.
    REQUIRE (dp::findKitPiece (proc.effectiveKit(), dp::Piece::HalfOpenHat) != nullptr);
    const auto half = proc.padPatch (dp::Piece::HalfOpenHat);
    REQUIRE (half.has_value());
    CHECK (std::find (half->params.begin(), half->params.end(), std::pair<std::string, float> ("cc64", 60.0f))
           != half->params.end());
    CHECK (play (proc, (int) dp::Piece::ClosedHat).peak() < 0.3f); // the closed hat: CC64 at 0
    CHECK (play (proc, (int) dp::Piece::HalfOpenHat).peak() > 0.4f); // the half-open region, not the closed one

    CHECK (proc.deleteUserKit (result.kitIds[0]));
    root.deleteRecursively();
    removeUserPatches();
}

TEST_CASE ("a catalogue key for a brush stroke gives the pad its brush sound", "[sound][sfz][catalog][articulation]")
{
    removeUserPatches();
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-sfz-brush");
    root.deleteRecursively();
    root.createDirectory();
    for (const auto& [name, value] : { std::pair{ "snare.wav", 0.6f }, std::pair{ "brush.wav", 0.2f } })
    {
        std::ostringstream out;
        dp::synth::writeWav16 (out, std::vector<float> (9600, value), 48000);
        const auto s = out.str();
        REQUIRE (root.getChildFile (name).replaceWithData (s.data(), s.size()));
    }
    const auto sfz = root.getChildFile ("kit.sfz");
    REQUIRE (sfz.replaceWithText ("<group> amp_veltrack=0\n<region> key=38 sample=snare.wav\n"
                                  "<region> key=70 sample=brush.wav\n"));
    Proc proc;
    proc.prepareToPlay (48000.0, 512);
    dp::CatalogKit from;
    from.id = "brushzzz";
    from.name = "Brush Test";
    from.articulations = { { dp::Piece::Snare, dp::Articulation::Brush, 70 },
                           { dp::Piece::Snare, dp::Articulation::Mallet, 99 } }; // 99: no sound there
    const auto result = proc.importSfz (sfz, &from);
    INFO (result.error);
    REQUIRE (result.kitIds.size() == 1);
    proc.setKit (result.kitIds[0]);
    const auto kit = proc.effectiveKit();
    const auto* brush = dp::findKitArticulation (kit, dp::Piece::Snare, dp::Articulation::Brush);
    REQUIRE (brush != nullptr);
    CHECK (brush->note == 70); // the MIDI out sends the kit's own key for it
    const auto loaded = dp::loadPatchXml (assetXml (juce::String (brush->voicePatch), "patches"));
    const auto* patch = std::get_if<dp::PatchDef> (&loaded);
    REQUIRE (patch != nullptr);
    CHECK (std::find (patch->params.begin(), patch->params.end(), std::pair<std::string, float> ("key", 70.0f))
           != patch->params.end());
    CHECK (dp::findKitArticulation (kit, dp::Piece::Snare, dp::Articulation::Mallet) == nullptr); // a silent key

    // The kit survives its save, brush and all.
    const auto again = dp::loadKitXml (dp::kitToXml (kit));
    REQUIRE (std::holds_alternative<dp::KitDef> (again));
    CHECK (dp::findKitArticulation (std::get<dp::KitDef> (again), dp::Piece::Snare, dp::Articulation::Brush)
           != nullptr);

    CHECK (proc.deleteUserKit (result.kitIds[0]));
    root.deleteRecursively();
    removeUserPatches();
}

TEST_CASE ("an SFZ kit's FLAC and AIFF samples read as the WAV ones do; anything else is not read", "[sound][sfz]")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-formats");
    dir.deleteRecursively();
    dir.createDirectory();
    juce::AudioBuffer<float> buffer (2, 1000);
    for (int i = 0; i < 1000; ++i)
    {
        buffer.setSample (0, i, 0.5f);
        buffer.setSample (1, i, -0.25f);
    }
    const auto write = [&] (juce::AudioFormat& format, const juce::String& name) {
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (dir.getChildFile (name));
        auto w = format.createWriterFor (
            out, juce::AudioFormatWriterOptions().withSampleRate (44100).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (w != nullptr);
        REQUIRE (w->writeFromAudioSampleBuffer (buffer, 0, 1000));
    };
    juce::FlacAudioFormat flac;
    juce::AiffAudioFormat aiff;
    write (flac, "a.flac");
    write (aiff, "a.aiff");
    for (const auto* name : { "a.flac", "a.aiff" })
    {
        INFO (name);
        const auto a = dp::plug::readAudioFile (dir.getChildFile (name).getFullPathName().toStdString());
        REQUIRE (a.has_value());
        CHECK (a->sampleRate == 44100);
        CHECK (a->channels == 2);
        REQUIRE (a->frames() == 1000);
        CHECK (a->samples[0] == Catch::Approx (0.5f).margin (1e-5));
        CHECK (a->samples[1] == Catch::Approx (-0.25f).margin (1e-5));
    }
    REQUIRE (dir.getChildFile ("a.txt").replaceWithText ("not audio"));
    CHECK_FALSE (dp::plug::readAudioFile (dir.getChildFile ("a.txt").getFullPathName().toStdString()).has_value());
    CHECK_FALSE (dp::plug::readAudioFile (dir.getChildFile ("none.wav").getFullPathName().toStdString()).has_value());
    dir.deleteRecursively();
}
