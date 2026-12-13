// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginProcessor.h"
#include "ProcessorInternal.h"

#include "dp_compose/import.hpp"
#include "dp_compose/persona_from_midi.hpp"
#include "dp_compose/fill.hpp"
#include "dp_model/drummer_edit.hpp"
#include "dp_engine/smf.hpp"
#include "dp_rt/export_timeline.hpp"
#include "dp_model/io.hpp"
#include "dp_model/robust.hpp"
#if DP_HAS_BUILD_STAMP_HEADER
#include "dp_build_stamp.h" // generated every build; defines DP_BUILD_STAMP
#endif
#include <algorithm>

// Per-song and per-part MIDI import/export, split out of PluginProcessor.cpp
// for file size. Same class, same behaviour.
using namespace dp::plug;

std::optional<DrumPersonaProcessor::PlaybackContext> DrumPersonaProcessor::playbackContext (double fallbackBpm) const
{
    if (! ready_ || ! drums().worker_) return std::nullopt;
    const double heardBpm = lastBpm_.load (std::memory_order_relaxed);
    const std::uint16_t sig = lastSig_.load (std::memory_order_relaxed);
    const std::uint8_t sigNum = sig != 0 ? (std::uint8_t) (sig >> 8) : style_.timeSignature.first;
    const std::uint8_t sigDen = sig != 0 ? (std::uint8_t) (sig & 0xFF) : style_.timeSignature.second;
    const auto ts = dp::TimeSignature::make (sigNum, sigDen);
    if (! ts) return std::nullopt;
    const auto tpb = ts->ticksPerBar (dp::playbackSubdivision (style_, sigNum, sigDen)); // = playback's grid
    const auto mtpb = ts->midiTicksPerBar();
    if (! tpb || ! mtpb) return std::nullopt;
    PlaybackContext c;
    c.bpm = heardBpm > 0.0 ? heardBpm : (fallbackBpm > 0.0 ? fallbackBpm : 120.0);
    c.params = hostComposeParams (sigNum, sigDen, c.bpm); // the export composes like playback, at the tempo heard
    c.ticksPerBar = *tpb;
    c.midiTicksPerBar = *mtpb;
    return c;
}

std::vector<DrumPersonaProcessor::ViewBar> DrumPersonaProcessor::barsForView (LayerId id, std::uint64_t firstBar,
                                                                              std::size_t count) const
{
    std::vector<ViewBar> out;
    const auto ctx = playbackContext (120.0);
    if (! ctx || (id == LayerId::Percussion && ! hasLayer (id))) return out;
    const auto& L = layer (id);
    if (! L.worker_) return out;
    // As renderMidi: the layer's params, each bar with the values it was played with.
    const auto params = hostComposeParams (id, ctx->params.sigNum, ctx->params.sigDen, ctx->bpm);
    out.reserve (count);
    for (std::uint64_t b = firstBar; b < firstBar + count; ++b)
    {
        ViewBar v;
        v.bar = L.worker_->composeBars (b, 1, L.playedParams (b, params))->bars.front();
        // The bar's meter: the one the host gave it (the worker composes in it), else the host's now.
        v.sigNum = ctx->params.sigNum;
        v.sigDen = ctx->params.sigDen;
        if (const auto m = timeMap_.meterOfBar ((std::int64_t) b))
        {
            v.sigNum = (std::uint8_t) m->numerator;
            v.sigDen = (std::uint8_t) m->denominator;
        }
        const auto ts = dp::TimeSignature::make (v.sigNum, v.sigDen);
        const auto tpb = ts ? ts->ticksPerBar (dp::playbackSubdivision (style_, v.sigNum, v.sigDen)) : std::nullopt;
        v.ticksPerBar = tpb ? (std::uint16_t) *tpb : ctx->ticksPerBar;
        out.push_back (std::move (v));
    }
    return out;
}

