// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "Readout.h"
#include "SampleFiles.h"

#include "dp_synth/sfz_kit.hpp"
#include "dp_model/io.hpp"
#include "dp_model/kit_edit.hpp"
#include "dp_model/kit_suggest.hpp"
#include "dp_model/robust.hpp"
#include "dp_compose/import.hpp"
#include "dp_engine/smf.hpp"
#include <BinaryData.h>
#include <functional>
#include <atomic>
#include <map>
#include <mutex>
#include <algorithm>

using namespace dp::plug;

namespace
{
/**
 * An output of a layout as the sound board runs it.
 * @param o the layout's output.
 * @param noEffect the main settings' No effect (it silences every output's effects).
 * @return the settings.
 */
dp::synth::MasterSettings outputSettings (const dp::LayoutOutput& o, bool noEffect)
{
    dp::synth::MasterSettings s;
    s.noEffect = noEffect;
    s.compressor = o.compressor;
    s.reverbType = (dp::synth::ReverbType) o.reverbType; // the same types, in the same order
    s.reverbSize = o.reverbSize;
    s.reverbLevel = o.reverbLevel;
    s.volumeDb = o.volumeDb;
    return s;
}

/**
 * The MIDI channel a layer plays on, 0-based: its own when set, else its MIDI map's.
 * @param L the layer.
 * @param bridge its MIDI map.
 * @return 0..15.
 */
std::uint8_t midiChannelOf (const Layer& L, const dp::BridgeDef& bridge) noexcept
{
    const int own = L.channel_.load (std::memory_order_relaxed);
    return (std::uint8_t) (std::clamp (own > 0 ? own : (int) bridge.channel, 1, 16) - 1);
}

/**
 * The MIDI channel a pad plays on, 0-based: its output's when the layout sets one, else the layer's.
 * Audio thread.
 * @param L the layer.
 * @param bridge its MIDI map.
 * @param piece the pad.
 * @return 0..15.
 */
std::uint8_t midiChannelOf (Layer& L, const dp::BridgeDef& bridge, dp::Piece piece) noexcept
{
    {
        const dp::RtSnapshot<Layer::Routing>::RealtimeRead r (L.routing_);
        if (r)
            if (const int c = r->midiChannel[static_cast<std::size_t> (piece)]; c > 0)
                return (std::uint8_t) (std::clamp (c, 1, 16) - 1);
    }
    return midiChannelOf (L, bridge);
}

const Layer::Routing kNoRouting{}; // none published yet: every pad on output 1
} // namespace


DrumPersonaProcessor::DrumPersonaProcessor()
    // A stereo output that stays silent: DrumPersona only emits MIDI, but an AU
    // instrument ('aumu') without an audio output fails auval, and hosts that
    // route instruments expect one.
    // The percussion's own stereo output: off by default (summed into the main one), a host turns it on.
    // Outputs 2 to 16 are off until the host turns them on; their sound goes to output 1 meanwhile.
    // (A lambda: BusesProperties is protected, a member's lambda may name it.)
    : juce::AudioProcessor ([] {
          auto b = BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
          for (int o = 2; o <= dp::kNumOutputs; ++o)
              b = b.withOutput ("Out " + juce::String (o), juce::AudioChannelSet::stereo(), false);
          return b;
      }()),
      apvts (*this, nullptr, "PARAMS", makeLayout())
{
    powerParam_ = apvts.getRawParameterValue ("power");
    percParam_ = apvts.getRawParameterValue ("percussion");
    timingParam_ = apvts.getRawParameterValue ("timing");
    powerMinParam_ = apvts.getRawParameterValue ("powerMin");
    powerMaxParam_ = apvts.getRawParameterValue ("powerMax");
    percPowerParam_ = apvts.getRawParameterValue ("percPower");
    percDensityParam_ = apvts.getRawParameterValue ("percDensity");
    percTimingParam_ = apvts.getRawParameterValue ("percTiming");
    percPowerMinParam_ = apvts.getRawParameterValue ("percPowerMin");
    percPowerMaxParam_ = apvts.getRawParameterValue ("percPowerMax");
    drumsMuteParam_ = apvts.getRawParameterValue ("drumsMute");
    percMuteParam_ = apvts.getRawParameterValue ("percMute");
    drumsVolumeParam_ = apvts.getRawParameterValue ("drumsVolume");
    percVolumeParam_ = apvts.getRawParameterValue ("percVolume");
    simplifyParam_ = apvts.getRawParameterValue ("simplify");
    percSimplifyParam_ = apvts.getRawParameterValue ("percSimplify");
    layer (LayerId::Percussion).channel_.store (11); // beside General MIDI's drum channel
    layer (LayerId::Percussion).firstOutput_.store (9); // its layouts land on outputs 9 to 16
    for (auto& L : layers_) publishLayout (L);
    dp::synth::setAudioFileReader (&dp::plug::readAudioFile); // SFZ kits' samples: WAV, FLAC, AIFF, Ogg
    ensureUserTree();
    loadGlobalPrefs();
    loadThemes();
    loadLibrary();
    keepSavedState (currentState()); // a save from another thread before any change: the default song
}

void DrumPersonaProcessor::publishStyleGrid()
{
    styleGrid_.store ((std::uint32_t) style_.timeSignature.first << 24
                          | (std::uint32_t) style_.timeSignature.second << 16 | (std::uint32_t) style_.subdivision,
                      std::memory_order_relaxed);
}

juce::AudioProcessorValueTreeState::ParameterLayout DrumPersonaProcessor::makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    // Show WHOLE-NUMBER values in the UI (no decimals). A 0..1 value reads as a
    // 0..100 integer, a -1..1 value as a -100..100 integer. The format must come
    // from the PARAMETER (the APVTS attachment drives the textbox, overriding
    // Slider::setNumDecimalPlacesToDisplay). The round-trip string->value keeps
    // host automation stable.
    auto pct = [] {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)); })
            .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue() / 100.0f; });
    };
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID{ "power", 1 }, "Power", juce::NormalisableRange<float>{ 0.0f, 1.0f }, 0.7f, pct()));
    // Velocity min / max (the mixer's master strip): how soft and how hard the kit is played, as
    // the Power that would give it; the drummer still decides with the real Power (see
    // ComposeParams::powerMin). 0 and 100: no bound.
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID{ "powerMin", 1 }, "Velocity min", juce::NormalisableRange<float>{ 0.0f, 1.0f }, 0.0f, pct()));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID{ "powerMax", 1 }, "Velocity max", juce::NormalisableRange<float>{ 0.0f, 1.0f }, 1.0f, pct()));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID{ "percussion", 1 }, "Percussion", juce::NormalisableRange<float>{ 0.0f, 1.0f }, 0.5f, pct()));
    // Global Timing slider (third automatable target): -1..+1,
    // 0 = neutral. Negative rushes, positive lays back (applied as a +-20 ms
    // per-event offset in the RT; see ComposeParams::timing).
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID{ "timing", 1 }, "Timing", juce::NormalisableRange<float>{ -1.0f, 1.0f }, 0.0f, pct()));
    // The percussion layer's own. Its Power is read only while the power is unlinked (VST3 and AU fix
    // the parameter list when the plug-in loads, so these are always there).
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{ "percPower", 1 }, "Percussion power",
                                                             juce::NormalisableRange<float>{ 0.0f, 1.0f }, 0.7f,
                                                             pct()));
    layout.add (
        std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{ "percDensity", 1 }, "Percussion density",
                                                     juce::NormalisableRange<float>{ 0.0f, 1.0f }, 0.5f, pct()));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{ "percTiming", 1 }, "Percussion timing",
                                                             juce::NormalisableRange<float>{ -1.0f, 1.0f }, 0.0f,
                                                             pct()));
    layout.add (
        std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{ "percPowerMin", 1 }, "Percussion velocity min",
                                                     juce::NormalisableRange<float>{ 0.0f, 1.0f }, 0.0f, pct()));
    layout.add (
        std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{ "percPowerMax", 1 }, "Percussion velocity max",
                                                     juce::NormalisableRange<float>{ 0.0f, 1.0f }, 1.0f, pct()));
    // Each layer's volume, after its main bus: -60 dB is silence, 0 dB as mixed.
    const auto db = [] {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction (
                [] (float v, int) { return v <= -60.0f ? juce::String ("-inf dB") : juce::String (v, 1) + " dB"; })
            .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue(); });
    };
    for (const auto& [id, name] :
         { std::pair{ "drumsVolume", "Drums volume" }, std::pair{ "percVolume", "Percussion volume" } })
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID{ id, 1 }, name, juce::NormalisableRange<float>{ -60.0f, 6.0f, 0.1f }, 0.0f, db()));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID{ "drumsMute", 1 }, "Drums mute", false));
    layout.add (
        std::make_unique<juce::AudioParameterBool> (juce::ParameterID{ "percMute", 1 }, "Percussion mute", false));
    // Simplify, each layer's: fewer notes as it rises, down to the essentials; never softer (Power is).
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID{ "simplify", 1 }, "Simplify", juce::NormalisableRange<float>{ 0.0f, 1.0f }, 0.0f, pct()));
    layout.add (
        std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{ "percSimplify", 1 }, "Percussion simplify",
                                                     juce::NormalisableRange<float>{ 0.0f, 1.0f }, 0.0f, pct()));
    return layout;
}

void DrumPersonaProcessor::loadLibrary()
{
    auto st = dp::loadStyleXml (embeddedXml ("basic_rock_xml"));
    auto pe = dp::loadPersonaXml (embeddedXml ("marge_xml"));
    auto ki = dp::loadKitXml (embeddedXml ("standard_xml"));
    auto br = dp::loadBridgeXml (embeddedXml ("gm_channel10_xml"));
    auto sl = dp::loadPersonaXml (embeddedXml ("soundless_xml"));
    if (auto* s = std::get_if<dp::StyleDef> (&st))
    {
        style_ = *s;
        loadedStyle = s->id;
        publishStyleGrid();
    }
    if (auto* p = std::get_if<dp::PersonaDef> (&pe))
    {
        drums().persona_ = *p;
        drums().loadedPersona = p->id;
    }
    if (auto* k = std::get_if<dp::KitDef> (&ki))
    {
        drums().baseKit_ = *k;
        drums().kit_.publish (std::make_shared<const dp::KitDef> (*k)); // the worker gets it just below
        drums().loadedKit = k->id;
    }
    if (auto* b = std::get_if<dp::BridgeDef> (&br))
    {
        drums().bridge_.publish (std::make_shared<const dp::BridgeDef> (*b));
        drums().loadedBridge = b->id;
    }
    ready_ = ! loadedStyle.isEmpty() && ! drums().loadedPersona.isEmpty() && ! drums().loadedKit.isEmpty()
        && ! drums().loadedBridge.isEmpty();
    if (ready_)
    {
        // A small demo arrangement so playback moves through sections (the
        // per-part overrides change the feel via composeBarInSection). The real
        // editable structure comes with the structure UI.
        structure_ = dp::SongStructure ({
            makePart (dp::SectionKind::Intro, 2, 1),
            makePart (dp::SectionKind::Verse, 4, 2),
            makePart (dp::SectionKind::Chorus, 4, 2),
            makePart (dp::SectionKind::Bridge, 2, 1),
            makePart (dp::SectionKind::Outro, 2, 1),
        });
        drums().worker_ = std::make_unique<dp::ComposeWorker> (style_, drums().persona_, structure_, 16);
        drums().worker_->setTimeMap (&timeMap_);
        drums().worker_->setKit (drums().kit_.load());
        publishPercussionStyle();
        // The percussion's worker is made now and kept (the audio thread reads it without a
        // lock): with no percussionist it plays the Soundless persona, so nothing.
        auto& perc = layer (LayerId::Percussion);
        if (auto* none = std::get_if<dp::PersonaDef> (&sl)) perc.persona_ = *none;
        perc.bridge_.publish (drums().bridge_.load());
        perc.loadedBridge = drums().loadedBridge;
        perc.worker_ = std::make_unique<dp::ComposeWorker> (style_, perc.persona_, percussionStructure(), 16);
        perc.worker_->setTimeMap (&timeMap_);
        publishOverrides (perc.worker_.get(), percussionStructure());
        publishTriggers();
    }
}

