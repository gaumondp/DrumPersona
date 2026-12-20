// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginProcessor.h"
#include "ProcessorInternal.h"

#include "dp_model/drummer_edit.hpp"
#include "dp_model/io.hpp"
#include "dp_model/kit_edit.hpp"
#include "dp_model/robust.hpp"
#include "dp_synth/fm_sysex.hpp"
#include "dp_synth/patch_edit.hpp"
#include "dp_synth/sfz.hpp"
#include "dp_synth/sfz_kit.hpp"
#include "dp_synth/soundfont.hpp"
#include "SampleFiles.h"

#include <algorithm>
#include <map>

// The kit editor's processor side: the kit in effect (the loaded kit plus the
// project's retouches), publishing it, and saving it as a user kit. The pure
// rules (what a retouch means, sanitizing) live in dp_model/kit_edit.hpp.
using namespace dp::plug;

dp::KitDef DrumPersonaProcessor::effectiveKit (const Layer& L) const
{
    if (const auto k = L.kit_.load()) return *k;
    return L.baseKit_;
}

bool DrumPersonaProcessor::kitModified() const { return ! dp::sameKitContent (effectiveKit(), edited().baseKit_); }

void DrumPersonaProcessor::publishKit (Layer& L, const dp::KitDef& kit)
{
    auto shared = std::make_shared<const dp::KitDef> (kit);
    // The sounds first (rendering SoundFont or SFZ hits can take seconds), then the kit and the
    // worker back to back: the audio thread never plays the new kit's notes with the old sounds.
    publishVoicing (L, kit);
    L.kit_.publish (shared);
    L.kitRevision_.fetch_add (1, std::memory_order_relaxed);
    if (L.worker_) L.worker_->setKit (shared); // the drummer plays the new kit from the next bars
}

namespace
{
juce::File soundFontFileOf (const juce::String& id);

/**
 * An SFZ kit in the user library: a folder of its own under samplekits/, named by its asset id,
 * holding the files as the kit had them. An Sfz patch's model is "<folder>/<the .sfz's path in it>".
 */
juce::File sfzFileOf (const std::string& model)
{ return userAssetDir ("samplekits").getChildFile (juce::String::fromUTF8 (model.c_str())); }

/** The folder of an SFZ kit, from a patch's model: its first part. */
juce::File sfzFolderOf (const std::string& model)
{
    return userAssetDir ("samplekits")
        .getChildFile (juce::String::fromUTF8 (model.c_str()).upToFirstOccurrenceOf ("/", false, false));
}
} // namespace

void DrumPersonaProcessor::publishVoicing (Layer& L, const dp::KitDef& kit)
{
    // What each pad plays: its patch, read from the library. A pad with no patch,
    // an unknown patch id or an engine that is not built yet stays MIDI only.
    auto voicing = std::make_shared<dp::synth::Voicing>();
    const auto voiceOf = [] (const std::string& patchId, dp::synth::PadVoice& voice, float kitTune) {
        if (patchId.empty()) return;
        auto loaded = dp::loadPatchXml (assetXml (juce::String (patchId), "patches"));
        auto* patch = std::get_if<dp::PatchDef> (&loaded);
        if (patch == nullptr) return;
        if (patch->engine == dp::EngineKind::SoundFont) // its file, once for the process (renders its hits)
        {
            const juce::String fontId (patch->model);
            if (dp::isSafeRelative ((fontId + ".sf2").toStdString()))
                dp::synth::loadSoundFont (patch->model, soundFontFileOf (fontId).getFullPathName().toStdString());
        }
        else if (patch->engine == dp::EngineKind::Sfz && dp::isSafeRelative (patch->model)) // its kit, once
            dp::synth::loadSfz (patch->model, sfzFileOf (patch->model).getFullPathName().toStdString(),
                                sfzFolderOf (patch->model).getFullPathName().toStdString());
        const auto params = dp::synth::voiceParamsFromPatch (*patch);
        if (! params) return;
        voice.hasVoice = true;
        voice.params = *params;
        voice.params.speed = dp::synth::tuneSpeed (kitTune); // the kit's own tuning of the pad
    };
    for (const auto& pad : kit.pieces)
    {
        voiceOf (pad.voicePatch, voicing->pads[static_cast<std::size_t> (pad.piece)], pad.tune);
        for (const auto& a : pad.articulations) // its brush and mallet sounds
            if (const int slot = dp::synth::stickVoice (a.articulation); slot >= 0)
                voiceOf (a.voicePatch,
                         voicing->sticks[static_cast<std::size_t> (pad.piece)][static_cast<std::size_t> (slot)],
                         pad.tune);
    }
    // The kit's choke groups, as the audio thread reads them (past the table's size: not cut).
    for (const auto& group : kit.chokeGroups)
    {
        if (voicing->chokeCount >= dp::synth::Voicing::kMaxChokeGroups) break;
        auto& cut = voicing->chokes[static_cast<std::size_t> (voicing->chokeCount++)];
        for (const auto p : group.pieces) cut.pieces.set (p);
        for (const auto p : group.cutBy) cut.cutters.set (p);
        cut.cutsItself = group.cutsItself;
        cut.fadeMs = group.fadeMs;
    }
    L.voicing_.publish (std::move (voicing));
}

void DrumPersonaProcessor::loadDefaultKit (Layer& L)
{
    auto r = dp::loadKitXml (embeddedXml ("standard_xml"));
    if (auto* k = std::get_if<dp::KitDef> (&r))
    {
        L.baseKit_ = *k;
        L.loadedKit = k->id;
        publishKit (L, *k);
    }
}

bool DrumPersonaProcessor::editKit (const std::function<void (dp::KitDef&)>& edit)
{
    if (playing_.load (std::memory_order_relaxed)) return false; // no retouching a kit that is playing
    auto kit = effectiveKit();
    edit (kit);
    dp::sanitizeKit (kit);
    publishKit (kit);
    return true;
}

void DrumPersonaProcessor::revertKit() { publishKit (edited().baseKit_); }