std::vector<std::uint8_t> DrumPersonaProcessor::renderMidi (std::uint32_t firstBar, std::uint32_t lastBar,
                                                            double fallbackBpm, std::size_t& notesOut,
                                                            MidiLayers which) const
{
    notesOut = 0;
    const auto ctx = playbackContext (fallbackBpm);
    if (! ctx || lastBar <= firstBar) return {};
    const auto tl = dp::exportTimeline (&timeMap_, style_, firstBar, lastBar, ctx->params.sigNum, ctx->params.sigDen,
                                        ctx->bpm, dp::kPPQ);
    // The exact playback path of each layer: its worker's own composer, its params; each bar in its own
    // meter and tempo from the map learned while playing. Each layer on its channel.
    dp::MidiStream all;
    bool any = false;
    for (const auto id : { LayerId::Drums, LayerId::Percussion })
    {
        if (which != MidiLayers::Both && (which == MidiLayers::Drums) != (id == LayerId::Drums)) continue;
        if (id == LayerId::Percussion && ! hasLayer (id)) continue;
        const auto& L = layer (id);
        const auto kit = L.kit_.load(); // non-realtime copy (UI thread)
        const auto bridge = L.bridge_.load();
        if (! kit || ! bridge || ! L.worker_) continue;
        auto map = *bridge;
        map.channel = (std::uint8_t) layerChannel (id);
        const auto params = hostComposeParams (id, ctx->params.sigNum, ctx->params.sigDen, ctx->bpm);
        // Each bar as it was played (its Power, Simplify... automation), else with the values now.
        std::vector<dp::Bar> played;
        for (std::uint32_t b = firstBar; b < lastBar; ++b)
            played.push_back (L.worker_->composeBars (b, 1, L.playedParams (b, params))->bars.front());
        dp::PieceChannels channels{}; // a pad on an output with its own MIDI channel: on it, as it plays
        for (int p = 0; p < dp::kNumPieces; ++p)
            channels[(std::size_t) p] = (std::uint8_t) padRoute (id, (dp::Piece) p).midiChannel;
        auto stream = dp::midiStream (played, tl, *kit, map, &channels);
        all.notes.insert (all.notes.end(), stream.notes.begin(), stream.notes.end());
        all.ccs.insert (all.ccs.end(), stream.ccs.begin(), stream.ccs.end());
        any = true;
    }
    if (! any) return {};
    notesOut = all.notes.size();
    return dp::writeSmfTimed (all.notes, all.ccs, (std::uint16_t) dp::kPPQ, tl.smf); // every tempo + meter change
}

juce::String DrumPersonaProcessor::exportMidiFile (const juce::File& dest, double bpm, MidiLayers which)
{
    if (! ready_) return TRANS ("No library loaded.");
    const std::uint32_t total = structure_.totalBars();
    const std::uint32_t bars = total > 0 ? total : 4; // empty structure -> 4 bars
    std::size_t notes = 0;
    // A song also exports its ending, on the downbeats after its last bar (as it plays).
    const auto bytes = renderMidi (0, total > 0 ? total + 2 : bars, bpm, notes, which); // a long ending's last bar
    if (bytes.empty()) return TRANS ("Nothing to export (no kit or MIDI map, or an unsupported time signature).");
    juce::File out = dest.hasFileExtension ("mid") ? dest : dest.withFileExtension ("mid");
    if (! out.replaceWithData (bytes.data(), bytes.size()))
        return fillIn (TRANS ("Could not write %1."), { out.getFileName() });
    return fillIn (TRANS ("Exported %1 bars to %2 (%3 notes)."),
                   { juce::String ((int) bars), out.getFileName(), juce::String ((int) notes) });
}