void DrumPersonaProcessor::prepareToPlay (double sr, int maxBlock)
{
    sampleRate_ = sr;
    const auto block = static_cast<std::size_t> (std::max (maxBlock, 1));
    for (auto& L : layers_) // sizes the reverb: allocates, never on the audio thread
        L.board_.prepare (static_cast<float> (sr), std::max (maxBlock, 1));
    for (int o = 0; o < dp::kNumOutputs; ++o) // each layer's sound per output, before it is added in
    {
        outL_[(std::size_t) o].assign (block, 0.0f);
        outR_[(std::size_t) o].assign (block, 0.0f);
    }
    (void) juce::Time::getMillisecondCounterHiRes(); // its first call sets its clock up: not on the audio thread
}

void DrumPersonaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const int numSamples = buffer.getNumSamples();
    for (auto& L : layers_) L.board_.beginBlock();
    applyPadMix();
    applyMaster();
    scheduleBlock (numSamples, midi); // the hits: MIDI out, and queued for the internal sound
    renderInternalSound (buffer);
}

void DrumPersonaProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    buffer.clear();
    for (auto& L : layers_) L.board_.beginBlock(); // no hit: the voices and the reverb only run on
    renderInternalSound (buffer);
    buffer.clear();
}

void DrumPersonaProcessor::renderInternalSound (juce::AudioBuffer<float>& buffer) noexcept
{
    static const dp::synth::Voicing noVoices; // no kit published yet: nothing plays, tails still finish
    const int n = buffer.getNumSamples();
    const int channels = buffer.getNumChannels();
    // A host bus's channels (right null: a mono bus). A bus the host's buffer does not hold (off, or
    // fewer channels than promised) is left out.
    const auto busAt = [this, &buffer, channels] (int bus, float*& l, float*& r) {
        if (getBusCount (false) <= bus) return false;
        const int count = getChannelCountOfBus (false, bus);
        const int first = count > 0 ? getChannelIndexInProcessBlockBuffer (false, bus, 0) : 0;
        if (count <= 0 || channels < first + count) return false;
        l = buffer.getWritePointer (first);
        r = count > 1 ? buffer.getWritePointer (first + 1) : nullptr;
        return true;
    };
    float* mainL = nullptr;
    float* mainR = nullptr;
    if (! busAt (0, mainL, mainR) && channels > 0)
    {
        mainL = buffer.getWritePointer (0);
        mainR = channels > 1 ? buffer.getWritePointer (1) : nullptr;
    }
    if (mainL == nullptr || outL_[0].size() < static_cast<std::size_t> (n)) // no channel, or longer than promised
    {
        for (auto& L : layers_) L.board_.beginBlock();
        return;
    }
    // Each output on its own bus when the host turned it on and Mix all to output 1 is off (a
    // host may turn every output on and leave them unrouted: Reaper does), else on output 1.
    std::array<float*, dp::kNumOutputs> toL{}, toR{}, inL{}, inR{};
    const bool mixAll = mixAll_.load (std::memory_order_relaxed);
    for (int o = 0; o < dp::kNumOutputs; ++o)
    {
        const auto k = static_cast<std::size_t> (o);
        toL[k] = mainL;
        toR[k] = mainR;
        if (float *l = nullptr, *r = nullptr; o > 0 && ! mixAll && busAt (o, l, r))
        {
            toL[k] = l;
            toR[k] = r;
        }
        inL[k] = outL_[k].data();
        inR[k] = outR_[k].data();
    }
    const auto muted = outputMute_.load (std::memory_order_relaxed);
    const auto soloed = outputSolo_.load (std::memory_order_relaxed);
    const bool on = internalSound_.load (std::memory_order_relaxed);
    for (std::size_t l = 0; l < layers_.size(); ++l)
    {
        auto& L = layers_[l];
        {
            const VoicingSnapshot::RealtimeRead voicing (L.voicing_);
            L.board_.render (voicing ? *voicing : noVoices, on, L.internalMask_, inL.data(), inR.data(), n);
        }
        // The layer's volume, ramped over the block from the last one (no click when it moves).
        const float to = layerGain (static_cast<LayerId> (l)), from = shownGain_[l];
        shownGain_[l] = to;
        for (int o = 0; o < dp::kNumOutputs; ++o)
        {
            if (! L.board_.outputInUse (o)) continue; // its buffer holds nothing of this block
            const auto k = static_cast<std::size_t> (o);
            const bool heard = ((muted >> o) & 1u) == 0 && (soloed == 0 || ((soloed >> o) & 1u) != 0);
            float peak = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float g = heard ? from + (to - from) * (float) (i + 1) / (float) n : 0.0f;
                const float a = inL[k][i] * g, b = inR[k][i] * g;
                peak = std::max (peak, std::max (std::abs (a), std::abs (b)));
                if (toR[k] != nullptr)
                {
                    toL[k][i] += a;
                    toR[k][i] += b;
                }
                else
                    toL[k][i] += 0.5f * (a + b); // a mono bus: both sides summed
            }
            if (peak > outputPeak_[k].load (std::memory_order_relaxed))
                outputPeak_[k].store (peak, std::memory_order_relaxed);
        }
    }
}

void DrumPersonaProcessor::applyPadMix() noexcept
{
    for (std::size_t l = 0; l < layers_.size(); ++l) applyPadMix (layers_[l], layerHeard (static_cast<LayerId> (l)));
}

void DrumPersonaProcessor::applyPadMix (Layer& L, bool layerHeard) noexcept
{
    static const dp::synth::PadMixState defaults; // none published yet: both, at unity, in the centre, dry
    const PadMixSnapshot::RealtimeRead mix (L.padMix_);
    const auto& state = mix ? *mix : defaults;
    // Solo and Mute (listening only): a silenced pad keeps its MIDI, and its gain goes to 0 so a
    // sound already ringing stops too, its reverb send with it. Mute wins over Solo. A layer
    // muted or left out by another's Solo is silenced the same way, every pad of it.
    const dp::PieceMask solo = L.soloMask_.load();
    const dp::PieceMask heard =
        layerHeard ? (solo.any() ? solo : dp::PieceMask::all()) & ~L.muteMask_.load() : dp::PieceMask{};
    L.internalMask_ = L.midiMask_ = dp::PieceMask::all();
    for (std::size_t i = 0; i < state.pads.size(); ++i)
    {
        const auto& pad = state.pads[i];
        const auto piece = static_cast<dp::Piece> (i);
        if (! pad.internal) L.internalMask_.set (piece, false);
        if (! pad.midi) L.midiMask_.set (piece, false);
        const float gain = heard.test (piece) ? dp::synth::padGain (pad.levelDb) : 0.0f;
        // shortcut: the gain jumps at the block edge (no ramp); a mute mid-note may click. Ramp in the bank if heard.
        L.board_.setPadMix (static_cast<int> (i), gain, pad.pan, pad.reverbSend);
        L.board_.setPadShape (static_cast<int> (i), pad.tune, pad.decay, pad.tone);
    }
}

void DrumPersonaProcessor::applyMaster() noexcept
{
    // shortcut: each layer's board has its own outputs' effects (an output both layers play on
    // runs two reverbs, two compressors, summed); share them if the sum sounds wrong or costs too much.
    const MasterSnapshot::RealtimeRead m (master_);
    const auto global = m ? *m : dp::synth::MasterSettings{};
    {
        // One set of effects per output, both layers' boards alike: the layout that names it (the
        // drums' first), else the main settings.
        const dp::RtSnapshot<Layer::Routing>::RealtimeRead rd (drums().routing_),
            rp (layer (LayerId::Percussion).routing_);
        const auto& d = rd ? *rd : kNoRouting;
        const auto& p = rp ? *rp : kNoRouting;
        for (int o = 0; o < dp::kNumOutputs; ++o)
        {
            const auto k = static_cast<std::size_t> (o);
            const auto s = d.named[k] ? outputSettings (d.outputs[k], global.noEffect)
                : p.named[k]          ? outputSettings (p.outputs[k], global.noEffect)
                                      : global;
            for (auto& L : layers_) L.board_.setOutput (o, s);
        }
    }
    for (auto& L : layers_)
    {
        const dp::RtSnapshot<Layer::Routing>::RealtimeRead routing (L.routing_);
        const auto& r = routing ? *routing : kNoRouting;
        for (int p = 0; p < dp::kNumPieces; ++p)
            L.board_.setPadOutput (p, r.output[static_cast<std::size_t> (p)], r.shared[static_cast<std::size_t> (p)]);
        L.board_.setSharedReverb (r.room);
    }
}

void DrumPersonaProcessor::setMaster (const dp::synth::MasterSettings& settings)
{
    // What the project text would give: the same limits wherever the settings come from.
    master_.publish (std::make_shared<const dp::synth::MasterSettings> (
        dp::synth::parseMasterSettings (dp::synth::masterSettingsToString (settings))));
}

dp::synth::MasterSettings DrumPersonaProcessor::master() const
{
    if (const auto m = master_.load()) return *m;
    return {};
}

void DrumPersonaProcessor::setPadMix (dp::Piece piece, const dp::synth::PadMixEntry& entry)
{ setPadMix (editedLayer_, piece, entry); }

void DrumPersonaProcessor::setPadMix (LayerId id, dp::Piece piece, const dp::synth::PadMixEntry& entry)
{
    auto state = padMix (id);
    // What the project text would give: the same limits wherever the entry comes from.
    dp::synth::PadMixState only;
    only.pads[static_cast<std::size_t> (piece)] = entry;
    state.pads[static_cast<std::size_t> (piece)] =
        dp::synth::parsePadMix (dp::synth::padMixToString (only)).pads[static_cast<std::size_t> (piece)];
    layer (id).padMix_.publish (std::make_shared<const dp::synth::PadMixState> (state));
}

dp::synth::PadMixState DrumPersonaProcessor::padMix() const { return padMix (editedLayer_); }

dp::synth::PadMixState DrumPersonaProcessor::padMix (LayerId id) const
{
    if (const auto m = layer (id).padMix_.load()) return *m;
    return {};
}