DrumPersonaProcessor::KitSaveResult DrumPersonaProcessor::saveKitAsNew (const juce::String& displayName)
{
    const auto name = displayName.trim().substring (0, 60);
    if (name.isEmpty()) return KitSaveResult::NoName;

    auto kit = effectiveKit();
    // A fresh private id, never one that already names a kit: a shipped kit's
    // id can not be reused, so a shipped kit can not be overwritten from here.
    const auto taken = assetIds ("kits");
    juce::String id;
    do { id = juce::String (dp::shortUuid()); } while (taken.contains (id));
    kit.id = id.toStdString();
    kit.displayName = name.toStdString();

    const std::string xml = dp::kitToXml (kit);
    if (! dp::withinSizeLimit (xml.size())) return KitSaveResult::WriteFailed;
    auto dir = userAssetDir ("kits");
    dir.createDirectory();
    auto stem = juce::File::createLegalFileName (name);
    if (stem.isEmpty()) stem = id;
    const auto target = dir.getNonexistentChildFile (stem, ".xml", false);
    if (! dp::isSafeRelative (target.getFileName().toStdString())) return KitSaveResult::WriteFailed;
    if (! writeUserFile (target, xml)) return KitSaveResult::WriteFailed;

    edited().baseKit_ = kit; // the saved kit is now the loaded one, with no retouches left
    edited().loadedKit = std::move (id);
    publishKit (kit);
    return KitSaveResult::Ok;
}

bool DrumPersonaProcessor::loadedKitIsUser() const { return userFileForId (edited().loadedKit, "kits").existsAsFile(); }

DrumPersonaProcessor::KitSaveResult DrumPersonaProcessor::saveKit()
{
    const auto file = userFileForId (edited().loadedKit, "kits");
    if (! file.existsAsFile()) return KitSaveResult::NotYourKit; // only a user kit is overwritten
    const auto kit = effectiveKit();
    const std::string xml = dp::kitToXml (kit);
    if (! dp::withinSizeLimit (xml.size())) return KitSaveResult::WriteFailed;
    if (! writeUserFile (file, xml)) return KitSaveResult::WriteFailed;
    edited().baseKit_ = kit;
    return KitSaveResult::Ok;
}

bool DrumPersonaProcessor::deleteUserKit (const juce::String& id)
{
    const auto file = userFileForId (id, "kits");
    if (! file.existsAsFile()) return false; // shipped kits have no file to remove
    if (! dp::trash (dataRoot().getFullPathName().toStdString(), file.getFullPathName().toStdString()).has_value())
        return false;
    for (auto& L : layers_)
        if (id == L.loadedKit) loadDefaultKit (L);
    return true;
}

juce::StringArray DrumPersonaProcessor::takeLoadNotices() { return std::exchange (loadNotices_, {}); }

// --- The sound of a pad (the sound editor, SE-17) ---------------------------
namespace
{
/**
 * A patch of the library by id.
 * @param id the patch's id.
 * @return the patch, or nullopt.
 */
std::optional<dp::PatchDef> loadPatchById (const juce::String& id)
{
    auto r = dp::loadPatchXml (assetXml (id, "patches"));
    if (auto* p = std::get_if<dp::PatchDef> (&r)) return *p;
    return std::nullopt;
}

/** @return a fresh patch id no patch carries. */
juce::String freshPatchId()
{
    // shortcut: a random id whose <id>.xml is free, without listing the library: asking assetIds
    // re-read every sound after each write (an import of 500 sounds over 730 froze the window).
    // A file saved under another name, or a shipped sound, with the same random id is not seen
    // (odds near 1e-12);
    // upgrade to a cached id set if ids ever stop being random.
    const auto dir = userAssetDir ("patches");
    juce::String id;
    do { id = juce::String (dp::shortUuid()); } while (dir.getChildFile (id + ".xml").existsAsFile());
    return id;
}
} // namespace

std::optional<dp::PatchDef> DrumPersonaProcessor::padPatch (dp::Piece piece) const
{
    const auto kit = effectiveKit();
    const auto* pad = dp::findKitPiece (kit, piece);
    if (pad == nullptr || pad->voicePatch.empty()) return std::nullopt;
    return loadPatchById (juce::String (pad->voicePatch));
}

bool DrumPersonaProcessor::isUserPatch (const juce::String& patchId)
{ return patchId.isNotEmpty() && userFileForId (patchId, "patches").existsAsFile(); }

bool DrumPersonaProcessor::writeUserPatch (const dp::PatchDef& patch, bool isNew)
{
    const std::string file = patch.id + ".xml";
    if (! dp::isSafeRelative (file)) return false; // the id must be a safe stem
    const std::string xml = dp::patchToXml (patch);
    if (! dp::withinSizeLimit (xml.size())) return false;
    // <id>.xml first: no scan of the folder on every slider move.
    auto target = userAssetDir ("patches").getChildFile (file);
    if (! isNew && ! target.existsAsFile())
        if (const auto other = userFileForId (juce::String (patch.id), "patches"); other.existsAsFile()) target = other;
    return writeUserFile (target, xml);
}

void DrumPersonaProcessor::setPadVoice (dp::Piece piece, const std::string& patchId)
{
    auto kit = effectiveKit();
    for (auto& pad : kit.pieces)
        if (pad.piece == piece) pad.voicePatch = patchId;
    publishKit (kit);
}

bool DrumPersonaProcessor::editPadPatch (dp::Piece piece, const std::function<void (dp::PatchDef&)>& edit,
                                         const juce::String& copyName)
{
    auto patch = padPatch (piece);
    if (! patch) return false;
    const bool copying = ! isUserPatch (juce::String (patch->id));
    if (copying) // a shipped sound is never changed: the pad gets a user copy (decision 3b)
        patch = dp::synth::userCopyOf (*patch, freshPatchId().toStdString(), copyName.toStdString());
    edit (*patch);
    if (! writeUserPatch (*patch)) return false;
    if (copying)
        setPadVoice (piece, patch->id);
    else
        publishVoicing (edited(), effectiveKit()); // the same pad, the new sound from the next hit
    return true;
}

bool DrumPersonaProcessor::setPadPatch (dp::Piece piece, const juce::String& patchId)
{
    if (! loadPatchById (patchId)) return false;
    setPadVoice (piece, patchId.toStdString());
    return true;
}