juce::String DrumPersonaProcessor::exportPartMidi (std::size_t partIndex, const juce::File& dest, double bpm)
{
    if (! ready_) return TRANS ("No library loaded.");
    const auto* part = structure_.at (partIndex);
    if (! part) return TRANS ("No such part.");
    const auto start = structure_.barStartOf (partIndex);
    if (! start) return TRANS ("No such part.");
    const std::uint32_t firstBar = *start;
    const std::uint32_t lastBar = firstBar + (std::uint32_t) part->bars * part->reps; // exclusive

    std::size_t notes = 0;
    const auto bytes = renderMidi (firstBar, lastBar, bpm, notes);
    if (bytes.empty()) return TRANS ("Nothing to export (no kit or MIDI map, or an unsupported time signature).");
    juce::File out = dest.hasFileExtension ("mid") ? dest : dest.withFileExtension ("mid");
    if (! out.replaceWithData (bytes.data(), bytes.size()))
        return fillIn (TRANS ("Could not write %1."), { out.getFileName() });
    return fillIn (
        TRANS ("Exported part %1 (%2 bars) to %3."),
        { juce::String ((int) partIndex + 1), juce::String ((int) (lastBar - firstBar)), out.getFileName() });
}

juce::String DrumPersonaProcessor::exportBarMidi (std::uint64_t bar, const juce::File& dest, double bpm)
{
    if (! ready_) return TRANS ("No library loaded.");
    std::size_t notes = 0;
    const auto bytes = renderMidi ((std::uint32_t) bar, (std::uint32_t) bar + 1, bpm, notes);
    if (bytes.empty()) return TRANS ("Nothing to export (no kit or MIDI map, or an unsupported time signature).");
    juce::File out = dest.hasFileExtension ("mid") ? dest : dest.withFileExtension ("mid");
    if (! out.replaceWithData (bytes.data(), bytes.size()))
        return fillIn (TRANS ("Could not write %1."), { out.getFileName() });
    return fillIn (TRANS ("Exported bar %1 to %2 (%3 notes)."),
                   { juce::String ((juce::int64) bar + 1), out.getFileName(), juce::String ((int) notes) });
}

juce::String DrumPersonaProcessor::importMidiToPart (std::size_t partIndex, const juce::File& midiFile)
{
    if (! structure_.at (partIndex)) return TRANS ("No such part.");
    // The global import folds the .mid into a user style on disk; then that
    // style -- by its id -- becomes this part's override.
    const auto r = importMidiStyle (midiFile);
    if (r.id.isEmpty()) return r.message; // an error message, relay it
    setPartStyleOverride (partIndex, r.id);
    return fillIn (TRANS ("Imported '%1' and assigned it to part %2."),
                   { styleLabel (r.id), juce::String ((int) partIndex + 1) });
}

juce::String DrumPersonaProcessor::importMidiFile (const juce::File& midiFile)
{ return importMidiStyle (midiFile).message; }