void DrumPersonaProcessor::scheduleBlock (int numSamples, juce::MidiBuffer& midi)
{
    // DrumPersona is a generator: read the incoming NoteOns (part triggers,
    //) and drop the host's input, or it would come out of our MIDI output
    // as stray drum hits. Fixed array: no allocation.
    // The raw bytes: MidiMessage would allocate for a long event (a host's SysEx).
    int trigNotes[16];
    int numTrigNotes = 0;
    for (const auto meta : midi)
        if (meta.numBytes == 3 && (meta.data[0] & 0xF0) == 0x90 && meta.data[2] > 0 && numTrigNotes < 16)
            trigNotes[numTrigNotes++] = meta.data[1];
    midi.clear();
    // A block with no sample (a host's flush call): a clicked pad waits for the next one.
    if (! ready_ || numSamples <= 0) return;

    // Pad audition (UI -> audio): emit a one-shot note for every piece the user
    // clicked since the last block. Works whether or not the transport is
    // playing. Lock-free pop; kit/bridge read wait-free (RtSnapshot).
    for (auto& L : layers_)
    {
        const dp::PieceMask aud = L.auditionMask_.exchangeClear();
        if (! aud.any()) continue;
        const KitSnapshot::RealtimeRead kitA (L.kit_);
        const BridgeSnapshot::RealtimeRead brA (L.bridge_);
        if (kitA && brA)
        {
            for (int i = 0; i < dp::kNumPieces; ++i)
            {
                if (! aud.test ((dp::Piece) i)) continue;
                const std::uint8_t ch = midiChannelOf (L, *brA, (dp::Piece) i);
                auto gm = dp::kitNote (*kitA, (dp::Piece) i);
                if (! gm) continue;
                const std::uint8_t note = dp::bridgeNote (*brA, *gm);
                if (L.midiMask_.test ((dp::Piece) i))
                {
                    midi.addEvent (juce::MidiMessage::noteOn ((int) ch + 1, (int) note, (juce::uint8) 100), 0);
                    midi.addEvent (juce::MidiMessage::noteOff ((int) ch + 1, (int) note), std::min (1, numSamples - 1));
                }
                L.board_.queue (i, 100.0f / 127.0f, 0, chokeMaskFor ((dp::Piece) i, *brA));
            }
        }
    }

    blockCount_.fetch_add (1, std::memory_order_relaxed); // the heartbeat: no block = the host stopped us
    playing_.store (false, std::memory_order_relaxed);
    if (scheduleGridLoop (numSamples, midi)) return; // a grid on its own clock takes the place of the song
    auto* ph = getPlayHead();
    if (ph == nullptr) return;
    const auto pos = ph->getPosition();
    if (! pos.hasValue() || ! pos->getIsPlaying())
    {
        nextPpq_ = -1.0e9; // next play = a start
        if (pos.hasValue()) prepareWindowWhileStopped (*pos);
        return;
    }
    const auto ppqOpt = pos->getPpqPosition();
    const auto bpmOpt = pos->getBpm();
    if (! ppqOpt.hasValue() || ! bpmOpt.hasValue()) return;

    const double ppqStart = *ppqOpt;
    const double bpm = *bpmOpt;
    const double samplesPerQuarter = (60.0 / bpm) * sampleRate_;

    // v1: the time signature FOLLOWS THE DAW (AGENTS.md "Product decisions").
    // Use the host signature when present, else the style's. The effective
    // signature drives the sample->tick mapping (the host owns the transport)
    // and is published to the worker, which composes on it when the style
    // supports it, else on a neutral fallback grid.
    const std::uint32_t grid = styleGrid_.load (std::memory_order_relaxed);
    std::uint8_t sigNum = (std::uint8_t) (grid >> 24);
    std::uint8_t sigDen = (std::uint8_t) (grid >> 16);
    const auto styleSubdivision = (std::uint16_t) grid;
    if (const auto hostSig = pos->getTimeSignature())
    {
        // Host data is a trust boundary: a value past 255 would wrap into a
        // valid-looking meter (259 -> 3), so it is refused, not cast.
        if (hostSig->numerator > 0 && hostSig->denominator > 0 && hostSig->numerator <= 255
            && hostSig->denominator <= 255)
        {
            sigNum = static_cast<std::uint8_t> (hostSig->numerator);
            sigDen = static_cast<std::uint8_t> (hostSig->denominator);
        }
    }
    const auto ts = dp::TimeSignature::make (sigNum, sigDen);
    if (! ts) return;
    // Playback's grid: exact for every meter (a ternary style in 7/8 plays 24).
    const auto tpbOpt = ts->ticksPerBar (dp::playbackSubdivision (styleSubdivision, sigNum, sigDen));
    if (! tpbOpt) return;
    // Remember what playback ran at, so a .mid export renders the same thing.
    lastBpm_.store (bpm, std::memory_order_relaxed);
    lastSig_.store ((std::uint16_t) ((sigNum << 8) | sigDen), std::memory_order_relaxed);
    const std::uint16_t tpb = *tpbOpt;

    // Quarters per bar = numerator * 4/denominator.
    const double quartersPerBar = static_cast<double> (ts->numerator) * 4.0 / ts->denominator;
    const double ppqEnd = ppqStart + (numSamples / samplesPerQuarter);

    // Tell the worker which bar/params we need, then READ the published cache.
    // processBlock never composes or allocates: on a cache miss (worker
    // still catching up) it simply emits nothing for that tick this block.
    // Which bar this is. The host's own bar start (VST3 barPositionMusic, CLAP
    // bar_start) and bar number (CLAP only) feed the learned TimeMap, so a song
    // with meter changes keeps its downbeats on the host's. ppq / quarters-per-
    // bar would assume one meter since bar 1. A host without a bar start (or a
    // bar start that does not frame this block) falls back to that formula.
    std::int64_t rawBlockBar = (std::int64_t) std::floor (ppqStart / quartersPerBar);
    double ppqOrigin = 0.0; // host ppq of "bar 0" in the current meter, for the scheduler
    if (const auto barStart = pos->getPpqPositionOfLastBarStart();
        barStart && *barStart <= ppqStart + 1e-6 && ppqStart - *barStart < quartersPerBar + 1e-6)
    {
        const auto hostBar = pos->getBarCount();
        rawBlockBar = timeMap_.observe (*barStart, hostBar ? std::optional<std::int64_t> (*hostBar) : std::nullopt,
                                        sigNum, sigDen, ppqStart, bpm, ppqEnd - ppqStart);
        ppqOrigin = *barStart - (double) rawBlockBar * quartersPerBar;
    }

    // Trigger arming: an incoming NoteOn matching a part's trigger note
    // jumps playback to that part at the next bar boundary. We realise the jump
    // as a bar OFFSET added to the host bar (the host transport keeps running).
    armTriggersFromMidi (trigNotes, numTrigNotes, rawBlockBar);
    const std::int64_t blockBar = rawBlockBar + triggerBarOffset_.load (std::memory_order_relaxed);
    currentBar_.store ((std::uint64_t) std::max<std::int64_t> (0, blockBar), std::memory_order_relaxed);
    const double barPhase = std::clamp ((ppqStart - ppqOrigin) / quartersPerBar - (double) rawBlockBar, 0.0, 1.0);
    barPhase_.store ((float) barPhase, std::memory_order_relaxed);
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    playClock_.publish (dp::PlayPoint{ (std::uint64_t) std::max<std::int64_t> (0, blockBar), barPhase,
                                       bpm / 60.0 / quartersPerBar, nowMs * 0.001, (double) numSamples / sampleRate_ });
    playing_.store (true, std::memory_order_relaxed);
    stoppedBar_ = -1; // the next stop asks again, wherever the playhead lands
    const auto needBar = (std::uint64_t) std::max<std::int64_t> (0, blockBar);
    for (std::size_t l = 0; l < layers_.size(); ++l)
    {
        const dp::ComposeParams params = hostComposeParams (static_cast<LayerId> (l), sigNum, sigDen, bpm);
        if (isNonRealtime())
            layers_[l].worker_->ensureComposed (needBar, params); // a bounce has no deadline: never outrun the worker
        else
            layers_[l].worker_->request (needBar, params);
    }

    // Schedule every hit whose play time (grid tick + micro-timing) falls in
    // this block. Block-size independent, so a replay sounds the same.
    // A start / locate / loop wrap is detected by the block not starting where
    // the previous one ended. Tolerance 1 ms: host ppq rounding and tempo ramps
    // drift far less, while any real jump is much larger. A false "jump" would
    // replay a pulled-ahead hit, so the tolerance errs on the continuous side.
    dp::BlockWindow w;
    // On the bar grid of the current meter, anchored at the host's bar start:
    // bar `rawBlockBar` begins exactly where the host's bar does. A meter
    // change moves the origin, never the bar line it happens on.
    w.ppqStart = ppqStart - ppqOrigin;
    w.ppqEnd = ppqEnd - ppqOrigin;
    w.samplesPerQuarter = samplesPerQuarter;
    w.msPerQuarter = 60000.0 / bpm;
    w.ticksPerQuarter = static_cast<double> (tpb) / quartersPerBar;
    w.ticksPerBar = tpb;
    w.barOffset = triggerBarOffset_.load (std::memory_order_relaxed);
    w.numSamples = numSamples;
    // A trigger jump swaps the content under the playhead: treat it as a
    // jump too, so the new part's pulled-ahead downbeat is not lost.
    w.continuous = std::abs (ppqStart - nextPpq_) * w.msPerQuarter < 1.0 && w.barOffset == lastBarOffset_;
    bool played = false; // the drums had their bars: this block counts as played
    for (std::size_t l = 0; l < layers_.size(); ++l)
    {
        auto& L = layers_[l];
        // Wait-free reads (RtSnapshot): no lock, and no object is ever freed here.
        const auto cache = L.worker_->realtimeCache();
        // Snapshot kit + bridge once per block (the UI may swap them meanwhile).
        const KitSnapshot::RealtimeRead kit (L.kit_);
        const BridgeSnapshot::RealtimeRead bridge (L.bridge_);
        if (! cache || ! kit || ! bridge) continue;
        if (l == 0) played = true;
        // A bar keeps the values it started with (the export plays it so), once per pass over it.
        if (needBar != L.lastNoted_ && cache->bar (needBar) != nullptr)
        {
            L.notePlayed (needBar, cache->params);
            L.lastNoted_ = needBar;
        }
        if (! layerHeard (static_cast<LayerId> (l))) continue; // muted, or another layer soloed: no MIDI, no sound
        dp::forEachHitInBlock (
            w, [&cache] (std::uint64_t b) { return cache->bar (b); }, // READ only, never compose
            [&] (const dp::Event& ev, int sampleOffset) {
                emitHit (L, ev, sampleOffset, numSamples, *kit, *bridge, midi);
            });
    }
    if (! played) return; // the drums' worker is catching up: the next block is a jump, its hits come back
    nextPpq_ = ppqEnd;
    lastBarOffset_ = w.barOffset;
}