juce::String DrumPersonaProcessor::newPadPatch (dp::Piece piece, dp::EngineKind engine, const juce::String& model,
                                                const juce::String& name)
{
    auto id = freshPatchId();
    const auto patch = dp::synth::newPatch (engine, model.toStdString(), id.toStdString(), name.trim().toStdString());
    if (! dp::synth::voiceParamsFromPatch (patch) || ! writeUserPatch (patch)) return {};
    setPadVoice (piece, patch.id);
    return id;
}

juce::String DrumPersonaProcessor::duplicatePadPatch (dp::Piece piece, const juce::String& name)
{
    const auto patch = padPatch (piece);
    if (! patch) return {};
    auto id = freshPatchId();
    if (! writeUserPatch (dp::synth::userCopyOf (*patch, id.toStdString(), name.trim().toStdString()))) return {};
    setPadVoice (piece, id.toStdString());
    return id;
}

bool DrumPersonaProcessor::renamePadPatch (dp::Piece piece, const juce::String& name)
{
    auto patch = padPatch (piece);
    const auto shown = name.trim().substring (0, 60);
    if (! patch || shown.isEmpty() || ! isUserPatch (juce::String (patch->id))) return false;
    patch->displayName = shown.toStdString();
    return writeUserPatch (*patch);
}

bool DrumPersonaProcessor::deletePadPatch (dp::Piece piece)
{
    const auto patch = padPatch (piece);
    if (! patch) return false;
    const auto file = userFileForId (juce::String (patch->id), "patches");
    if (! file.existsAsFile()) return false; // shipped sounds have no file to remove
    if (! dp::trash (dataRoot().getFullPathName().toStdString(), file.getFullPathName().toStdString()).has_value())
        return false;
    const auto* own = dp::findKitPiece (edited().baseKit_, piece); // the kit as loaded: its own sound comes back
    setPadVoice (piece, own != nullptr && own->voicePatch != patch->id ? own->voicePatch : std::string());
    return true;
}

void DrumPersonaProcessor::resetPadSettings (dp::Piece piece)
{
    setPadMix (piece, dp::synth::defaultPadMix (piece));
    setPadSolo (piece, false);
    setPadMute (piece, false);
}

void DrumPersonaProcessor::resetPadSound (dp::Piece piece)
{
    const auto kit = effectiveKit();
    const auto* own = dp::findKitPiece (edited().baseKit_, piece); // the kit as loaded
    const auto* now = dp::findKitPiece (kit, piece);
    if (own == nullptr || now == nullptr || now->voicePatch == own->voicePatch) return;
    setPadVoice (piece, own->voicePatch);
}

void DrumPersonaProcessor::resetAllPads (bool sounds)
{
    for (int i = 0; i < dp::kNumPieces; ++i) resetPadSettings ((dp::Piece) i);
    if (! sounds) return;
    auto kit = effectiveKit();
    bool changed = false;
    for (auto& pad : kit.pieces)
        if (const auto* own = dp::findKitPiece (edited().baseKit_, pad.piece);
            own != nullptr && pad.voicePatch != own->voicePatch)
        {
            pad.voicePatch = own->voicePatch;
            changed = true;
        }
    if (changed) publishKit (kit); // one publish for the whole kit
}

DrumPersonaProcessor::SysexImport DrumPersonaProcessor::importSysex (const juce::File& file)
{
    SysexImport out;
    // A DX7 bank is 4 KB; a file of many banks stays far under this. Anything larger is not one.
    constexpr juce::int64 kMaxSysex = 1 << 20;
    if (! file.existsAsFile() || file.getSize() > kMaxSysex)
    {
        out.error = NEEDS_TRANS ("This file is not a DX7 sound bank (.syx).");
        return out;
    }
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data))
    {
        out.error = NEEDS_TRANS ("This file could not be read.");
        return out;
    }
    const auto* bytes = static_cast<const std::uint8_t*> (data.getData());
    const auto bank = dp::synth::readDx7Sysex (std::vector<std::uint8_t> (bytes, bytes + data.getSize()));
    if (! bank.error.empty())
    {
        out.error = NEEDS_TRANS ("This file is not a DX7 sound bank (.syx).");
        return out;
    }
    out.outOfRange = bank.outOfRange;
    out.badChecksum = bank.badChecksum;
    for (auto patch : bank.voices)
    {
        const auto id = freshPatchId();
        patch.id = id.toStdString();
        if (! writeUserPatch (patch))
        {
            out.error = NEEDS_TRANS ("The sounds could not all be saved.");
            break;
        }
        out.ids.add (id);
    }
    return out;
}

namespace
{
/** The kind of sound a GM pad holds, for a SoundFont pad's patch (the sound pickers group by it). */
dp::PatchCategory categoryOfPiece (dp::Piece piece)
{
    const std::string n (dp::toString (piece));
    const auto has = [&n] (const char* w) {
        return n.find (w) != std::string::npos;
    };
    if (has ("Kick")) return dp::PatchCategory::Kick;
    if (has ("Snare") || has ("SideStick")) return dp::PatchCategory::Snare;
    if (has ("Hat")) return dp::PatchCategory::HiHat;
    if (has ("Tom")) return dp::PatchCategory::Tom;
    if (has ("Ride") || has ("Crash") || has ("China") || has ("Splash")) return dp::PatchCategory::Cymbal;
    return dp::PatchCategory::Percussion;
}

/**
 * Adds the pieces the catalogue's map names that a General MIDI layout lacks (a percussion slot,
 * a half-open hat, a rototom), so the import can voice them.
 * @param kit the General MIDI layout the import starts from.
 * @param fromCatalog the catalogue's entry for the file, or nullptr.
 */
void addCatalogPieces (dp::KitDef& kit, const dp::CatalogKit* fromCatalog)
{
    if (fromCatalog == nullptr) return;
    for (const auto& [piece, key] : fromCatalog->keys)
        if (key >= 0 && dp::findKitPiece (kit, piece) == nullptr)
            kit.pieces.push_back (dp::KitPiece (piece, dp::gmNote (piece)));
}

/** Where an imported SoundFont is kept: the user library, under its asset id. */
juce::File soundFontFileOf (const juce::String& id) { return userAssetDir ("soundfonts").getChildFile (id + ".sf2"); }

/**
 * Saves the catalogue's variants of a kit just installed: the same pads and sounds (no file
 * copied), some tuned, redirected or muted, each a kit of its own, listed after it.
 * @param kit the kit as installed from the file.
 * @param fromCatalog the catalogue's entry, or nullptr (an import by hand has no variant).
 * @param ids out: the new kits' ids are added.
 * @param names out: and their names.
 */
void saveCatalogVariants (const dp::KitDef& kit, const dp::CatalogKit* fromCatalog, juce::StringArray& ids,
                          juce::StringArray& names)
{
    if (fromCatalog == nullptr) return;
    for (const auto& v : fromCatalog->variants)
    {
        auto variant = dp::catalogVariantKit (kit, v);
        variant.id = freshIdIn ("kits").toStdString();
        const auto name = juce::String::fromUTF8 (variant.displayName.c_str());
        const auto stem = juce::File::createLegalFileName (name);
        const auto target = userAssetDir ("kits").getNonexistentChildFile (
            stem.isEmpty() ? juce::String (variant.id) : stem, ".xml", false);
        if (! writeUserFile (target, dp::kitToXml (variant))) continue;
        ids.add (juce::String (variant.id));
        names.add (name);
    }
}
} // namespace