namespace
{
/**
 * The drum note-ons (velocity > 0) of a MIDI file read with juce::MidiFile, and the meter it
 * plays in most, as the dp import functions take them: channel 10 only (every channel when
 * nothing is on 10), only the bars in that meter, laid end to end from a bar line.
 * @param mf the file, already read (timed in ticks per quarter note).
 * @return the clip (4/4 when the file states no meter).
 */
dp::MidiClip drumClipOf (const juce::MidiFile& mf)
{
    dp::MidiClip clip;
    clip.ppq = (std::uint32_t) mf.getTimeFormat();
    // The drums are on channel 10 (General MIDI); a song's other channels (a bass, a piano) would
    // read as toms and congas. A file with nothing on 10 is a drum part exported on another
    // channel: then every channel is the drums.
    struct Hit
    {
        double tick;
        int channel;
        std::uint8_t note, velocity;
    };
    std::vector<Hit> hits;
    std::vector<std::tuple<double, int, int>> sigs; // (tick, numerator, denominator)
    bool onTen = false;
    double end = 0.0;
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        const auto* seq = mf.getTrack (t);
        if (seq == nullptr) continue;
        for (const auto* e : *seq)
        {
            const auto& m = e->message;
            end = std::max (end, m.getTimeStamp());
            if (m.isNoteOn() && m.getVelocity() > 0)
            {
                hits.push_back ({ m.getTimeStamp(), m.getChannel(), (std::uint8_t) m.getNoteNumber(),
                                  (std::uint8_t) m.getVelocity() });
                onTen = onTen || m.getChannel() == 10;
            }
            else if (m.isTimeSignatureMetaEvent())
            {
                int n = 4, d = 4;
                m.getTimeSignatureInfo (n, d);
                sigs.emplace_back (m.getTimeStamp(), n, d);
            }
        }
    }
    std::sort (sigs.begin(), sigs.end());
    if (sigs.empty() || std::get<0> (sigs.front()) > 0.0) sigs.insert (sigs.begin(), { 0.0, 4, 4 }); // SMF default
    // The meter the song plays in most (its spans' total length), not the first one: a 1/4
    // pickup bar must not become the whole song's meter.
    std::map<std::pair<int, int>, double> lengthOf;
    for (std::size_t i = 0; i < sigs.size(); ++i)
    {
        const double to = i + 1 < sigs.size() ? std::get<0> (sigs[i + 1]) : end;
        lengthOf[{ std::get<1> (sigs[i]), std::get<2> (sigs[i]) }] += to - std::get<0> (sigs[i]);
    }
    const auto meter = std::max_element (lengthOf.begin(), lengthOf.end(), [] (const auto& a, const auto& b) {
                           return a.second < b.second;
                       })->first;
    clip.numer = (std::uint8_t) meter.first;
    clip.denom = (std::uint8_t) meter.second;
    // Only the bars in that meter, laid end to end so each starts on a bar line of the clip.
    const double bar = (double) clip.ppq * 4.0 * meter.first / std::max (1, meter.second);
    double laid = 0.0;
    for (std::size_t i = 0; i < sigs.size(); ++i)
    {
        const double from = std::get<0> (sigs[i]), to = i + 1 < sigs.size() ? std::get<0> (sigs[i + 1]) : end + 1.0;
        if (std::make_pair (std::get<1> (sigs[i]), std::get<2> (sigs[i])) != meter) continue;
        for (const auto& h : hits)
            if (h.tick >= from && h.tick < to && (! onTen || h.channel == 10))
                clip.notes.push_back ({ (std::uint32_t) juce::roundToInt (laid + h.tick - from), h.note, h.velocity });
        laid += std::ceil ((to - from) / bar - 1e-9) * bar;
    }
    std::sort (clip.notes.begin(), clip.notes.end());
    return clip;
}
} // namespace

DrumPersonaProcessor::StyleImport DrumPersonaProcessor::importMidiStyle (const juce::File& midiFile)
{
    const auto fail = [] (juce::String why) {
        return StyleImport{ {}, std::move (why) };
    };
    if (midiFile.getSize() > (juce::int64) dp::kMaxMidiBytes)
        return fail (TRANS ("This MIDI file is too big to import (over 5 MB)."));
    juce::FileInputStream in (midiFile);
    if (! in.openedOk()) return fail (fillIn (TRANS ("Could not open %1."), { midiFile.getFileName() }));
    juce::MidiFile mf;
    if (! mf.readFrom (in)) return fail (TRANS ("Not a valid MIDI file."));
    const auto timeFormat = mf.getTimeFormat();
    if (timeFormat <= 0)
        return fail (TRANS ("This MIDI file is timed in SMPTE frames; it needs ticks per quarter note."));
    const std::uint32_t ppq = (std::uint32_t) timeFormat;

    const auto clip = drumClipOf (mf);
    const auto& notes = clip.notes;
    const std::uint8_t numer = clip.numer, denom = clip.denom;

    const juce::String stem = midiFile.getFileNameWithoutExtension()
                                  .retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")
                                  .toLowerCase();
    // Identity is a fresh private id; the stem only names the file on disk.
    const juce::String fileStem = stem.isEmpty() ? "imported" : stem;
    auto res = dp::styleFromMidi (notes, ppq, numer, denom, dp::shortUuid(),
                                  midiFile.getFileNameWithoutExtension().toStdString());
    switch (res.error)
    {
        case dp::ImportError::Empty:        return fail (TRANS ("The MIDI file has no notes."));
        case dp::ImportError::BadPpq:       return fail (TRANS ("The MIDI file has an unusable resolution."));
        case dp::ImportError::NoPercussion: return fail (TRANS ("No General MIDI drum notes (35-81) found."));
        case dp::ImportError::None:         break;
    }

    // Write the style XML into the user styles dir (unique name, no clobber).
    auto dir = userAssetDir ("styles");
    dir.createDirectory();
    juce::File out = dir.getChildFile (fileStem + ".xml");
    for (int n = 2; out.existsAsFile(); ++n) out = dir.getChildFile (fileStem + "-" + juce::String (n) + ".xml");
    // Atomic write (temp-then-rename): a crash never leaves a half-written
    // style on disk (data-stability cluster).
    if (! writeUserFile (out, dp::styleToXml (res.style))) return fail (TRANS ("Could not write the style file."));

    const juce::String id (res.style.id);
    return { id,
             fillIn (TRANS ("Imported '%1' (%2 lanes). It is in the Style list now."),
                     { juce::String::fromUTF8 (res.style.displayName.c_str()),
                       juce::String ((int) res.style.lanes.size()) }) };
}