void DrumPersonaProcessor::armTriggersFromMidi (const int* notes, int count, std::int64_t rawBlockBar) noexcept
{
    // Read the published trigger table wait-free; never touch structure_ here.
    const TriggerSnapshot::RealtimeRead trig (triggers_);
    if (! trig || trig->empty()) return;
    for (int k = 0; k < count; ++k)
    {
        const int note = notes[k];
        for (const auto& [n, startBar] : *trig)
            if (n == note)
            {
                // Make `startBar` play on the NEXT host bar: offset so that
                // rawBlockBar+1 maps to startBar.
                triggerBarOffset_.store ((std::int64_t) startBar - (rawBlockBar + 1), std::memory_order_relaxed);
                break;
            }
    }
}

void DrumPersonaProcessor::emitHit (Layer& L, const dp::Event& ev, int sampleOffset, int numSamples,
                                    const dp::KitDef& kit, const dp::BridgeDef& bridge, juce::MidiBuffer& midi) noexcept
{
    const std::uint8_t ch = midiChannelOf (L, bridge, ev.piece);
    auto gm = dp::kitNote (kit, ev.piece, ev.articulation);
    if (! gm) return;
    const std::uint8_t note = dp::bridgeNote (bridge, *gm);
    const std::uint8_t vel = std::max<std::uint8_t> (1, ev.velocity);
    if (L.midiMask_.test (ev.piece))
    {
        if (bridge.hihatUseCc)
            if (auto open = dp::hatOpenness (ev.piece))
                midi.addEvent (juce::MidiMessage::controllerEvent ((int) ch + 1, (int) bridge.hihatCc, (int) *open),
                               sampleOffset);
        midi.addEvent (juce::MidiMessage::noteOn ((int) ch + 1, (int) note, (juce::uint8) vel), sampleOffset);
        midi.addEvent (juce::MidiMessage::noteOff ((int) ch + 1, (int) note),
                       std::min (sampleOffset + 1, numSamples - 1));
    }
    L.board_.queue ((int) ev.piece, (float) vel / 127.0f, sampleOffset, chokeMaskFor (ev.piece, bridge),
                    ev.articulation);
    L.hitMask_.set (ev.piece);
}

dp::PieceMask DrumPersonaProcessor::chokeMaskFor (dp::Piece piece, const dp::BridgeDef& bridge) noexcept
{
    // A hit cuts the other pieces of its choke groups (a closed hi-hat cuts the open one).
    dp::PieceMask mask;
    for (const auto& group : bridge.chokeGroups)
        if (std::find (group.begin(), group.end(), piece) != group.end())
            for (const auto other : group)
                if (other != piece) mask.set (other);
    return mask;
}


void DrumPersonaProcessor::prepareWindowWhileStopped (const juce::AudioPlayHead::PositionInfo& pos) noexcept
{
    // Stopped, maybe after a locate: ask once for the bar under the playhead, so
    // its window is composed before play starts and the first downbeat sounds.
    // One request per new bar only, so an idle instance does not keep the worker awake.
    const auto ppq = pos.getPpqPosition();
    if (! ppq) return;
    const std::uint16_t sig = lastSig_.load (std::memory_order_relaxed);
    const std::uint32_t grid = styleGrid_.load (std::memory_order_relaxed);
    const std::uint8_t num = sig != 0 ? (std::uint8_t) (sig >> 8) : (std::uint8_t) (grid >> 24);
    const std::uint8_t den = sig != 0 ? (std::uint8_t) (sig & 0xFF) : (std::uint8_t) (grid >> 16);
    if (num == 0 || den == 0) return;
    const double quartersPerBar = num * 4.0 / den;
    const auto bar =
        (std::int64_t) std::floor (*ppq / quartersPerBar) + triggerBarOffset_.load (std::memory_order_relaxed);
    if (bar == stoppedBar_) return;
    stoppedBar_ = bar;
    for (std::size_t l = 0; l < layers_.size(); ++l)
        layers_[l].worker_->request (
            (std::uint64_t) std::max<std::int64_t> (0, bar),
            hostComposeParams (static_cast<LayerId> (l), num, den, lastBpm_.load (std::memory_order_relaxed)));
}

dp::ComposeParams DrumPersonaProcessor::hostComposeParams (LayerId id, std::uint8_t num, std::uint8_t den,
                                                           double bpm) const noexcept
{
    const bool perc = id == LayerId::Percussion;
    dp::ComposeParams p{ layerPower (id),
                         (perc ? percDensityParam_ : percParam_)->load(),
                         (perc ? percTimingParam_ : timingParam_)->load(),
                         num,
                         den,
                         (perc ? layer (LayerId::Percussion).accents_ : accents_).load (std::memory_order_relaxed),
                         (float) std::round (bpm) }; // whole BPM: a steady tempo never recomposes
    p.powerMin = (perc ? percPowerMinParam_ : powerMinParam_)->load();
    p.powerMax = (perc ? percPowerMaxParam_ : powerMaxParam_)->load();
    p.simplify = (perc ? percSimplifyParam_ : simplifyParam_)->load();
    return p;
}

float DrumPersonaProcessor::layerPower (LayerId id) const noexcept
{
    const float drumsPower = powerParam_->load();
    if (id == LayerId::Drums) return drumsPower;
    if (! powerLinked()) return percPowerParam_->load();
    return std::clamp (drumsPower + percussionPowerOffset(), 0.0f, 1.0f);
}

bool DrumPersonaProcessor::layerMuted (LayerId id) const noexcept
{ return (id == LayerId::Drums ? drumsMuteParam_ : percMuteParam_)->load() >= 0.5f; }

bool DrumPersonaProcessor::layerHeard (LayerId id) const noexcept
{
    if (layerMuted (id)) return false; // Mute wins over Solo
    const bool anySolo = layerSoloed (LayerId::Drums) || layerSoloed (LayerId::Percussion);
    return ! anySolo || layerSoloed (id);
}

void DrumPersonaProcessor::setLayerMuted (LayerId id, bool on)
{
    if (auto* p = apvts.getParameter (id == LayerId::Drums ? "drumsMute" : "percMute"))
        p->setValueNotifyingHost (on ? 1.0f : 0.0f);
}

int DrumPersonaProcessor::layerChannel (LayerId id) const noexcept
{
    const auto& L = layer (id);
    if (const int own = L.channel_.load (std::memory_order_relaxed); own > 0) return own;
    const auto bridge = L.bridge_.load();
    return bridge ? std::clamp ((int) bridge->channel, 1, 16) : 10;
}

void DrumPersonaProcessor::setLayerChannel (LayerId id, int channel)
{
    const int lowest = id == LayerId::Drums ? 0 : 1; // the drums may go back to their MIDI map's
    layer (id).channel_.store ((std::uint8_t) std::clamp (channel, lowest, 16), std::memory_order_relaxed);
}

void DrumPersonaProcessor::setPowerLinked (bool on)
{
    if (on == powerLinked()) return;
    if (! on)
    {
        // It starts from what it played linked: that Power, and the drums' part powers.
        if (auto* p = apvts.getParameter ("percPower")) p->setValueNotifyingHost (layerPower (LayerId::Percussion));
        for (std::size_t i = 0; i < structure_.size(); ++i)
            if (auto* part = structure_.at (i))
            {
                part->percussion.powerOffset = part->powerOffset;
                part->percussion.powerOffsetEnd = part->powerOffsetEnd;
            }
    }
    powerLinked_.store (on, std::memory_order_relaxed);
    restructure();
}

void DrumPersonaProcessor::setPercussionPowerOffset (float offset)
{ percOffset_.store (std::clamp (offset, -0.5f, 0.5f), std::memory_order_relaxed); }

dp::SongStructure DrumPersonaProcessor::percussionStructure() const
{
    auto view = dp::percussionView (structure_, powerLinked(), kSoundlessId);
    // The percussion ends as the drums do (a fade fades both); its own last strokes stay its own.
    if (view.size() > 0) view.at (view.size() - 1)->outroOverride = resolvedOutroDials (view.size() - 1);
    return view;
}

void DrumPersonaProcessor::restructure (bool overrides)
{
    if (auto& w = drums().worker_)
    {
        w->reconfigureStructure (structure_);
        if (overrides) publishOverrides (w.get(), structure_);
    }
    if (auto& w = layer (LayerId::Percussion).worker_)
    {
        // shortcut: the percussion's overrides are loaded again on every change (a part that rests
        // plays the Soundless persona, which a link change can bring in); cache them if a drag stutters.
        const auto view = percussionStructure();
        w->reconfigureStructure (view);
        publishOverrides (w.get(), view);
    }
}

void DrumPersonaProcessor::setPartPercussionPlays (std::size_t i, bool on)
{
    if (auto* head = structure_.at (structure_.groupHead (i)))
    {
        head->percussion.plays = on;
        restructure();
    }
}

void DrumPersonaProcessor::setPartPercussionist (std::size_t i, const juce::String& personaId)
{
    if (auto* head = structure_.at (structure_.groupHead (i)))
    {
        head->percussion.personaOverride = personaId.toStdString();
        restructure();
    }
}

void DrumPersonaProcessor::setPartPercussionPower (std::size_t i, float offset)
{
    if (powerLinked()) return; // linked, the drums' part power plays
    if (auto* head = structure_.at (structure_.groupHead (i)))
    {
        head->percussion.powerOffset = std::clamp (offset, -0.5f, 0.5f);
        restructure();
    }
}

void DrumPersonaProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree state;
    {
        // A state the host gave us that is not applied yet (it arrived off the
        // message thread): that is the project, return it unchanged.
        const juce::ScopedLock sl (pendingLock_);
        if (pendingState_.isValid())
        {
            if (auto xml = pendingState_.createXml()) copyXmlToBinary (*xml, dest);
            return;
        }
    }
    // The song is the message thread's (the editor rewrites it there). A host may save from
    // another thread (JUCE does not promise which): then the parameters are read live (the
    // APVTS locks its own copy) and the rest as the message thread last kept it.
    // shortcut: kept on each song change the editor notices (about once a second), on a load, and
    // on each save from the message thread; a change in the last second is missed off it.
    auto* mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || mm->isThisTheMessageThread())
    {
        state = currentState();
        keepSavedState (state);
    }
    else
    {
        state = apvts.copyState();
        const juce::ScopedLock sl (pendingLock_);
        for (int i = 0; i < savedState_.getNumProperties(); ++i)
        {
            const auto name = savedState_.getPropertyName (i);
            state.setProperty (name, savedState_[name], nullptr);
        }
    }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void DrumPersonaProcessor::keepSavedState (const juce::ValueTree& state)
{
    const juce::ScopedLock sl (pendingLock_);
    savedState_ = state.createCopy();
}