DrumPersonaProcessor::SoundFontImport DrumPersonaProcessor::importSoundFont (const juce::File& file,
                                                                             const dp::CatalogKit* fromCatalog)
{
    SoundFontImport out;
    const juce::String notSf2 = NEEDS_TRANS ("This file is not a SoundFont (.sf2) drum kit.");
    // shortcut: TinySoundFont reads a file of up to 2 GB; DrumPersona refuses past 1 GB, far over any drum kit.
    constexpr juce::int64 kMaxSf2 = juce::int64 (1) << 30;
    if (! file.existsAsFile() || file.getSize() <= 12 || file.getSize() > kMaxSf2)
    {
        out.error = notSf2;
        return out;
    }
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data))
    {
        out.error = NEEDS_TRANS ("This file could not be read.");
        return out;
    }
    const auto* bytes = static_cast<const std::uint8_t*> (data.getData());
    const auto info = dp::synth::readSoundFont (std::vector<std::uint8_t> (bytes, bytes + data.getSize()));
    if (! info.error.empty())
    {
        out.error = notSf2;
        return out;
    }
    auto drums = dp::synth::drumPresets (info);
    if (fromCatalog != nullptr && ! fromCatalog->presets.empty())
    {
        // The catalogue names the file's presets that are kits worth having, in its order.
        std::vector<dp::synth::SoundFontPreset> chosen;
        for (const auto& [bank, number] : fromCatalog->presets)
            for (const auto& p : info.presets)
                if (p.bank == bank && p.preset == number) chosen.push_back (p);
        drums = std::move (chosen);
    }
    auto layout = dp::loadKitXml (embeddedXml ("full_gm_xml"));
    const auto* gm = std::get_if<dp::KitDef> (&layout);
    if (gm == nullptr)
    {
        out.error = notSf2;
        return out;
    }

    // The file is copied first: every kit made from it plays the copy.
    juce::String fontId;
    do { fontId = juce::String (dp::shortUuid()); } while (soundFontFileOf (fontId).exists());
    const auto copy = soundFontFileOf (fontId);
    copy.getParentDirectory().createDirectory();
    if (! file.copyFileTo (copy)
        || ! dp::synth::loadSoundFont (fontId.toStdString(), copy.getFullPathName().toStdString()))
    {
        out.error = NEEDS_TRANS ("The SoundFont could not be saved in your library.");
        return out;
    }
    const auto fileName = fromCatalog != nullptr ? juce::String::fromUTF8 (fromCatalog->name.c_str())
                                                 : file.getFileNameWithoutExtension().trim();
    /** The key a piece plays in this file: the catalogue's map, else its GM note; -1 for no sound. */
    const auto keyOf = [fromCatalog] (const dp::KitPiece& pad) {
        if (fromCatalog != nullptr)
            for (const auto& [piece, key] : fromCatalog->keys)
                if (piece == pad.piece) return key;
        return (int) pad.gmNote;
    };
    for (const auto& preset : drums)
    {
        dp::KitDef kit = *gm;
        addCatalogPieces (kit, fromCatalog);
        kit.id = freshIdIn ("kits").toStdString();
        auto name = juce::String::fromUTF8 (preset.name.c_str()).trim();
        if (name.isEmpty() || drums.size() == 1)
            name = fileName + (name.isEmpty() || name == fileName ? "" : " - " + name);
        if (fromCatalog != nullptr && drums.size() == 1) name = fileName;
        kit.displayName = name.substring (0, 60).toStdString();
        kit.genre = dp::kSoundFontGenre;
        if (fromCatalog != nullptr)
            kit.origin = { fromCatalog->id,
                           fromCatalog->author,
                           fromCatalog->licence,
                           fromCatalog->source,
                           fromCatalog->sha256,
                           {},
                           {} };
        kit.origin.file = fileName.toStdString(); // the kit picker's sub-menu: one per file
        if (fromCatalog != nullptr) kit.origin.map = dp::catalogMapText (*fromCatalog); // to see it change
        // A sound on one key of the preset, saved as a patch: its id, "" when the key is silent.
        const auto sf2Patch = [&] (dp::Piece piece, int key, const std::string& suffix) -> std::string {
            if (key < 0 || ! std::binary_search (preset.keys.begin(), preset.keys.end(), key)) return {};
            dp::PatchDef patch;
            patch.id = freshPatchId().toStdString();
            patch.displayName = (name + " " + juce::String (std::string (dp::toString (piece)) + suffix))
                                    .substring (0, 60)
                                    .toStdString();
            patch.engine = dp::EngineKind::SoundFont;
            patch.model = fontId.toStdString();
            patch.category = categoryOfPiece (piece);
            patch.origin = dp::PatchOrigin::Imported;
            patch.params = { { "bank", (float) preset.bank },
                             { "preset", (float) preset.preset },
                             { "key", (float) key } };
            return writeUserPatch (patch, true) ? patch.id : std::string();
        };
        int voiced = 0;
        for (auto& pad : kit.pieces)
        {
            pad.voicePatch = sf2Patch (pad.piece, keyOf (pad), {});
            if (pad.voicePatch.empty()) continue;
            if (fromCatalog != nullptr)
            {
                for (const auto& [piece, label] : fromCatalog->labels)
                    if (piece == pad.piece) pad.label = label; // the instrument on the slot: "Darbouka"
                // Its brush and mallet strokes on keys of their own, as an SFZ kit's.
                for (const auto& a : fromCatalog->articulations)
                    if (a.piece == pad.piece)
                        if (auto id = sf2Patch (pad.piece, a.key, " " + std::string (dp::toString (a.articulation)));
                            ! id.empty())
                            pad.articulations.push_back ({ a.articulation, (std::uint8_t) a.key, std::move (id) });
            }
            ++voiced;
        }
        if (voiced == 0) continue; // a preset with nothing on the GM drum keys is not a drum kit
        // Only the pads that sound stay: a pad with no sample would play nothing where the
        // drummer's automatic stand-in (a crash for a missing china) would sound.
        kit.pieces.erase (std::remove_if (kit.pieces.begin(), kit.pieces.end(),
                                          [] (const dp::KitPiece& p) { return p.voicePatch.empty(); }),
                          kit.pieces.end());
        dp::sanitizeKit (kit);
        // A percussion kit says so (its badge, its group): a drum groove through it plays nothing.
        if (fromCatalog != nullptr && fromCatalog->percussion) kit.kind = dp::KitKind::PercussionOnly;
        auto target = userAssetDir ("kits").getNonexistentChildFile (juce::File::createLegalFileName (name).isEmpty()
                                                                         ? juce::String (kit.id)
                                                                         : juce::File::createLegalFileName (name),
                                                                     ".xml", false);
        target.getParentDirectory().createDirectory();
        if (! writeUserFile (target, dp::kitToXml (kit))) continue;
        out.kitIds.add (juce::String (kit.id));
        out.kitNames.add (name);
        saveCatalogVariants (kit, fromCatalog, out.kitIds, out.kitNames);
    }
    if (out.kitIds.isEmpty()) out.error = NEEDS_TRANS ("This SoundFont has no sound on the General MIDI drum keys.");
    return out;
}