// --- MIDI -> persona (feel analysis) ---------------------------------------

DrumPersonaProcessor::MidiPersonaOutcome
DrumPersonaProcessor::createPersonaFromMidi (const juce::Array<juce::File>& files, const juce::String& displayName)
{
    MidiPersonaOutcome out;
    // Read each .mid into a MidiClip (same parse as importMidiFile).
    std::vector<dp::MidiClip> clips;
    int skipped = 0;
    for (const auto& f : files)
    {
        juce::FileInputStream in (f);
        if (f.getSize() > (juce::int64) dp::kMaxMidiBytes || ! in.openedOk()) // too big to be a drum part
        {
            ++skipped;
            continue;
        }
        juce::MidiFile mf;
        if (! mf.readFrom (in) || mf.getTimeFormat() <= 0)
        {
            ++skipped;
            continue;
        }
        auto clip = drumClipOf (mf);
        if (! clip.notes.empty())
            clips.push_back (std::move (clip));
        else
            ++skipped;
    }

    if (clips.empty())
    {
        out.message = TRANS ("No usable MIDI found (it needs files timed in ticks per quarter note, with drum notes).");
        return out;
    }

    const juce::String id = dp::shortUuid();
    auto r = dp::personaFromMidi (clips, id.toStdString(), displayName.toStdString());
    if (r.error != dp::ImportError::None || r.persona.personality.empty())
    {
        out.message = TRANS ("No General MIDI drum notes (35-81) found.");
        return out;
    }
    out.persona = r.persona;
    out.ok = true;

    // Summary in three confidence tiers: measured (reliable), extrapolated
    // (indicative), and not-measurable (must be set by hand).
    juce::String m = fillIn (TRANS ("Measured from %1 file(s), %2 drum notes."),
                             { juce::String ((int) clips.size()), juce::String ((int) r.drumNotes) });
    if (skipped > 0)
        m << " "
          << fillIn (TRANS ("%1 file(s) skipped: unreadable, over 5 MB or no drum notes."), { juce::String (skipped) });
    m << " " << TRANS ("Each row below is an element of the drummer; pick per row:") << "\n"
      << juce::String::fromUTF8 ("\xE2\x80\xA2 ")
      << TRANS ("keep (measured from MIDI): use what the MIDI showed (Feel, Snare ghost notes).") << "\n"
      << juce::String::fromUTF8 ("\xE2\x80\xA2 ") << TRANS ("keep current: keep the base drummer's element.") << "\n"
      << juce::String::fromUTF8 ("\xE2\x80\xA2 ")
      << TRANS ("replace with... / add from...: borrow that element from another drummer.") << "\n"
      << juce::String::fromUTF8 ("\xE2\x80\xA2 ") << TRANS ("leave absent: the drummer has no element of that type.")
      << "\n"
      << TRANS ("Density and Shuffle are extrapolated estimates: tweak the sliders. Fills, section density and "
                "rudiments cannot be measured from MIDI.");
    if (r.quantized)
        m << "  "
          << TRANS ("Note: this MIDI looks quantized (little timing variation), so the feel is likely "
                    "understated.");
    out.message = std::move (m);
    return out;
}