juce::ValueTree DrumPersonaProcessor::currentState()
{
    // Persist the APVTS params AND the chosen style/drummer: store them
    // as properties on the state ValueTree so a reopened project restores them.
    auto state = apvts.copyState();
    // An asset the project names but this machine lacks keeps its id, so the
    // project finds it again once the file is back (until the user picks another).
    state.setProperty ("dp_style", missingStyle_.isNotEmpty() ? missingStyle_ : loadedStyle, nullptr);
    state.setProperty ("dp_persona",
                       drums().missingPersona_.isNotEmpty() ? drums().missingPersona_ : drums().loadedPersona, nullptr);
    if (drums().songMood_.isNotEmpty()) state.setProperty ("dp_mood", drums().songMood_, nullptr);
    if (drums().loadedPercussionStyle.isNotEmpty())
        state.setProperty ("dp_percussionStyle", drums().loadedPercussionStyle, nullptr);
    state.setProperty ("dp_kit", drums().loadedKit, nullptr);
    // The project's retouches to that kit (pads on/off, muted, redirected,
    // notes, labels), only when there are any.
    if (kitModified()) state.setProperty ("dp_kitedit", juce::String (dp::kitToXml (effectiveKit())), nullptr);
    state.setProperty ("dp_bridge", drums().missingBridge_.isNotEmpty() ? drums().missingBridge_ : drums().loadedBridge,
                       nullptr);
    if (const int ch = drums().channel_.load(); ch > 0) state.setProperty ("dp_channel", ch, nullptr);
    {
        // The percussion layer, when it has a player (or names one this machine lacks).
        const auto& P = layer (LayerId::Percussion);
        if (hasLayer (LayerId::Percussion) || P.missingPersona_.isNotEmpty())
        {
            state.setProperty ("dp_perc_persona", P.missingPersona_.isNotEmpty() ? P.missingPersona_ : P.loadedPersona,
                               nullptr);
            state.setProperty ("dp_perc_kit", P.loadedKit, nullptr);
            if (const auto eff = effectiveKit (P); ! dp::sameKitContent (eff, P.baseKit_))
                state.setProperty ("dp_perc_kitedit", juce::String (dp::kitToXml (eff)), nullptr);
            state.setProperty ("dp_perc_bridge", P.loadedBridge, nullptr);
            if (P.songMood_.isNotEmpty()) state.setProperty ("dp_perc_mood", P.songMood_, nullptr);
            if (P.loadedPercussionStyle.isNotEmpty())
                state.setProperty ("dp_perc_style", P.loadedPercussionStyle, nullptr);
            if (const auto mix = P.padMix_.load())
                if (const auto text = dp::synth::padMixToString (*mix); ! text.empty())
                    state.setProperty ("dp_perc_padmix", juce::String (text), nullptr);
        }
        state.setProperty ("dp_perc_channel", (int) P.channel_.load(), nullptr);
        state.setProperty ("dp_perc_accents", (double) P.accents_.load(), nullptr);
        state.setProperty ("dp_percLink", powerLinked(), nullptr);
        state.setProperty ("dp_percOffset", (double) percussionPowerOffset(), nullptr);
    }
    for (const auto id : { LayerId::Drums, LayerId::Percussion }) // each layer's output layout
    {
        const juce::String k = id == LayerId::Drums ? "d" : "p";
        const auto& L = layer (id);
        const auto named = L.missingLayout_.isNotEmpty() ? L.missingLayout_ : L.loadedLayout;
        if (named.isNotEmpty()) state.setProperty ("dp_layout_" + k, named, nullptr);
        if (layoutModified (id))
            state.setProperty ("dp_layoutedit_" + k, juce::String (dp::outputLayoutToXml (L.layout_)), nullptr);
        state.setProperty ("dp_firstOut_" + k, firstOutput (id), nullptr);
    }
    if (! mixAllToOne()) state.setProperty ("dp_mixAll", false, nullptr);
    if (projectPrefs_) state.setProperty ("dp_prefs", juce::String (dp::prefsToXml (*projectPrefs_)), nullptr);
    state.setProperty ("dp_accents", (double) accents_.load(), nullptr);
    if (const auto mix = dp::synth::padMixToString (padMix()); ! mix.empty())
        state.setProperty ("dp_padmix", juce::String (mix), nullptr);
    state.setProperty ("dp_master", juce::String (dp::synth::masterSettingsToString (master())), nullptr);
    state.setProperty ("dp_view", mixerView_ ? "mixer" : "pads", nullptr);
    if (showPercussion_) state.setProperty ("dp_showPercussion", true, nullptr);
    if (! drumsOpen_) state.setProperty ("dp_drumsFolded", true, nullptr);
    if (percOpen_) state.setProperty ("dp_percOpen", true, nullptr);
    {
        juce::StringArray folded; // the sections the user folded (none = all open)
        for (std::size_t i = 0; i < sectionsOpen_.size(); ++i)
            if (! sectionsOpen_[i]) folded.add (kSectionKeys[i]);
        if (! folded.isEmpty()) state.setProperty ("dp_folded", folded.joinIntoString (","), nullptr);
    }
    if (editorW_ > 0 && editorH_ > 0)
    {
        state.setProperty ("dp_w", editorW_, nullptr);
        state.setProperty ("dp_h", editorH_, nullptr);
    }
    // Persist the edited arrangement via the pure, unit-tested
    // serializer in dp_model (keeps the DAW-state format out of the plugin).
    state.setProperty ("dp_structure", juce::String (dp::serializeStructure (structure_)), nullptr);
    // The styles built from a grid that the song and its parts use and the library does not hold.
    if (const auto working = workingStylesInUse(); working.isNotEmpty())
        state.setProperty ("dp_workstyles", working, nullptr);
    state.setProperty ("dp_newPartLink", (int) newPartLink_, nullptr);
    // The user's notes (the Bar Lab), each layer's: by part uid, bar and repeat, pieces by name.
    state.setProperty ("dp_notes", juce::String (dp::serializeBarEdits (drums().barEdits_)), nullptr);
    state.setProperty ("dp_percNotes", juce::String (dp::serializeBarEdits (layer (LayerId::Percussion).barEdits_)),
                       nullptr);
    return state;
}

void DrumPersonaProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (! xml) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    // The state rewrites what the editor reads and calls the editor back: it is
    // applied on the message thread. A host may restore from another thread
    // (JUCE does not promise which): then it is applied there a moment later,
    // and getStateInformation returns it meanwhile, so nothing is lost.
    auto* mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || mm->isThisTheMessageThread())
    {
        applyState (tree);
        return;
    }
    {
        const juce::ScopedLock sl (pendingLock_);
        pendingState_ = tree;
    }
    juce::MessageManager::callAsync ([alive = alive_, this] {
        if (! *alive) return; // the plug-in was deleted meanwhile
        juce::ValueTree t;
        {
            const juce::ScopedLock sl (pendingLock_);
            t = std::exchange (pendingState_, juce::ValueTree());
        }
        if (t.isValid()) applyState (t); // the latest state wins
    });
}

void DrumPersonaProcessor::applyState (const juce::ValueTree& tree)
{
    jassert (juce::MessageManager::getInstanceWithoutCreating() == nullptr
             || juce::MessageManager::getInstance()->isThisTheMessageThread());
    loadNotices_.clear();
    apvts.replaceState (tree);
    // The styles the project built from a grid come first: the song's style and its parts name them.
    restoreWorkingStyles (tree.getProperty ("dp_workstyles", "").toString());
    // Restore the chosen style/drummer if present (empty = keep the default).
    const juce::String style = tree.getProperty ("dp_style", loadedStyle).toString();
    const juce::String persona = tree.getProperty ("dp_persona", drums().loadedPersona).toString();
    // A style or drummer this machine lacks: the current one keeps playing, the
    // project keeps the missing id, and the editor says so.
    missingStyle_ = {};
    drums().missingPersona_ = {};
    drums().missingBridge_ = {};
    if (style.isNotEmpty() && style != loadedStyle) setStyle (style);
    if (style.isNotEmpty() && style != loadedStyle)
    {
        missingStyle_ = style;
        loadNotices_.add (NEEDS_TRANS ("The style saved in this project was not found. Another style plays until "
                                       "you bring its file back or choose one."));
    }
    if (persona.isNotEmpty() && persona != drums().loadedPersona) setPersona (persona);
    if (persona.isNotEmpty() && persona != drums().loadedPersona)
    {
        drums().missingPersona_ = persona;
        loadNotices_.add (NEEDS_TRANS ("The drummer saved in this project was not found. Another drummer plays "
                                       "until you bring its file back or choose one."));
    }
    setSongMood (tree.getProperty ("dp_mood", "").toString()); // a project saved without one: Normal
    // The percussion style the project chose (none: the percussionist's starred one plays).
    // A missing one stays chosen, so saving keeps its id; the starred one plays meanwhile.
    const juce::String percussionStyle = tree.getProperty ("dp_percussionStyle", "").toString();
    setPercussionStyle (percussionStyle);
    if (percussionStyle.isNotEmpty() && assetXml (percussionStyle, "percussion").empty())
        loadNotices_.add (NEEDS_TRANS ("The percussion style saved in this project was not found. The "
                                       "percussionist's own style plays until you bring its file back or choose one."));
    const juce::String kit = tree.getProperty ("dp_kit", drums().loadedKit).toString();
    const juce::String bridge = tree.getProperty ("dp_bridge", drums().loadedBridge).toString();
    bool kitFellBack = false;
    if (kit.isNotEmpty() && assetXml (kit, "kits").empty())
    {
        // The project's kit is gone (a deleted user kit, or a project from another
        // computer): the default kit, and the editor says so.
        loadNotices_.add (NEEDS_TRANS ("The kit saved in this project was not found. The Standard kit is used."));
        loadDefaultKit();
        kitFellBack = true;
    }
    else if (kit.isNotEmpty() && kit != drums().loadedKit)
        setKit (kit);
    else
        revertKit(); // the same kit again: the saved retouches replace the current ones
    // The retouches belong to the saved kit: never to the Standard kit standing in for it.
    if (const auto edited = tree.getProperty ("dp_kitedit", "").toString(); edited.isNotEmpty() && ! kitFellBack)
        if (auto parsed = dp::loadKitXml (edited.toStdString()); std::holds_alternative<dp::KitDef> (parsed))
        {
            auto eff = std::get<dp::KitDef> (parsed);
            eff.id = drums().baseKit_.id; // the retouches belong to the loaded kit
            eff.displayName = drums().baseKit_.displayName;
            eff.kind = drums().baseKit_.kind;
            dp::sanitizeKit (eff);
            publishKit (eff);
        }
    if (bridge.isNotEmpty() && bridge != drums().loadedBridge) setBridge (bridge);
    if (bridge.isNotEmpty() && bridge != drums().loadedBridge)
    {
        drums().missingBridge_ = bridge;
        loadNotices_.add (NEEDS_TRANS ("The MIDI map saved in this project was not found. The current one is used "
                                       "until you bring its file back or choose one."));
    }
    drums().channel_.store ((std::uint8_t) juce::jlimit (0, 16, (int) tree.getProperty ("dp_channel", 0)));
    applyPercussionState (tree);
    // The project's own preferences (theme, language, note names), else the global ones.
    projectPrefs_ = dp::loadPrefsXml (tree.getProperty ("dp_prefs", "").toString().toStdString());
    applyPrefsLook();
    if (onPrefsRestored) onPrefsRestored();
    accents_.store (juce::jlimit (0.0f, 2.0f, (float) (double) tree.getProperty ("dp_accents", 1.0)));
    drums().padMix_.publish (std::make_shared<const dp::synth::PadMixState> (
        dp::synth::parsePadMix (tree.getProperty ("dp_padmix", "").toString().toStdString())));
    master_.publish (std::make_shared<const dp::synth::MasterSettings> (
        dp::synth::parseMasterSettings (tree.getProperty ("dp_master", "").toString().toStdString())));
    // How the project's new parts link; an edit of another project cannot be undone here.
    newPartLink_ = (NewPartLink) juce::jlimit (0, 2, (int) tree.getProperty ("dp_newPartLink", 0));
    undoHistory_.clear();
    songFingerprint_ = 0; // the project as loaded is not a change: the next look starts from it
    // Restore the edited arrangement via the pure parser.
    const juce::String structStr = tree.getProperty ("dp_structure", "").toString();
    if (structStr.isNotEmpty())
    {
        auto parsed = dp::parseStructure (structStr.toStdString());
        if (! parsed.empty())
        {
            structure_ = std::move (parsed);
            restructure (true);
            publishTriggers();
            if (onStructureRestored) onStructureRestored();
        }
    }
    // The user's notes; Undo starts afresh with the project.
    drums().barEdits_ = dp::parseBarEdits (tree.getProperty ("dp_notes", "").toString().toStdString());
    layer (LayerId::Percussion).barEdits_ =
        dp::parseBarEdits (tree.getProperty ("dp_percNotes", "").toString().toStdString());
    barUndo_.clear();
    barRedo_.clear();
    for (const auto id : { LayerId::Drums, LayerId::Percussion }) publishBarNotes (id);
    // Restore the saved editor size (0 = keep default). Applied by createEditor.
    editorW_ = (int) tree.getProperty ("dp_w", 0);
    editorH_ = (int) tree.getProperty ("dp_h", 0);
    if (onSizeRestored && editorW_ > 0 && editorH_ > 0) onSizeRestored();
    mixerView_ = tree.getProperty ("dp_view", "pads").toString() == "mixer";
    showPercussion_ = (bool) tree.getProperty ("dp_showPercussion", false);
    drumsOpen_ = ! (bool) tree.getProperty ("dp_drumsFolded", false);
    percOpen_ = (bool) tree.getProperty ("dp_percOpen", false);
    {
        const auto folded = juce::StringArray::fromTokens (tree.getProperty ("dp_folded", "").toString(), ",", "");
        for (std::size_t i = 0; i < sectionsOpen_.size(); ++i) sectionsOpen_[i] = ! folded.contains (kSectionKeys[i]);
    }
    if (onViewRestored) onViewRestored();
    keepSavedState (currentState()); // a save from another thread finds the project just loaded
}