namespace
{
/** A path of the kit as SFZ writes it ('/'), on this platform. */
juce::String nativePath (const std::string& sfzPath)
{ return juce::String::fromUTF8 (sfzPath.c_str()).replaceCharacter ('/', juce::File::getSeparatorChar()); }

/** How long a cut takes, as the region asks (SFZ's fast is 6 ms). */
float chokeFadeMs (const dp::synth::SfzRegion& r)
{
    switch (r.offMode)
    {
        case dp::synth::SfzOffMode::Fast:   return 6.0f;
        case dp::synth::SfzOffMode::Normal: return r.ampegRelease * 1000.0f;
        case dp::synth::SfzOffMode::Time:   return r.offTime * 1000.0f;
    }
    return 6.0f;
}

/**
 * The kit's choke groups from its regions' group and off_by: the pieces a group's regions sound on
 * are cut by the pieces of the group its off_by names (cutting itself when the two are the same).
 * @param regions the instrument's regions.
 * @param keyOf the key each voiced piece plays.
 * @return the groups, in the file's order of (group, off_by).
 */
std::vector<dp::KitChokeGroup> sfzChokeGroups (const std::vector<dp::synth::SfzRegion>& regions,
                                               const std::vector<std::pair<dp::Piece, int>>& keyOf)
{
    const auto piecesOn = [&keyOf] (const dp::synth::SfzRegion& r) {
        std::vector<dp::Piece> out;
        for (const auto& [piece, key] : keyOf)
            if (key >= r.loKey && key <= r.hiKey) out.push_back (piece);
        return out;
    };
    std::vector<std::pair<std::int64_t, std::int64_t>> order; // (group, off_by) in the file's order
    std::map<std::pair<std::int64_t, std::int64_t>, dp::KitChokeGroup> byPair;
    for (const auto& r : regions)
    {
        if (! r.onAttack || r.offBy == 0) continue;
        const auto at = std::make_pair (r.group, r.offBy);
        auto& g = byPair[at];
        if (g.pieces.empty() && g.cutBy.empty())
        {
            order.push_back (at);
            g.fadeMs = chokeFadeMs (r);
            g.cutsItself = r.group == r.offBy;
        }
        for (const auto p : piecesOn (r)) g.pieces.push_back (p);
    }
    std::vector<dp::KitChokeGroup> out;
    for (const auto& at : order)
    {
        auto g = byPair[at];
        for (const auto& r : regions)
            if (r.onAttack && r.group == at.second)
                for (const auto p : piecesOn (r)) g.cutBy.push_back (p);
        if (! g.pieces.empty() && ! g.cutBy.empty()) out.push_back (std::move (g)); // sanitizeKit names each once
    }
    return out;
}
} // namespace