// --- Song report (permanent debug/inspection feature) ----------------------
// A human-readable dump of what the song composes and the resolved settings of
// every part. Runs off the audio thread (called from the editor). Its bars come
// from ComposeWorker::composeBars with playbackContext() -- the very bars
// playback plays -- so it flags exactly the crashes you hear, next to each
// part's resolved endCrash.

// --- Structured song dump (JSON) for offline analysis ----------------------
// Same bars as playback and the .mid export (ComposeWorker::composeBars with
// playbackContext()), emitted as machine-readable JSON so an external tool
// can check musical invariants: 4-limb playability, density,
// crash-at-endCrash=0, variant switching, etc.

namespace
{
/**
 * Where the file was made, for a support ticket: when, on which system, in
 * which host, with which build. Nothing personal -- no path, no user name.
 * @param format how the host loaded the plug-in (VST3, AU, CLAP).
 * @return the "environment" object of the analysis JSON.
 */
juce::var describeEnvironment (juce::AudioProcessor::WrapperType format)
{
    // The host's version: macOS reads it from the .app bundle around the
    // executable, Windows from the .exe itself (juce::File::getVersion).
    auto host = juce::File::getSpecialLocation (juce::File::hostApplicationPath);
    for (auto b = host.getParentDirectory(); b.getParentDirectory() != b; b = b.getParentDirectory())
        if (b.hasFileExtension ("app"))
        {
            host = std::move (b);
            break;
        }
    auto* env = new juce::DynamicObject();
    env->setProperty ("createdAt", juce::Time::getCurrentTime().toISO8601 (true));
    env->setProperty ("os", juce::SystemStats::getOperatingSystemName());
    env->setProperty ("cpu", juce::SystemStats::getCpuModel());
    env->setProperty ("ramMB", juce::SystemStats::getMemorySizeInMegabytes());
    env->setProperty ("host", juce::String (juce::PluginHostType().getHostDescription()));
    env->setProperty ("hostVersion", host.getVersion());
    env->setProperty ("pluginFormat", juce::AudioProcessor::getWrapperTypeDescription (format));
    env->setProperty ("pluginVersion", juce::String (JucePlugin_VersionString));
#if DP_HAS_BUILD_STAMP_HEADER
    env->setProperty ("pluginBuild", juce::String (DP_BUILD_STAMP));
#else
    env->setProperty ("pluginBuild", juce::String ("unknown"));
#endif
    return juce::var (env);
}
} // namespace

std::bitset<dp::kNumPieces> DrumPersonaProcessor::songPads() const
{
    std::bitset<dp::kNumPieces> pads;
    if (! ready_) return pads;
    const auto ctx = playbackContext (120.0);
    if (! ctx) return pads;
    const auto song = drums().worker_->composeBars (0, structure_.totalBars() + 1, ctx->params); // as describeSongJson
    for (const auto& bar : song->bars)
    {
        for (const auto& ev : bar.groove) pads.set ((std::size_t) ev.piece);
        for (const auto& ev : bar.locked) pads.set ((std::size_t) ev.piece);
    }
    return pads;
}