void DrumPersonaProcessor::applyPercussionState (const juce::ValueTree& tree)
{
    auto& P = layer (LayerId::Percussion);
    // A project saved without percussion opens without it.
    const juce::String persona = tree.getProperty ("dp_perc_persona", "").toString();
    P.loadedKit = {}; // its kit comes from the project (or the player's suggestion)
    setLayerPersona (LayerId::Percussion, {});
    if (persona.isNotEmpty()) setLayerPersona (LayerId::Percussion, persona);
    if (persona.isNotEmpty() && ! hasLayer (LayerId::Percussion))
    {
        P.missingPersona_ = persona;
        loadNotices_.add (NEEDS_TRANS ("The percussionist saved in this project was not found. The percussion "
                                       "stays silent until you bring its file back or choose one."));
    }
    if (hasLayer (LayerId::Percussion))
    {
        const juce::String kit = tree.getProperty ("dp_perc_kit", "").toString();
        bool kitFellBack = false;
        if (kit.isNotEmpty() && assetXml (kit, "kits").empty())
        {
            loadNotices_.add (NEEDS_TRANS ("The percussion kit saved in this project was not found. The Standard "
                                           "kit is used."));
            loadDefaultKit (P);
            kitFellBack = true;
        }
        else if (kit.isNotEmpty())
            setLayerKit (LayerId::Percussion, kit);
        if (const auto edited = tree.getProperty ("dp_perc_kitedit", "").toString();
            edited.isNotEmpty() && ! kitFellBack)
            if (auto parsed = dp::loadKitXml (edited.toStdString()); std::holds_alternative<dp::KitDef> (parsed))
            {
                auto eff = std::get<dp::KitDef> (parsed);
                eff.id = P.baseKit_.id; // the retouches belong to the loaded kit
                eff.displayName = P.baseKit_.displayName;
                eff.kind = P.baseKit_.kind;
                dp::sanitizeKit (eff);
                publishKit (P, eff);
            }
        const juce::String bridge = tree.getProperty ("dp_perc_bridge", P.loadedBridge).toString();
        if (auto r = dp::loadBridgeXml (assetXml (bridge, "bridges")); auto* b = std::get_if<dp::BridgeDef> (&r))
        {
            P.bridge_.publish (std::make_shared<const dp::BridgeDef> (*b));
            P.loadedBridge = b->id;
        }
        P.songMood_ = tree.getProperty ("dp_perc_mood", "").toString();
        P.worker_->setSongMood (P.songMood_.toStdString());
        setLayerPercussionStyle (LayerId::Percussion, tree.getProperty ("dp_perc_style", "").toString());
        P.padMix_.publish (std::make_shared<const dp::synth::PadMixState> (
            dp::synth::parsePadMix (tree.getProperty ("dp_perc_padmix", "").toString().toStdString())));
    }
    setLayerChannel (LayerId::Percussion, (int) tree.getProperty ("dp_perc_channel", 11));
    P.accents_.store (juce::jlimit (0.0f, 2.0f, (float) (double) tree.getProperty ("dp_perc_accents", 1.0)));
    powerLinked_.store ((bool) tree.getProperty ("dp_percLink", true), std::memory_order_relaxed);
    for (const auto id : { LayerId::Drums, LayerId::Percussion }) // each layer's output layout
    {
        const juce::String k = id == LayerId::Drums ? "d" : "p";
        auto& L = layer (id);
        setFirstOutput (id, (int) tree.getProperty ("dp_firstOut_" + k, id == LayerId::Drums ? 1 : 9));
        const juce::String named = tree.getProperty ("dp_layout_" + k, "").toString();
        setLayerLayout (id, named);
        if (named != L.loadedLayout) // not on this machine: every pad on output 1, its id kept
        {
            L.missingLayout_ = named;
            continue;
        }
        const auto edit = tree.getProperty ("dp_layoutedit_" + k, "").toString();
        if (edit.isEmpty()) continue;
        if (auto parsed = dp::loadOutputLayoutXml (edit.toStdString());
            auto* l = std::get_if<dp::OutputLayoutDef> (&parsed))
            editLayout (id, [&] (dp::OutputLayoutDef& out) {
                const auto base = out; // the retouches belong to the loaded layout
                out = std::move (*l);
                out.id = base.id;
                out.displayName = base.displayName;
            });
    }
    setMixAllToOne ((bool) tree.getProperty ("dp_mixAll", true));
    setPercussionPowerOffset ((float) (double) tree.getProperty ("dp_percOffset", 0.0));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DrumPersonaProcessor(); }

// --- Structure editing -----------------------------------------------------
juce::StringArray DrumPersonaProcessor::personaElementNames() const
{
    juce::StringArray out;
    auto pieceName = [] (dp::Piece p) {
        return juce::String (std::string (dp::toString (p)));
    };
    for (const auto& el : drums().persona_.personality)
    {
        const juce::String en = el.enabled ? "" : "  (off)";
        if (auto* f = std::get_if<dp::FeelElement> (&el.element))
            out.add ("Feel  -  timing " + juce::String (f->timingStdMs, 1) + " ms, power vary "
                     + dp::ui::hundreds (f->powerVary) + en);
        else if (auto* ph = std::get_if<dp::LeadHandElement> (&el.element))
            out.add ("Lead hand  ->  " + pieceName (ph->routeTo) + "  above " + dp::ui::hundreds (ph->threshold) + en);
        else if (std::get_if<dp::ReductionElement> (&el.element))
            out.add ("Reduction" + en);
        else if (auto* sg = std::get_if<dp::GhostLayerElement> (&el.element))
            out.add ("Snare ghost notes  -  density " + dp::ui::hundreds (sg->density) + en);
        else if (std::get_if<dp::AutoCrossStickElement> (&el.element))
            out.add ("Auto Cross-Stick" + en);
        else if (auto* ar = std::get_if<dp::AutoRimshotElement> (&el.element))
            out.add ("Auto Rimshot  ->  " + pieceName (ar->routeTo) + en);
        else if (auto* rd = std::get_if<dp::RedirectionElement> (&el.element))
            out.add ("Redirection  " + pieceName (rd->from) + " -> " + pieceName (rd->to) + en);
        else if (std::get_if<dp::TomPatternElement> (&el.element))
            out.add ("Tom pattern" + en);
        else if (auto* b = std::get_if<dp::BiasElement> (&el.element))
            out.add ("Zone  " + pieceName (b->piece) + en); // user label for BiasElement
        else if (auto* ru = std::get_if<dp::RudimentElement> (&el.element))
            out.add ("Rudiment  -  " + juce::String ((int) ru->preferred.size()) + " preferred" + en);
    }
    if (out.isEmpty()) out.add ("(this drummer has no persona elements)");
    return out;
}

// --- Embedded library discovery -------------------------------------------
// The asset index (ProcessorInternal.h, assetList) parses the embedded library
// once and re-reads the user folder only when it changes.

juce::StringArray DrumPersonaProcessor::styleIds()
{ return sortedByLabel (assetIds ("styles"), &DrumPersonaProcessor::styleLabel); }

juce::StringArray DrumPersonaProcessor::personaIds()
{ return sortedByLabel (assetIds ("personas"), &DrumPersonaProcessor::personaLabel); }

std::optional<dp::PersonaDef> DrumPersonaProcessor::loadPersonaDef (const juce::String& id)
{
    const auto r = personaAsset (id);
    if (const auto* p = std::get_if<dp::PersonaDef> (r.get())) return *p;
    return std::nullopt;
}

bool DrumPersonaProcessor::saveUserPersona (const dp::PersonaDef& p)
{
    const std::string file = p.id + ".xml";
    if (! dp::isSafeRelative (file)) return false; // id must be a safe stem
    const std::string xml = dp::personaToXml (p);
    if (! dp::withinSizeLimit (xml.size())) return false;
    auto dir = userAssetDir ("personas");
    dir.createDirectory();
    // Overwrite the file already carrying this id (whatever its name), else <id>.xml.
    auto target = userFileForId (p.id, "personas");
    if (target == juce::File()) target = dir.getChildFile (file);
    return writeUserFile (target, xml);
}

juce::StringArray DrumPersonaProcessor::customPersonaIds()
{
    // A Custom drummer is one with a user file on disk (user create/import),
    // listed by its internal id, not its file name.
    juce::StringArray out;
    auto dir = userAssetDir ("personas");
    if (dir.isDirectory())
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.xml"))
        {
            if (auto id = assetIdAs (readUserFile (f), "personas"); id.isNotEmpty()) out.addIfNotAlreadyThere (id);
        }
    return sortedByLabel (out, &DrumPersonaProcessor::personaLabel);
}