DrumPersonaProcessor::SoundFontImport DrumPersonaProcessor::importSfz (const juce::File& file,
                                                                       const dp::CatalogKit* fromCatalog)
{
    SoundFontImport out;
    const juce::String notSfz = NEEDS_TRANS ("This file is not an SFZ (.sfz) drum kit.");
    constexpr juce::int64 kMaxSfz = juce::int64 (8) << 20; // the text of a kit, far over any
    if (! file.existsAsFile() || ! file.hasFileExtension ("sfz") || file.getSize() > kMaxSfz)
    {
        out.error = notSfz;
        return out;
    }
    // A kit reaches at most two folders above its .sfz ("Programs/" beside "Samples/").
    const auto sfzDir = file.getParentDirectory();
    const auto top = sfzDir.getParentDirectory().getParentDirectory();
    const auto within = [&top] (const juce::File& f) {
        return f == top || f.isAChildOf (top);
    };
    juce::Array<juce::File> used{ file }; // every file the kit needs, the .sfz first
    const auto include = [&] (const std::string& relative) -> std::optional<std::string> {
        const auto f = sfzDir.getChildFile (nativePath (relative));
        if (! within (f) || ! f.existsAsFile() || f.getSize() > kMaxSfz) return std::nullopt;
        used.addIfNotAlreadyThere (f);
        return f.loadFileAsString().toStdString();
    };
    const auto instrument = dp::synth::parseSfz (file.loadFileAsString().toStdString(), include);
    if (! instrument.error.empty())
    {
        out.error = notSfz;
        return out;
    }
    for (const auto& w : instrument.warnings) out.warnings.add (juce::String::fromUTF8 (w.c_str()));
    for (const auto& r : instrument.regions)
    {
        if (r.sample.empty() || r.sample[0] == '*') continue;
        const auto f = sfzDir.getChildFile (nativePath (r.sample));
        const auto name = juce::String::fromUTF8 (r.sample.c_str());
        if (! within (f))
            out.warnings.addIfNotAlreadyThere ("a sample too far from the .sfz, not played: " + name);
        else if (! dp::plug::isKitAudioFile (f))
            out.warnings.addIfNotAlreadyThere ("not an audio file, not played: " + name);
        else if (! f.existsAsFile())
            out.warnings.addIfNotAlreadyThere ("a sample that is not there, not played: " + name);
        else
            used.addIfNotAlreadyThere (f);
    }
    // The kit's own folder: the closest one holding every file it uses.
    auto root = sfzDir;
    while (root != top
           && ! std::all_of (used.begin(), used.end(), [&root] (const juce::File& f) { return f.isAChildOf (root); }))
        root = root.getParentDirectory();

    // The files are copied first, in their layout: the kit plays the copy.
    const auto library = userAssetDir ("samplekits");
    juce::String folderId;
    do { folderId = juce::String (dp::shortUuid()); } while (library.getChildFile (folderId).exists());
    const auto dest = library.getChildFile (folderId);
    for (const auto& f : used)
    {
        const auto target = dest.getChildFile (f.getRelativePathFrom (root));
        if (! target.getParentDirectory().createDirectory() || ! f.copyFileTo (target))
        {
            dest.deleteRecursively();
            out.error = NEEDS_TRANS ("The SFZ kit could not be saved in your library.");
            return out;
        }
    }
    const auto model = (folderId + "/" + file.getRelativePathFrom (root).replaceCharacter ('\\', '/')).toStdString();
    if (! dp::synth::loadSfz (model, sfzFileOf (model).getFullPathName().toStdString(),
                              dest.getFullPathName().toStdString()))
    {
        dest.deleteRecursively();
        out.error = notSfz;
        return out;
    }

    auto layout = dp::loadKitXml (embeddedXml ("full_gm_xml"));
    const auto* gm = std::get_if<dp::KitDef> (&layout);
    if (gm == nullptr)
    {
        out.error = notSfz;
        return out;
    }
    dp::KitDef kit = *gm;
    addCatalogPieces (kit, fromCatalog);
    const auto name = (fromCatalog != nullptr ? juce::String::fromUTF8 (fromCatalog->name.c_str())
                                              : file.getFileNameWithoutExtension().trim())
                          .substring (0, 60);
    kit.id = freshIdIn ("kits").toStdString();
    kit.displayName = name.toStdString();
    kit.genre = dp::kSfzGenre;
    if (fromCatalog != nullptr)
        kit.origin = {
            fromCatalog->id, fromCatalog->author, fromCatalog->licence, fromCatalog->source, fromCatalog->sha256, {}, {}
        };
    kit.origin.file = name.toStdString(); // the kit picker's sub-menu
    if (fromCatalog != nullptr) kit.origin.map = dp::catalogMapText (*fromCatalog); // to see it change
    std::vector<std::pair<dp::Piece, int>> voicedKeys;
    // A sound on one key of the kit (its controllers set), saved as a patch: its id, "" when the key is silent.
    const auto sfzPatch = [&] (dp::Piece piece, int key, const std::map<int, int>& cc,
                               const std::string& suffix) -> std::string {
        if (key < 0 || dp::synth::sfzHit (model, key, cc) == nullptr) return {};
        dp::PatchDef patch;
        patch.id = freshPatchId().toStdString();
        patch.displayName =
            (name + " " + juce::String (std::string (dp::toString (piece)) + suffix)).substring (0, 60).toStdString();
        patch.engine = dp::EngineKind::Sfz;
        patch.model = model;
        patch.category = categoryOfPiece (piece);
        patch.origin = dp::PatchOrigin::Imported;
        if (fromCatalog != nullptr) patch.license = fromCatalog->licence;
        patch.params = { { "key", (float) key } };
        for (const auto& [n, v] : cc) patch.params.emplace_back ("cc" + std::to_string (n), (float) v);
        return writeUserPatch (patch, true) ? patch.id : std::string();
    };
    for (auto& pad : kit.pieces)
    {
        pad.voicePatch.clear();
        int key = (int) pad.gmNote;
        if (fromCatalog != nullptr)
            for (const auto& [piece, k] : fromCatalog->keys)
                if (piece == pad.piece) key = k;
        std::map<int, int> cc; // the controllers the key plays with (the hi-hat's opening)
        if (fromCatalog != nullptr)
            for (const auto& c : fromCatalog->controllers)
                if (c.piece == pad.piece) cc[c.cc] = c.value;
        pad.voicePatch = sfzPatch (pad.piece, key, cc, {});
        if (pad.voicePatch.empty()) continue;
        if (fromCatalog != nullptr)
            for (const auto& [piece, label] : fromCatalog->labels)
                if (piece == pad.piece) pad.label = label;
        voicedKeys.emplace_back (pad.piece, key);
        // Its brush and mallet strokes on keys of their own: MIDI out on that key, the internal sound from it.
        // shortcut: no controller on an articulation's key; add one when a kit needs it.
        if (fromCatalog != nullptr)
            for (const auto& a : fromCatalog->articulations)
                if (a.piece == pad.piece)
                    if (auto id = sfzPatch (pad.piece, a.key, {}, " " + std::string (dp::toString (a.articulation)));
                        ! id.empty())
                        pad.articulations.push_back ({ a.articulation, (std::uint8_t) a.key, std::move (id) });
    }
    for (const auto& p : dp::synth::sfzProblems (model))
        out.warnings.addIfNotAlreadyThere (juce::String::fromUTF8 (p.c_str()));
    kit.pieces.erase (std::remove_if (kit.pieces.begin(), kit.pieces.end(),
                                      [] (const dp::KitPiece& p) { return p.voicePatch.empty(); }),
                      kit.pieces.end());
    if (kit.pieces.empty())
    {
        dest.deleteRecursively();
        out.error = NEEDS_TRANS ("This SFZ kit has no sound on the General MIDI drum keys.");
        return out;
    }
    kit.chokeGroups = sfzChokeGroups (instrument.regions, voicedKeys);
    dp::sanitizeKit (kit);
    if (fromCatalog != nullptr && fromCatalog->percussion) kit.kind = dp::KitKind::PercussionOnly;
    const auto stem = juce::File::createLegalFileName (name);
    auto target =
        userAssetDir ("kits").getNonexistentChildFile (stem.isEmpty() ? juce::String (kit.id) : stem, ".xml", false);
    target.getParentDirectory().createDirectory();
    if (! writeUserFile (target, dp::kitToXml (kit)))
    {
        out.error = NEEDS_TRANS ("The SFZ kit could not be saved in your library.");
        return out;
    }
    out.kitIds.add (juce::String (kit.id));
    out.kitNames.add (name);
    saveCatalogVariants (kit, fromCatalog, out.kitIds, out.kitNames);
    return out;
}