juce::String DrumPersonaProcessor::describeSongJson() const
{
    using namespace dp;
    if (! ready_) return "{}";

    const auto ctx = playbackContext (120.0);
    if (! ctx) return "{}";
    const float power = ctx->params.power;
    const std::uint8_t sigNum = ctx->params.sigNum;
    const std::uint8_t sigDen = ctx->params.sigDen;
    // The whole song, composed once by the playback path, plus the bar its final hit lands on.
    const auto song = drums().worker_->composeBars (0, structure_.totalBars() + 1, ctx->params);

    auto styleById = [&] (const std::string& id) -> StyleDef {
        if (id.empty()) return style_;
        auto r = loadStyleXml (assetXml (juce::String (id), "styles"));
        if (auto* s = std::get_if<StyleDef> (&r); s && sameGrid (*s, style_)) return *s; // what plays
        return style_;
    };
    auto personaById = [&] (const std::string& id) -> PersonaDef {
        if (id.empty()) return drums().persona_;
        auto r = loadPersonaXml (assetXml (juce::String (id), "personas"));
        if (auto* p = std::get_if<PersonaDef> (&r)) return *p;
        return drums().persona_;
    };

    auto* root = new juce::DynamicObject();
    root->setProperty ("environment", describeEnvironment (wrapperType));
    root->setProperty ("globalStyle", juce::String (style_.id));
    root->setProperty ("globalStyleName", juce::String::fromUTF8 (style_.displayName.c_str()));
    root->setProperty ("globalStyleFamily", juce::String::fromUTF8 (style_.family.c_str()));
    root->setProperty ("globalDrummer", juce::String (drums().persona_.displayName));
    // The kit the song plays through (a stand-in depends on it: no congas, no darbuka on congas).
    root->setProperty ("kit", juce::String::fromUTF8 (effectiveKit().displayName.c_str()));
    root->setProperty ("kitId", drums().loadedKit);
    root->setProperty ("kitModified", kitModified());
    root->setProperty ("power", power);
    root->setProperty ("meterNum", (int) sigNum);
    root->setProperty ("meterDen", (int) sigDen);
    root->setProperty ("bpm", ctx->bpm); // tempo the microMs were played at
    root->setProperty ("percussion", ctx->params.percLimit);
    root->setProperty ("timing", ctx->params.timing);
    root->setProperty ("powerMin", ctx->params.powerMin); // the velocities heard follow these bounds
    root->setProperty ("powerMax", ctx->params.powerMax);
    root->setProperty ("parts", (int) structure_.parts().size());
    root->setProperty ("totalBars", (int) structure_.totalBars());

    // Each bar's own meter, tempo and grid (learned while playing): a song with
    // changes reads right bar by bar; the top-level meter/bpm are the last heard.
    const auto timeline =
        dp::exportTimeline (&timeMap_, style_, 0, structure_.totalBars(), sigNum, sigDen, ctx->bpm, dp::kPPQ);

    juce::Array<juce::var> partsArr;
    const auto& parts = structure_.parts();
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const Part& p = parts[i];
        const auto startBar = structure_.barStartOf (i).value_or (0);
        const std::string styleId = structure_.resolveStyleOverride (i);
        const std::string personaId = structure_.resolvePersonaOverride (i);
        const StyleDef st = styleById (styleId);
        const PersonaDef pe = personaById (personaId);
        const FillDials fd = resolvedFillDials (i);
        const std::size_t head = structure_.groupHead (i);

        auto* po = new juce::DynamicObject();
        po->setProperty ("index", (int) i);
        po->setProperty ("kind", juce::String (std::string (toString (p.kind))));
        po->setProperty ("bars", (int) p.bars);
        po->setProperty ("reps", (int) p.reps);
        po->setProperty ("startBar", (int) startBar);
        po->setProperty ("linkedHead", (int) head);
        po->setProperty ("styleId", juce::String (st.id));
        po->setProperty ("styleName", juce::String::fromUTF8 (st.displayName.c_str()));
        po->setProperty ("styleFamily", juce::String::fromUTF8 (st.family.c_str()));
        po->setProperty ("drummer", juce::String (pe.displayName));
        po->setProperty ("styleInherited", styleId.empty()); // the global style, no override
        po->setProperty ("drummerInherited", personaId.empty());
        // Fill triggers and dials are the link group's (its head's).
        const Part& h = parts[head];
        const auto trigger = [] (std::uint8_t f) {
            return juce::String (f == 1 ? "on" : f == 2 ? "off" : "auto");
        };
        po->setProperty ("repetitionFill", trigger (h.repetitionFill));
        po->setProperty ("transitionFill", trigger (h.transitionFill));
        po->setProperty ("fillOverride", h.fillOverride.has_value()); // the part's own fill dials, not the drummer's
        po->setProperty ("halfTime", h.halfTime);
        po->setProperty ("phrase",
                         h.phrase.first ? juce::String (h.phrase.first) + "/" + juce::String (h.phrase.second)
                                        : juce::String());
        po->setProperty ("locked", p.locked);
        po->setProperty ("endCrash", fd.endCrash);
        po->setProperty ("startCrash", fd.startCrash);
        po->setProperty ("snareCrash", fd.snareCrash);
        po->setProperty ("kickCymbal", fd.kickCymbal);
        po->setProperty ("tomFocus", fd.tomFocus);
        po->setProperty ("densityScale", fd.densityScale);

        const std::uint32_t span = (std::uint32_t) p.bars * p.reps;
        juce::Array<juce::var> barsArr;
        for (std::uint32_t b = 0; b < span; ++b)
        {
            const std::uint32_t abs = startBar + b;
            const Bar* played = song->bar (abs);
            if (played == nullptr) continue;
            auto* bo = new juce::DynamicObject();
            bo->setProperty ("bar", (int) abs);
            bo->setProperty ("fill", played->isFill);
            if (abs < timeline.bars.size())
            {
                const auto& tb = timeline.bars[abs];
                bo->setProperty ("meterNum", (int) tb.num);
                bo->setProperty ("meterDen", (int) tb.den);
                bo->setProperty ("bpm", tb.bpm);
                bo->setProperty ("ticksPerBar", (int) tb.ticksPerBar); // `tick` is on this grid
            }
            juce::Array<juce::var> evArr;
            auto addEvent = [&evArr] (const Event& ev, bool edit) {
                auto* eo = new juce::DynamicObject();
                eo->setProperty ("tick", (int) ev.tick);
                eo->setProperty ("piece", juce::String (std::string (toString (ev.piece))));
                eo->setProperty ("limb", juce::String (std::string (toString (ev.limb))));
                eo->setProperty ("vel", (int) ev.velocity);
                eo->setProperty ("microMs", ev.microTimingMs);
                if (ev.articulation == dp::Articulation::Grace)
                    eo->setProperty ("grace", true); // flam ornament, kFlamLeadMs ahead of its stroke
                if (edit) eo->setProperty ("edit", true); // user bar edit, played too
                evArr.add (juce::var (eo));
            };
            for (const auto& ev : played->groove) addEvent (ev, false);
            for (const auto& ev : played->locked) addEvent (ev, true);
            bo->setProperty ("events", evArr);
            barsArr.add (juce::var (bo));
        }
        po->setProperty ("barsData", barsArr);
        partsArr.add (juce::var (po));
    }
    root->setProperty ("partsData", partsArr);
    // The final hit on the downbeat after the last bar (what playback and the .mid end on).
    juce::Array<juce::var> endArr;
    if (const Bar* end = song->bar (structure_.totalBars()))
        for (const auto& ev : end->groove)
        {
            auto* eo = new juce::DynamicObject();
            eo->setProperty ("tick", (int) ev.tick);
            eo->setProperty ("piece", juce::String (std::string (toString (ev.piece))));
            eo->setProperty ("limb", juce::String (std::string (toString (ev.limb))));
            eo->setProperty ("vel", (int) ev.velocity);
            eo->setProperty ("microMs", ev.microTimingMs);
            endArr.add (juce::var (eo));
        }
    root->setProperty ("ending", endArr);
    // 3 decimals: a 0..1 setting or a ms offset needs no more (0.7f, not 0.699999988079071).
    return juce::JSON::toString (juce::var (root), false, 3);
}