bool DrumPersonaProcessor::trashUserPersona (const juce::String& id)
{
    auto f = userFileForId (id, "personas");
    if (! f.existsAsFile()) return false; // never touch shipped (embedded) assets
    return dp::trash (dataRoot().getFullPathName().toStdString(), f.getFullPathName().toStdString()).has_value();
}

namespace
{
/** What a drummer's label and suggested kit read from the library, kept until the library changes. */
struct PersonaDerived
{
    std::vector<DrumPersonaProcessor::KitSuggestion> suggestions;
    juce::String suggestedKit; // the first installed suggestion, else the kit its file recommends, else empty
    juce::String menuDesc;     // the words after its name in the picker
    bool known{ false };       // its file was read
};

/**
 * A drummer's suggestions, suggested kit and menu words. Reading them parses the drummer's file and every
 * percussion style, and the pickers ask for each drummer many times (the editor opens with seven pickers), so
 * the answers are kept for as long as the lists of drummers, percussion styles, kits and styles, and the
 * saved catalogue, stay as they are (assetList hands out the same list while its folder is unchanged).
 * The mutex makes it safe to ask from any thread; the suggestions' own context is for the message thread.
 * @param id the drummer's id.
 * @return what the files say (empty and not known for an id that is no drummer).
 */
PersonaDerived personaDerived (const juce::String& id)
{
    static std::mutex mutex;
    static std::map<juce::String, PersonaDerived> cache;
    static AssetList personas, percussion, kits, styles;
    static std::int64_t catalogTime = -1;
    auto nowPersonas = assetList ("personas");
    auto nowPercussion = assetList ("percussion");
    auto nowKits = assetList ("kits");
    auto nowStyles = assetList ("styles");
    const auto nowCatalog = DrumPersonaProcessor::savedCatalogFile().getLastModificationTime().toMilliseconds();
    const std::lock_guard<std::mutex> lock (mutex);
    if (nowPersonas != personas || nowPercussion != percussion || nowKits != kits || nowStyles != styles
        || nowCatalog != catalogTime)
    {
        cache.clear();
        personas = std::move (nowPersonas);
        percussion = std::move (nowPercussion);
        kits = std::move (nowKits);
        styles = std::move (nowStyles);
        catalogTime = nowCatalog;
    }
    if (const auto it = cache.find (id); it != cache.end()) return it->second;

    PersonaDerived d;
    d.suggestions = DrumPersonaProcessor::computeKitSuggestions (id);
    std::optional<std::string> recommended;
    const auto r = personaAsset (id);
    if (const auto* p = std::get_if<dp::PersonaDef> (r.get()))
    {
        d.known = true;
        d.menuDesc = juce::String (p->menuDesc);
        recommended = p->recommendedKit;
    }
    for (const auto& s : d.suggestions)
        if (s.installed)
        {
            d.suggestedKit = s.id;
            break;
        }
    if (d.suggestedKit.isEmpty() && recommended) d.suggestedKit = juce::String (*recommended);
    return cache.emplace (id, std::move (d)).first->second;
}
} // namespace

juce::String DrumPersonaProcessor::suggestedKitOf (const juce::String& id) { return personaDerived (id).suggestedKit; }

juce::File DrumPersonaProcessor::savedCatalogFile()
{ return userAssetDir ("catalog").getChildFile ("drumpersona-kits-index.xml"); }

dp::Catalog DrumPersonaProcessor::knownCatalog()
{
    dp::Catalog out;
    const auto embedded = dp::readCatalog (
        std::string (BinaryData::drumpersonakitsindex_xml, (std::size_t) BinaryData::drumpersonakitsindex_xmlSize));
    jassert (embedded.catalog.has_value()); // the tests hold the embedded index to the rules
    if (embedded.catalog) out = *embedded.catalog;
    if (const auto saved = savedCatalogFile(); saved.existsAsFile())
        if (const auto r = dp::readCatalog (readUserFile (saved)); r.catalog) out = dp::mergeCatalogs (out, *r.catalog);
    return out;
}

namespace
{
/** What every drummer's suggestion reads: the kits to weigh and the families of each drummer's styles. */
struct SuggestContext
{
    std::vector<dp::KitCandidate> kits;
    std::map<std::string, juce::String> names; // kit (or catalogue kit) id -> shown name
    std::map<std::string, std::vector<std::string>> familiesOf; // drummer id -> its styles' families
};

SuggestContext buildSuggestContext();

/**
 * The context, read again only when the kits, the styles or the saved catalogue change (the
 * drummer picker asks it once per drummer). Message thread.
 */
const SuggestContext& suggestContext()
{
    static SuggestContext cached;
    static AssetList cachedKits, cachedStyles; // assetList keeps the same list while its folder is unchanged
    static std::int64_t cachedCatalogTime = -1;
    auto kits = assetList ("kits");
    auto styles = assetList ("styles");
    const auto catalogTime = DrumPersonaProcessor::savedCatalogFile().getLastModificationTime().toMilliseconds();
    if (kits != cachedKits || styles != cachedStyles || catalogTime != cachedCatalogTime)
    {
        cached = buildSuggestContext();
        cachedKits = std::move (kits);
        cachedStyles = std::move (styles);
        cachedCatalogTime = catalogTime;
    }
    return cached;
}
} // namespace

std::vector<DrumPersonaProcessor::KitSuggestion> DrumPersonaProcessor::kitSuggestionsFor (const juce::String& personaId)
{ return personaDerived (personaId).suggestions; }

namespace
{
std::atomic<int> suggestionReads{ 0 };
}

int DrumPersonaProcessor::kitSuggestionReads() noexcept { return suggestionReads.load (std::memory_order_relaxed); }

std::vector<DrumPersonaProcessor::KitSuggestion>
DrumPersonaProcessor::computeKitSuggestions (const juce::String& personaId)
{
    suggestionReads.fetch_add (1, std::memory_order_relaxed);
    const auto pr = personaAsset (personaId);
    const auto* persona = std::get_if<dp::PersonaDef> (pr.get());
    if (persona == nullptr) return {};
    const auto& context = suggestContext();

    // What the drummer asks.
    dp::DrummerNeeds needs;
    needs.percussionist = persona->percussionist;
    needs.instruments = persona->instruments;
    if (persona->percussionist)
    {
        std::map<dp::Piece, float> weight; // how often it plays each piece: its lanes' weights
        const auto add = [&weight] (const std::vector<dp::Lane>& lanes) {
            for (const auto& l : lanes)
            {
                float w = 0.0f;
                for (const float v : l.weights) w += v;
                weight[l.piece] += std::max (w, 1.0f); // a lane that follows the style weighs one
            }
        };
        // The rhythms it is written for: the percussion styles that star it.
        for (const auto& e : *assetList ("percussion"))
            if (const auto r = percussionAsset (e.id); const auto* s = std::get_if<dp::PercussionStyleDef> (r.get()))
                if (std::find (s->suggestedPersonas.begin(), s->suggestedPersonas.end(), persona->id)
                    != s->suggestedPersonas.end())
                {
                    add (s->part.lanes);
                    for (const auto& m : s->part.meters) add (m.lanes);
                }
        needs.weights.assign (weight.begin(), weight.end());
    }
    else if (const auto it = context.familiesOf.find (personaId.toStdString()); it != context.familiesOf.end())
        needs.families = it->second;

    std::vector<KitSuggestion> out;
    for (const auto& s : dp::suggestKits (needs, context.kits))
        out.push_back ({ juce::String (s.id), s.installed, context.names.at (s.id) });
    return out;
}

namespace
{
SuggestContext buildSuggestContext()
{
    SuggestContext context;
    // Each drummer's families: the family of each style that suggests it, so the one it plays most weighs most.
    for (const auto& styleId : DrumPersonaProcessor::styleIds())
        if (const auto sr = styleAsset (styleId); const auto* s = std::get_if<dp::StyleDef> (sr.get()))
            if (! s->family.empty())
                for (const auto& p : s->suggestedPersonas) context.familiesOf[p].push_back (s->family); // once a style

    // The kits: the sound kits installed, then the catalogue's not installed.
    const auto catalog = DrumPersonaProcessor::knownCatalog();
    const auto catalogKit = [&catalog] (const std::string& catalogId) -> const dp::CatalogKit* {
        for (const auto& k : catalog.kits)
            if (k.id == catalogId) return &k;
        return nullptr;
    };
    auto& candidates = context.kits;
    auto& names = context.names;
    for (const auto& id : DrumPersonaProcessor::kitIds())
    {
        const auto kr = kitAsset (id);
        const auto* k = std::get_if<dp::KitDef> (kr.get());
        if (k == nullptr || ! k->hasSound()) continue;
        dp::KitCandidate c;
        c.id = id.toStdString();
        c.installed = true;
        c.percussionOnly = k->kind == dp::KitKind::PercussionOnly;
        for (const auto& pad : k->pieces)
            if (! pad.voicePatch.empty())
            {
                c.pieces.push_back (pad.piece);
                if (! pad.label.empty()) c.labels.emplace_back (pad.piece, pad.label);
            }
        if (const auto* ck = catalogKit (k->origin.catalogId)) c.families = ck->families;
        c.source = k->origin.catalogId.empty() ? k->origin.file : k->origin.catalogId;
        names[c.id] = DrumPersonaProcessor::kitName (id);
        candidates.push_back (std::move (c));
    }
    const auto installed = DrumPersonaProcessor::installedCatalogKits();
    for (const auto& k : catalog.kits)
    {
        if (k.withdrawn || dp::installStateOf (k, installed) != dp::KitInstallState::NotInstalled) continue;
        dp::KitCandidate c;
        c.id = k.id;
        c.percussionOnly = k.percussion;
        c.pieces = k.pieces;
        c.labels = k.labels;
        c.families = k.families;
        c.source = k.id;
        names[c.id] = juce::String::fromUTF8 (k.name.c_str());
        candidates.push_back (std::move (c));
    }
    return context;
}
} // namespace

juce::StringArray DrumPersonaProcessor::suggestedPersonasOf (const juce::String& id)
{
    juce::StringArray out;
    auto r = dp::loadStyleXml (assetXml (id, "styles"));
    if (auto* s = std::get_if<dp::StyleDef> (&r))
        for (const auto& p : s->suggestedPersonas) out.add (juce::String (p));
    return out;
}

juce::String DrumPersonaProcessor::personaLabel (const juce::String& id)
{
    const auto derived = personaDerived (id);
    if (derived.known)
    {
        auto label = personaName (id);
        if (derived.menuDesc.isNotEmpty()) label << juce::String::fromUTF8 (" \xE2\x80\x94 ") << derived.menuDesc;
        // The kit it suggests, with the star the kit picker gives it.
        if (derived.suggestedKit.isNotEmpty())
            label << juce::String::fromUTF8 (" \xC2\xB7 \xE2\x98\x85 ") << kitName (derived.suggestedKit);
        return label;
    }
    return id;
}

juce::String DrumPersonaProcessor::kitName (const juce::String& id)
{
    const auto r = kitAsset (id);
    if (const auto* k = std::get_if<dp::KitDef> (r.get()); k != nullptr && ! k->displayName.empty())
        return juce::String (k->displayName);
    return id;
}