int DrumPersonaProcessor::refreshCatalogKitMap (const dp::CatalogKit& from)
{
    int refreshed = 0;
    for (const auto& e : *assetList ("kits"))
    {
        auto r = dp::loadKitXml (e.xml);
        const auto* found = std::get_if<dp::KitDef> (&r);
        const auto file = userFileForId (e.id, "kits");
        if (found == nullptr || found->origin.catalogId != from.id || found->origin.sha256 != from.sha256
            || ! file.existsAsFile())
            continue;
        dp::KitDef kit = *found;
        // The sound its pads play (the library's copy of the file, its preset): the new pads' too.
        std::optional<dp::PatchDef> ref;
        for (const auto& pad : kit.pieces)
            if (auto p = loadPatchById (juce::String (pad.voicePatch));
                p && (p->engine == dp::EngineKind::SoundFont || p->engine == dp::EngineKind::Sfz))
            {
                ref = *p;
                break;
            }
        if (! ref) continue;
        if (ref->engine == dp::EngineKind::SoundFont && ! dp::synth::soundFontLoaded (ref->model))
            dp::synth::loadSoundFont (ref->model,
                                      soundFontFileOf (juce::String (ref->model)).getFullPathName().toStdString());
        else if (ref->engine == dp::EngineKind::Sfz && dp::synth::sfzInstrument (ref->model) == nullptr)
            dp::synth::loadSfz (ref->model, sfzFileOf (ref->model).getFullPathName().toStdString(),
                                sfzFolderOf (ref->model).getFullPathName().toStdString());
        const auto paramOf = [&ref] (const char* name) {
            for (const auto& [n, v] : ref->params)
                if (n == name) return (int) v;
            return 0;
        };
        /** A sound on one key of the same file, saved as a patch: its id, "" when the key is silent. */
        const auto patchFor = [&] (dp::Piece piece, int key, const std::map<int, int>& cc, const std::string& suffix) {
            const bool sf2 = ref->engine == dp::EngineKind::SoundFont;
            if (key < 0
                || (sf2 ? dp::synth::soundFontHit (ref->model, paramOf ("bank"), paramOf ("preset"), key)
                        : dp::synth::sfzHit (ref->model, key, cc))
                    == nullptr)
                return std::string();
            dp::PatchDef patch = *ref; // its engine, file, preset and licence
            patch.id = freshPatchId().toStdString();
            patch.displayName = (juce::String::fromUTF8 (kit.displayName.c_str()) + " "
                                 + juce::String (std::string (dp::toString (piece)) + suffix))
                                    .substring (0, 60)
                                    .toStdString();
            patch.category = categoryOfPiece (piece);
            patch.params.clear();
            if (sf2) patch.params = { { "bank", (float) paramOf ("bank") }, { "preset", (float) paramOf ("preset") } };
            patch.params.emplace_back ("key", (float) key);
            for (const auto& [n, v] : cc) patch.params.emplace_back ("cc" + std::to_string (n), (float) v);
            return writeUserPatch (patch, true) ? patch.id : std::string();
        };
        // Only what the new map adds, on pads the user has not decided about: a pad present, muted,
        // redirected or taken out (an entry of the old map) is left as it is.
        const auto added = dp::catalogMapAdded (from, kit.origin.map);
        std::vector<dp::KitPiece> pads;                               // the new pads, with their sound
        std::vector<std::pair<dp::Piece, dp::KitArticulation>> strokes; // the new strokes, for their pads
        for (const auto& [piece, key] : added.keys)
        {
            std::map<int, int> cc;
            for (const auto& c : added.controllers)
                if (c.piece == piece) cc[c.cc] = c.value;
            dp::KitPiece pad (piece, dp::gmNote (piece));
            pad.voicePatch = patchFor (piece, key, cc, {});
            if (pad.voicePatch.empty()) continue;
            for (const auto& [p, label] : added.labels)
                if (p == piece) pad.label = label;
            pads.push_back (std::move (pad));
        }
        for (const auto& a : added.articulations)
            if (auto id = patchFor (a.piece, a.key, {}, " " + std::string (dp::toString (a.articulation)));
                ! id.empty())
                strokes.push_back ({ a.piece, { a.articulation, (std::uint8_t) a.key, std::move (id) } });
        const auto addTo = [&pads, &strokes] (dp::KitDef& k) {
            for (const auto& pad : pads)
            {
                const bool routed = std::any_of (k.routes.begin(), k.routes.end(),
                                                 [&pad] (const dp::PadRoute& rt) { return rt.piece == pad.piece; });
                if (dp::findKitPiece (k, pad.piece) == nullptr && ! routed) k.pieces.push_back (pad);
            }
            for (const auto& [piece, stroke] : strokes)
                for (auto& pad : k.pieces)
                    if (pad.piece == piece && dp::findKitArticulation (k, piece, stroke.articulation) == nullptr)
                        pad.articulations.push_back (stroke);
        };
        addTo (kit);
        kit.origin.map = dp::catalogMapText (from);
        dp::sanitizeKit (kit);
        if (! writeUserFile (file, dp::kitToXml (kit))) continue;
        ++refreshed;
        for (auto& L : layers_)
            if (juce::String (kit.id) == L.loadedKit) // playing: the new pads join the project's retouches
            {
                auto eff = effectiveKit (L);
                addTo (eff);
                eff.origin = kit.origin;
                L.baseKit_ = kit;
                publishKit (L, eff);
            }
    }
    return refreshed;
}

int DrumPersonaProcessor::uninstallCatalogKit (const std::string& catalogId)
{
    if (catalogId.empty()) return 0;
    // The kits made from it, their sounds, and the SoundFont files and SFZ folders those sounds play.
    juce::StringArray kits, patches;
    std::set<std::string> fonts, sfzFolders;
    // Each user folder read once, by id: asking userFileForId per pad read every sound file once
    // per pad (730 sounds by 500 pads froze the window, beachball on uninstall).
    const auto userFiles = [] (const char* category) {
        std::map<juce::String, juce::File> out;
        if (auto dir = userAssetDir (category); dir.isDirectory())
            for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.xml"))
                if (auto id = assetIdAs (readUserFile (f), category); id.isNotEmpty()) out.emplace (id, f);
        return out;
    };
    const auto kitFiles = userFiles ("kits");
    const auto patchFiles = userFiles ("patches");
    std::map<juce::String, std::string> patchXml; // every patch's text, user files first
    for (const auto& e : *assetList ("patches")) patchXml.emplace (e.id, e.xml);
    for (const auto& e : *assetList ("kits"))
    {
        auto r = dp::loadKitXml (e.xml);
        const auto* k = std::get_if<dp::KitDef> (&r);
        if (k == nullptr || k->origin.catalogId != catalogId || kitFiles.count (e.id) == 0) continue;
        kits.add (e.id);
        std::vector<std::string> ids; // each pad's sound, and its brush and mallet sounds
        for (const auto& pad : k->pieces)
        {
            ids.push_back (pad.voicePatch);
            for (const auto& a : pad.articulations) ids.push_back (a.voicePatch);
        }
        for (const auto& id : ids)
        {
            const auto x = patchXml.find (juce::String (id));
            if (x == patchXml.end()) continue;
            auto pr = dp::loadPatchXml (x->second);
            const auto* p = std::get_if<dp::PatchDef> (&pr);
            if (p != nullptr && (p->engine == dp::EngineKind::SoundFont || p->engine == dp::EngineKind::Sfz)
                && patchFiles.count (juce::String (p->id)) > 0)
            {
                patches.addIfNotAlreadyThere (juce::String (p->id));
                (p->engine == dp::EngineKind::SoundFont ? fonts : sfzFolders)
                    .insert (p->engine == dp::EngineKind::SoundFont
                                 ? p->model
                                 : sfzFolderOf (p->model).getFileName().toStdString());
            }
        }
    }
    const auto userRoot = dataRoot().getFullPathName().toStdString(); // the one trash is under the data folder
    int removed = 0;
    for (const auto& id : kits)
        if (deleteUserKit (id)) ++removed;
    for (const auto& id : patches) dp::trash (userRoot, patchFiles.at (id).getFullPathName().toStdString());
    // A file another sound still plays (a kit made by hand from the same file) stays.
    for (const auto& e : *assetList ("patches"))
        if (auto r = dp::loadPatchXml (e.xml); auto* p = std::get_if<dp::PatchDef> (&r))
        {
            if (p->engine == dp::EngineKind::SoundFont) fonts.erase (p->model);
            if (p->engine == dp::EngineKind::Sfz) sfzFolders.erase (sfzFolderOf (p->model).getFileName().toStdString());
        }
    for (const auto& font : fonts)
        if (const auto f = soundFontFileOf (juce::String (font)); f.existsAsFile())
            dp::trash (userRoot, f.getFullPathName().toStdString());
    for (const auto& folder : sfzFolders)
        if (const auto d = userAssetDir ("samplekits").getChildFile (juce::String::fromUTF8 (folder.c_str()));
            folder.size() > 0 && d.isDirectory())
            dp::trash (userRoot, d.getFullPathName().toStdString());
    if (removed > 0)
        edited().kitRevision_.fetch_add (1, std::memory_order_relaxed); // the kit picker lists them no more
    return removed;
}

std::vector<dp::InstalledCatalogKit> DrumPersonaProcessor::installedCatalogKits()
{
    std::vector<dp::InstalledCatalogKit> out;
    for (const auto& e : *assetList ("kits"))
    {
        auto r = dp::loadKitXml (e.xml);
        if (const auto* k = std::get_if<dp::KitDef> (&r); k != nullptr && ! k->origin.catalogId.empty())
            out.push_back ({ k->origin.catalogId, k->origin.sha256, k->origin.map });
    }
    return out;
}

std::vector<DrumPersonaProcessor::PatchEntry> DrumPersonaProcessor::patchList()
{
    std::vector<PatchEntry> out;
    for (const auto& e : *assetList ("patches"))
    {
        auto r = dp::loadPatchXml (e.xml);
        if (auto* p = std::get_if<dp::PatchDef> (&r))
            out.push_back ({ e.id, juce::String::fromUTF8 (p->displayName.c_str()), p->category });
    }
    std::sort (out.begin(), out.end(),
               [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name, false) < 0; });
    return out;
}

std::vector<std::pair<juce::String, juce::StringArray>>
DrumPersonaProcessor::patchGroups (std::map<juce::String, juce::String>& names)
{
    static const std::pair<dp::PatchCategory, const char*> kinds[] = {
        { dp::PatchCategory::Kick, NEEDS_TRANS ("Kicks") },
        { dp::PatchCategory::Snare, NEEDS_TRANS ("Snares") },
        { dp::PatchCategory::HiHat, NEEDS_TRANS ("Hi-hats") },
        { dp::PatchCategory::Tom, NEEDS_TRANS ("Toms") },
        { dp::PatchCategory::Cymbal, NEEDS_TRANS ("Cymbals") },
        { dp::PatchCategory::Percussion, NEEDS_TRANS ("Percussion") },
        { dp::PatchCategory::Other, NEEDS_TRANS ("Other sounds") },
    };
    const auto list = patchList();
    std::vector<std::pair<juce::String, juce::StringArray>> groups;
    for (const auto& [kind, title] : kinds)
    {
        juce::StringArray ids;
        for (const auto& e : list)
            if (e.category == kind)
            {
                ids.add (e.id);
                names[e.id] = e.name;
            }
        if (! ids.isEmpty()) groups.emplace_back (title, ids);
    }
    return groups;
}