juce::String DrumPersonaProcessor::personaName (const juce::String& id)
{
    const auto names = personalNames();
    if (const auto it = names->names.find (id.toStdString()); it != names->names.end())
        return juce::String::fromUTF8 (it->second.c_str());
    const auto p = loadPersonaDef (id);
    return p && ! p->displayName.empty() ? juce::String::fromUTF8 (p->displayName.c_str()) : id;
}

juce::String DrumPersonaProcessor::originalPersonaName (const juce::String& id)
{
    if (personalNames()->names.count (id.toStdString()) == 0) return {};
    const auto p = loadPersonaDef (id);
    return p ? juce::String::fromUTF8 (p->displayName.c_str()) : juce::String{};
}

DrumPersonaProcessor::RenameResult DrumPersonaProcessor::renamePersona (const juce::String& id,
                                                                        const juce::String& wanted)
{
    auto def = loadPersonaDef (id);
    if (! def) return RenameResult::Failed;
    const auto own = juce::String::fromUTF8 (def->displayName.c_str());
    const auto name = wanted.trim().substring (0, 60);
    const bool custom = userFileForId (id, "personas").existsAsFile();
    if (custom && name.isEmpty()) return RenameResult::Failed; // its file is its only name
    const auto shown = name.isEmpty() ? own : name;
    for (const auto& other : personaIds())
        if (other != id && personaName (other).equalsIgnoreCase (shown)) return RenameResult::Taken;

    auto names = personalNames()->names;
    const bool hadName = names.erase (id.toStdString()) > 0;
    if (custom)
    {
        def->displayName = name.toStdString();
        if (! saveUserPersona (*def)) return RenameResult::Failed;
        if (! hadName) return RenameResult::Renamed;
    }
    else if (shown != own)
        names[id.toStdString()] = name.toStdString();

    // A names.xml this process cannot read is set aside, never overwritten.
    const auto file = namesFile();
    if (personalNames()->unreadable
        && ! dp::trash (dataRoot().getFullPathName().toStdString(), file.getFullPathName().toStdString()))
        return RenameResult::Failed;
    file.getParentDirectory().createDirectory();
    const bool written = writeUserFile (file, dp::namesToXml (names));
    personalNames (true);
    if (! written) return RenameResult::Failed;
    return custom || shown != own ? RenameResult::Renamed : RenameResult::Restored;
}

juce::String DrumPersonaProcessor::styleLabel (const juce::String& id)
{
    const auto r = styleAsset (id);
    if (const auto* s = std::get_if<dp::StyleDef> (r.get()))
    {
        juce::String name = s->displayName.empty() ? id : juce::String (s->displayName);
        return s->family.empty() ? name : name + juce::String::fromUTF8 (" \xE2\x80\x94 ") + juce::String (s->family);
    }
    return id;
}

juce::String DrumPersonaProcessor::kitLabel (const juce::String& id)
{
    const auto r = kitAsset (id);
    if (const auto* k = std::get_if<dp::KitDef> (r.get()))
    {
        juce::String name = k->displayName.empty() ? id : juce::String (k->displayName);
        const char* kind = k->kind == dp::KitKind::DrumOnly ? "Drums only"
            : k->kind == dp::KitKind::PercussionOnly        ? "Percussion only"
                                                            : "Drums + percussion";
        return name + juce::String::fromUTF8 (" \xE2\x80\x94 ") + kind + ", " + juce::String ((int) k->pieces.size())
            + " pads" + (k->hasSound() ? juce::String() : ", " + TRANS ("MIDI only"));
    }
    return id;
}

juce::String DrumPersonaProcessor::bridgeLabel (const juce::String& id)
{
    const auto r = bridgeAsset (id);
    if (const auto* b = std::get_if<dp::BridgeDef> (r.get()))
        return b->displayName.empty() ? id : juce::String (b->displayName);
    return id;
}

std::vector<std::pair<juce::String, juce::StringArray>> DrumPersonaProcessor::styleGroups()
{
    const AssetScanScope scope; // the folders are listed once for the whole grouping
    // Group every style id by its `family`, families sorted; styleIds() is
    // already in label order, which each group keeps.
    std::map<juce::String, juce::StringArray> byFamily;
    for (const auto& id : styleIds())
    {
        const auto r = styleAsset (id);
        juce::String fam = "Other";
        if (const auto* s = std::get_if<dp::StyleDef> (r.get()); s && ! s->family.empty())
            fam = juce::String (s->family);
        byFamily[fam].add (id);
    }
    std::vector<std::pair<juce::String, juce::StringArray>> out;
    out.reserve (byFamily.size());
    for (auto& [fam, ids] : byFamily) out.push_back ({ fam, ids });
    return out;
}

std::vector<std::pair<juce::String, juce::StringArray>> DrumPersonaProcessor::personaGroups()
{
    const AssetScanScope scope; // the folders are listed once for the whole grouping
    // Group drummers by category: Inspired (a playing school) vs Generic vs Custom, and the
    // percussionists apart (whatever their category): they play beside a drummer, not instead.
    // (No "by style" grouping -- a drummer has no single genre; our data has only `category`.)
    std::map<dp::Category, juce::StringArray> byCat;
    juce::StringArray percussionists;
    for (const auto& id : personaIds())
    {
        auto r = dp::loadPersonaXml (assetXml (id, "personas"));
        dp::Category cat = dp::Category::Generic;
        if (auto* p = std::get_if<dp::PersonaDef> (&r))
        {
            if (p->percussionist)
            {
                percussionists.add (id);
                continue;
            }
            cat = p->category;
        }
        byCat[cat].add (id);
    }
    // Menu order: Inspired, Generic, Percussionists, Custom.
    const std::pair<dp::Category, const char*> order[] = { { dp::Category::Inspired, "Inspired by real players" },
                                                           { dp::Category::Generic, "Generic" },
                                                           { dp::Category::Custom, "Custom drummers" } };
    std::vector<std::pair<juce::String, juce::StringArray>> out;
    for (const auto& [cat, title] : order)
    {
        if (cat == dp::Category::Custom && ! percussionists.isEmpty())
            out.push_back ({ juce::String (NEEDS_TRANS ("Percussionists")), percussionists });
        if (auto it = byCat.find (cat); it != byCat.end())
            out.push_back ({ juce::String (title), it->second }); // label order from personaIds()
    }
    return out;
}

std::vector<std::pair<juce::String, juce::StringArray>> DrumPersonaProcessor::kitGroups()
{
    // Sound kits by genre, then the user's kits, then the MIDI-only kits
    // (dp::groupKits); each group keeps the label order of kitIds().
    const auto ids = kitIds();
    std::vector<dp::KitDef> kits (static_cast<std::size_t> (ids.size()));
    std::vector<dp::KitEntry> entries;
    for (int i = 0; i < ids.size(); ++i)
    {
        auto r = dp::loadKitXml (assetXml (ids[i], "kits"));
        if (auto* k = std::get_if<dp::KitDef> (&r)) kits[static_cast<std::size_t> (i)] = std::move (*k);
        entries.push_back ({ ids[i].toStdString(), &kits[static_cast<std::size_t> (i)],
                             userFileForId (ids[i], "kits").existsAsFile() });
    }
    std::vector<std::pair<juce::String, juce::StringArray>> out;
    for (const auto& g : dp::groupKits (entries))
    {
        juce::StringArray members;
        for (const auto& id : g.ids) members.add (juce::String (id));
        out.push_back ({ juce::String (g.title), members });
    }
    return out;
}

void DrumPersonaProcessor::setStyle (const juce::String& id)
{
    auto r = dp::loadStyleXml (assetXml (id, "styles"));
    if (auto* s = std::get_if<dp::StyleDef> (&r))
    {
        style_ = *s;
        loadedStyle = s->id;
        missingStyle_ = {}; // a style chosen: the project's missing one is let go
        publishStyleGrid();
        for (auto& L : layers_) // the percussion plays on the same style's grid
            if (L.worker_) L.worker_->reconfigure (style_, L.persona_);
    }
}

void DrumPersonaProcessor::setPersona (const juce::String& id) { setLayerPersona (LayerId::Drums, id); }

void DrumPersonaProcessor::setLayerPersona (LayerId id, const juce::String& personaId)
{
    auto& L = layer (id);
    const bool perc = id == LayerId::Percussion;
    if (perc && personaId.isEmpty()) // the percussion taken out: it plays the Soundless persona
    {
        auto none = dp::loadPersonaXml (assetXml (kSoundlessId, "personas"));
        if (auto* p = std::get_if<dp::PersonaDef> (&none)) L.persona_ = *p;
        L.loadedPersona = {};
        L.missingPersona_ = {};
        if (L.worker_) L.worker_->reconfigure (style_, L.persona_);
        publishPercussionStyle (L);
        return;
    }
    auto r = dp::loadPersonaXml (assetXml (personaId, "personas"));
    auto* p = std::get_if<dp::PersonaDef> (&r);
    if (p == nullptr) return;
    const bool first = perc && L.loadedPersona.isEmpty();
    L.persona_ = *p;
    L.loadedPersona = p->id;
    L.missingPersona_ = {}; // a player chosen: the project's missing one is let go
    if (L.worker_) L.worker_->reconfigure (style_, L.persona_);
    if (! perc && layer (LayerId::Percussion).worker_) // the percussion ends as this drummer does
        layer (LayerId::Percussion).worker_->reconfigureStructure (percussionStructure());
    publishPercussionStyle (L); // a percussionist plays the chosen style, else the one that stars it
    if (first && L.loadedKit.isEmpty()) // the percussion's first player brings the kit it suggests
    {
        const auto kit = suggestedKitOf (personaId);
        if (kit.isNotEmpty() && ! assetXml (kit, "kits").empty())
            setLayerKit (id, kit);
        else
            setLayerKit (id, kPercussionKitId); // the shipped percussion kit
        if (L.loadedKit.isEmpty()) loadDefaultKit (L);
    }
}

void DrumPersonaProcessor::setLayerKit (LayerId id, const juce::String& kitId)
{
    auto r = dp::loadKitXml (assetXml (kitId, "kits"));
    if (auto* k = std::get_if<dp::KitDef> (&r))
    {
        auto& L = layer (id);
        L.baseKit_ = *k;
        L.loadedKit = k->id;
        publishKit (L, *k); // a new kit starts without retouches
    }
}

juce::StringArray DrumPersonaProcessor::kitIds()
{ return sortedByLabel (assetIds ("kits"), &DrumPersonaProcessor::kitLabel); }

juce::StringArray DrumPersonaProcessor::bridgeIds()
{ return sortedByLabel (assetIds ("bridges"), &DrumPersonaProcessor::bridgeLabel); }

void DrumPersonaProcessor::setKit (const juce::String& id) { setLayerKit (editedLayer_, id); }

void DrumPersonaProcessor::setBridge (const juce::String& id)
{
    auto r = dp::loadBridgeXml (assetXml (id, "bridges"));
    if (auto* b = std::get_if<dp::BridgeDef> (&r))
    {
        auto& L = edited();
        L.bridge_.publish (std::make_shared<const dp::BridgeDef> (*b));
        L.loadedBridge = b->id;
        L.missingBridge_ = {}; // a MIDI map chosen: the project's missing one is let go
    }
}
