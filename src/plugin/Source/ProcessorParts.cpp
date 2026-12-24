// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginProcessor.h"
#include "ProcessorInternal.h"

#include "dp_compose/compose.hpp"
#include "dp_model/io.hpp"
#include <algorithm>
#include <map>

// Song-structure part editing + per-part resolution + worker publishing, split
// out of PluginProcessor.cpp for file size. Same class, same behaviour.
using namespace dp::plug;

// Run `edit` on the head of part i's link group (linked parts share every
// setting), then hand the new structure to the worker so playback follows.
template <class Edit> void DrumPersonaProcessor::editHead (std::size_t i, Edit&& edit)
{
    if (auto* p = structure_.at (structure_.groupHead (i)))
    {
        edit (*p);
        restructure();
    }
}

// The drummer in effect for part i: its persona override, else the global one.
dp::PersonaDef DrumPersonaProcessor::drummerInPart (std::size_t i) const
{ return dp::withPartMoods (personaFor (i), editedSongView(), i, edited().songMood_.toStdString()); }

dp::SongStructure DrumPersonaProcessor::editedSongView() const
{ return editedLayer_ == LayerId::Percussion ? percussionStructure() : structure_; }

dp::PersonaDef DrumPersonaProcessor::personaFor (std::size_t i) const
{
    // The edited layer's: the part's percussionist while the dock edits the percussion.
    if (auto id = editedSongView().resolvePersonaOverride (i); ! id.empty())
    {
        auto r = dp::loadPersonaXml (assetXml (juce::String (id), "personas"));
        if (auto* o = std::get_if<dp::PersonaDef> (&r)) return *o;
    }
    return edited().persona_;
}


void DrumPersonaProcessor::editBarNotes (LayerId id, const juce::String& what,
                                         const std::function<void (dp::BarEdits&)>& change)
{
    auto& notes = layer (id).barEdits_;
    BarNotesEdit step{ id, notes, {}, what };
    change (notes);
    if (notes == step.before) return; // nothing changed: nothing to take back
    step.after = notes;
    barUndo_.push_back (std::move (step));
    if (barUndo_.size() > kMaxBarUndo) barUndo_.erase (barUndo_.begin());
    barRedo_.clear();
    publishBarNotes (id);
}

void DrumPersonaProcessor::undoBarNotes()
{
    if (barUndo_.empty()) return;
    auto step = std::move (barUndo_.back());
    barUndo_.pop_back();
    layer (step.layer).barEdits_ = step.before;
    publishBarNotes (step.layer);
    barRedo_.push_back (std::move (step));
}

void DrumPersonaProcessor::redoBarNotes()
{
    if (barRedo_.empty()) return;
    auto step = std::move (barRedo_.back());
    barRedo_.pop_back();
    layer (step.layer).barEdits_ = step.after;
    publishBarNotes (step.layer);
    barUndo_.push_back (std::move (step));
}

namespace
{
/** A part's number as the user reads it (1-based). */
juce::String partNumber (std::size_t i) { return juce::String ((int) i + 1); }
} // namespace

void DrumPersonaProcessor::addPart (dp::SectionKind kind)
{
    rememberParts (TRANS ("Part %1 added.").replace ("%1", partNumber (structure_.size())));
    auto part = makePart (dp::SectionKind::Generic, 4, 1);
    dp::retypePart (part, kind); // the kind's starting values (an Interlude in half time...)
    part.sameNotes = newPartLink_ == NewPartLink::SameNotes;
    structure_.add (part);
    // Unless the project wants independent parts, the new part follows the first earlier part of
    // its kind (same-kind parts move as one group); the user can unlink it.
    if (newPartLink_ != NewPartLink::Independent) structure_.autoLinkByKind (structure_.size() - 1);
    sealParts();
    restructure();
    publishTriggers();
}

void DrumPersonaProcessor::removePart (std::size_t i)
{
    if (i >= structure_.size()) return;
    rememberParts (TRANS ("Part %1 removed.").replace ("%1", partNumber (i)));
    structure_.removePart (i); // links follow their parts
    sealParts();
    restructure();
    publishTriggers(); // the parts after it start earlier
}

void DrumPersonaProcessor::movePart (std::size_t i, int dir)
{
    const long j = (long) i + (dir < 0 ? -1 : 1);
    if (i >= structure_.size() || j < 0 || j >= (long) structure_.size()) return;
    rememberParts (TRANS ("Part %1 moved to place %2.")
                       .replace ("%1", partNumber (i))
                       .replace ("%2", partNumber ((std::size_t) j)));
    structure_.movePart (i, dir); // links follow their parts
    sealParts();
    restructure();
    publishTriggers();
}

void DrumPersonaProcessor::setPartKind (std::size_t i, dp::SectionKind kind)
{
    if (auto* p = structure_.at (i))
    {
        if (p->kind != kind)
        {
            rememberParts (TRANS ("Part %1 changed kind.").replace ("%1", partNumber (i)));
            // The new kind's starting values, where the user left the old kind's as they were;
            // a locked part keeps its length and its notes.
            if (p->locked)
                p->kind = kind;
            else
                dp::retypePart (*p, kind);
            // The group is keyed by kind: the parts that followed this one and are of another
            // kind now leave (keeping what they played), then this part joins the first earlier
            // part of its new kind (or no group), and inherits its settings.
            structure_.releaseFollowers (i);
            structure_.autoLinkByKind (i);
            sealParts();
        }
        restructure();
        publishTriggers(); // its length may have changed: the parts after it move
    }
}

void DrumPersonaProcessor::newPartTake (std::size_t i, bool wholeGroup)
{
    const auto* p = structure_.at (i);
    if (p == nullptr) return;
    const auto head = structure_.groupHead (i);
    std::vector<std::size_t> parts;
    for (std::size_t j = 0; j < structure_.size(); ++j)
        if (j == i || (wholeGroup && structure_.groupHead (j) == head)) parts.push_back (j);
    // A locked part keeps its notes; a copy follows its lead's takes.
    const auto takes = [this] (std::size_t j) {
        const auto& q = *structure_.at (j);
        return ! q.locked && ! (q.sameNotes && q.linkedTo >= 0);
    };
    parts.erase (std::remove_if (parts.begin(), parts.end(), [&] (std::size_t j) { return ! takes (j); }), parts.end());
    if (parts.empty()) return;
    rememberParts ((wholeGroup ? TRANS ("Part %1 and its linked parts: a new take.") : TRANS ("Part %1: a new take."))
                       .replace ("%1", partNumber (i)));
    const auto now = juce::Time::currentTimeMillis() / 1000;
    for (const auto j : parts) dp::newTake (*structure_.at (j), now);
    sealParts();
    restructure();
}

void DrumPersonaProcessor::choosePartTake (std::size_t i, std::uint32_t take)
{
    auto* p = structure_.at (i);
    if (p == nullptr || p->locked || p->take == take) return;
    const auto list = dp::takesOf (*p);
    const auto it = std::find_if (list.begin(), list.end(), [take] (const dp::Take& t) { return t.take == take; });
    if (it == list.end()) return;
    rememberParts (TRANS ("Part %1: take %2.")
                       .replace ("%1", partNumber (i))
                       .replace ("%2", juce::String ((int) (it - list.begin()) + 1)));
    dp::chooseTake (*p, take);
    sealParts();
    restructure();
}

juce::String DrumPersonaProcessor::timeLabel (std::int64_t when)
{
    const juce::Time t (when * 1000);
    const auto now = juce::Time::getCurrentTime();
    const bool today = t.getYear() == now.getYear() && t.getDayOfYear() == now.getDayOfYear();
    return t.formatted (today ? "%H:%M:%S" : "%Y-%m-%d %H:%M:%S");
}

void DrumPersonaProcessor::setPartSameNotes (std::size_t i, bool on)
{
    auto* p = structure_.at (i);
    if (p == nullptr || p->locked || p->linkedTo < 0 || p->sameNotes == on) return;
    rememberParts (
        (on ? TRANS ("Part %1 now plays the notes of part %2.") : TRANS ("Part %1 plays its own notes again."))
            .replace ("%1", partNumber (i))
            .replace ("%2", partNumber (structure_.groupHead (i))));
    p->sameNotes = on;
    sealParts();
    restructure();
}

bool DrumPersonaProcessor::undoPartsTo (std::size_t k)
{
    if (! canUndoParts() || k >= undoHistory_.size()) return false;
    structure_ = std::move (undoHistory_[k].before);
    // The first edit taken back that changed the style or the drummer gives them back.
    juce::String style, drummer;
    for (std::size_t j = k; j < undoHistory_.size(); ++j)
    {
        if (style.isEmpty()) style = undoHistory_[j].styleBefore;
        if (drummer.isEmpty()) drummer = undoHistory_[j].drummerBefore;
    }
    undoHistory_.erase (undoHistory_.begin() + (long) k, undoHistory_.end());
    sealParts(); // the edits before k stay: the song is the one they led to
    restructure (true);
    publishTriggers();
    if (style.isNotEmpty() && style != loadedStyle) setStyle (style);
    if (drummer.isNotEmpty() && drummer != drums().loadedPersona) setPersona (drummer);
    return true;
}

bool DrumPersonaProcessor::setPartLocked (std::size_t i, bool locked)
{
    auto* p = structure_.at (i);
    if (p == nullptr || ! drums().worker_) return false;
    if (locked)
    {
        // Freeze what the part plays now: the playback params, the host meter.
        const auto ctx = playbackContext (120.0);
        if (! ctx) return false;
        auto frozen = drums().worker_->composePartForLock (i, ctx->params);
        if (frozen.empty()) return false;
        p->frozen = std::move (frozen);
        p->locked = true;
    }
    else
    {
        p->locked = false;
        p->frozen.clear();
    }
    restructure();
    return true;
}

void DrumPersonaProcessor::setPartSecondKickSnare (std::size_t i, bool on)
{
    if (auto* p = structure_.at (i))
    {
        p->secondKickSnare = on;
        restructure();
    }
}

std::vector<DrumPersonaProcessor::MoodChoice> DrumPersonaProcessor::moodChoices (const dp::PersonaDef& pe)
{
    std::vector<MoodChoice> out;
    for (const auto& m : pe.moods)
        if (! m.section)
            out.push_back (
                { juce::String::fromUTF8 (m.id.c_str()), juce::translate (juce::String::fromUTF8 (m.name.c_str())) });
    return out;
}

void DrumPersonaProcessor::setSongMood (const juce::String& id) { setLayerSongMood (LayerId::Drums, id); }

void DrumPersonaProcessor::setLayerSongMood (LayerId id, const juce::String& mood)
{
    auto& L = layer (id);
    L.songMood_ = mood;
    if (L.worker_) L.worker_->setSongMood (mood.toStdString());
}

void DrumPersonaProcessor::setPartMood (std::size_t i, const juce::String& id)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return; // a lock keeps the part's notes
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        h->moodOverride = id.toStdString();
        restructure();
    }
}

void DrumPersonaProcessor::setPartSectionMood (std::size_t i, bool on)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return; // a lock keeps the part's notes
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        h->sectionMood = on;
        restructure();
    }
}

void DrumPersonaProcessor::setPartHalfTime (std::size_t i, bool on)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return; // a lock keeps the part's notes
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        h->halfTime = on;
        restructure();
    }
}

void DrumPersonaProcessor::setPartPhrase (std::size_t i, std::uint8_t num, std::uint8_t den)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return; // a lock keeps the part's notes
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        h->phrase =
            num > 0 ? std::pair<std::uint8_t, std::uint8_t>{ num, den } : std::pair<std::uint8_t, std::uint8_t>{};
        restructure();
    }
}

void DrumPersonaProcessor::setPartPhraseLimbs (std::size_t i, dp::PhraseLimbs limbs)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return; // a lock keeps the part's notes
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        h->phraseLimbs = limbs;
        restructure();
    }
}

void DrumPersonaProcessor::setPartPowerOffset (std::size_t i, float offset)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return; // a lock keeps the part's notes
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        h->powerOffset = juce::jlimit (-0.5f, 0.5f, offset);
        restructure();
    }
}

void DrumPersonaProcessor::setPartPowerEnd (std::size_t i, float end)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return; // a lock keeps the part's notes
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        end = juce::jlimit (-0.5f, 0.5f, end);
        // The slider steps by 1 %: within half a step of the start is no ramp.
        if (std::abs (end - h->powerOffset) < 0.005f)
            h->powerOffsetEnd.reset();
        else
            h->powerOffsetEnd = end;
        restructure();
    }
}

void DrumPersonaProcessor::setPartBars (std::size_t i, int bars)
{
    if (auto* p = structure_.at (i); p != nullptr && ! p->locked) // a lock keeps the part's length
    {
        p->bars = (std::uint16_t) juce::jlimit (1, 64, bars);
        restructure();
        publishTriggers(); // the later parts' trigger bars move
    }
}

void DrumPersonaProcessor::setPartReps (std::size_t i, int reps)
{
    if (auto* p = structure_.at (i); p != nullptr && ! p->locked)
    {
        p->reps = (std::uint16_t) juce::jlimit (1, 64, reps);
        restructure();
        publishTriggers(); // the later parts' trigger bars move
    }
}

dp::StyleDef DrumPersonaProcessor::partStyle (std::size_t i) const
{
    const std::string id = structure_.resolveStyleOverride (i);
    if (! id.empty())
    {
        auto r = dp::loadStyleXml (assetXml (juce::String (id), "styles"));
        if (auto* s = std::get_if<dp::StyleDef> (&r); s && dp::sameGrid (*s, style_)) return *s; // as the worker plays
    }
    return style_;
}

void DrumPersonaProcessor::setPartStylePattern (std::size_t i, const juce::String& name)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return; // a lock keeps the part's notes
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        h->stylePattern = name.toStdString();
        restructure();
    }
}

void DrumPersonaProcessor::setPartStyleOption (std::size_t i, const juce::String& name, float amount)
{
    const auto* own = structure_.at (i);
    if (own == nullptr || own->locked) return;
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        auto& opts = h->styleOptions;
        const auto key = name.toStdString();
        opts.erase (std::remove_if (opts.begin(), opts.end(), [&] (const auto& o) { return o.first == key; }),
                    opts.end());
        if (amount > 0.0f) opts.emplace_back (key, juce::jlimit (0.0f, 1.0f, amount));
        restructure();
    }
}

juce::StringArray DrumPersonaProcessor::styleIdsOnGrid() const
{
    juce::StringArray out;
    for (const auto& id : styleIds())
    {
        auto r = dp::loadStyleXml (assetXml (id, "styles"));
        if (auto* s = std::get_if<dp::StyleDef> (&r); s && dp::sameGrid (*s, style_)) out.add (id);
    }
    return out;
}

void DrumPersonaProcessor::setPartStyleOverride (std::size_t i, const juce::String& id)
{
    if (auto* p = structure_.at (structure_.groupHead (i)))
    {
        p->styleOverride = id.toStdString();
        restructure (true);
    }
}

void DrumPersonaProcessor::setPartPercussionStyle (std::size_t i, const juce::String& id)
{
    if (auto* p = structure_.at (structure_.groupHead (i)))
    {
        p->percussionStyleOverride = id.toStdString();
        restructure (true);
    }
}

void DrumPersonaProcessor::setPartPersonaOverride (std::size_t i, const juce::String& id)
{
    if (auto* p = structure_.at (structure_.groupHead (i)))
    {
        p->personaOverride = id.toStdString();
        restructure (true);
    }
}

void DrumPersonaProcessor::publishTriggers()
{
    auto t = std::make_shared<std::vector<std::pair<int, std::uint32_t>>>();
    for (std::size_t i = 0; i < structure_.size(); ++i)
    {
        const auto* p = structure_.at (i);
        if (p && p->triggerNote >= 0)
            if (auto start = structure_.barStartOf (i)) t->push_back ({ p->triggerNote, *start });
    }
    triggers_.publish (std::shared_ptr<const Triggers> (t));
}

void DrumPersonaProcessor::setPartTrigger (std::size_t i, int note)
{
    if (auto* p = structure_.at (structure_.groupHead (i)))
    {
        p->triggerNote = juce::jlimit (-1, 127, note);
        restructure();
        publishTriggers();
    }
}

void DrumPersonaProcessor::setPartRf (std::size_t i, int mode)
{
    editHead (i, [&] (dp::Part& p) { p.repetitionFill = (std::uint8_t) juce::jlimit (0, 2, mode); });
}

void DrumPersonaProcessor::setPartTf (std::size_t i, int mode)
{
    editHead (i, [&] (dp::Part& p) { p.transitionFill = (std::uint8_t) juce::jlimit (0, 2, mode); });
}

void DrumPersonaProcessor::setPartColor (std::size_t i, const juce::String& hex)
{
    // Whole linked group shares the colour: write it on the group head.
    if (auto* h = structure_.at (structure_.groupHead (i)))
    {
        h->colorOverride = hex.toStdString();
        restructure();
    }
}

void DrumPersonaProcessor::setPartFillOverride (std::size_t i, const dp::FillDials& dials)
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    editHead (i, [&] (dp::Part& p) { (perc ? p.percussion.fillOverride : p.fillOverride) = dials; });
}

void DrumPersonaProcessor::clearPartFillOverride (std::size_t i)
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    editHead (i, [&] (dp::Part& p) { (perc ? p.percussion.fillOverride : p.fillOverride).reset(); });
}

void DrumPersonaProcessor::setPartIntroOverride (std::size_t i, std::optional<dp::IntroDials> dials)
{
    editHead (i, [&] (dp::Part& p) { p.introOverride = dials; });
}

dp::IntroDials DrumPersonaProcessor::resolvedIntroDials (std::size_t i) const
{
    // The drummer in effect for this part: its persona override, else global.
    dp::IntroDials drummerDefaults = drums().persona_.introDefaults;
    if (auto id = structure_.resolvePersonaOverride (i); ! id.empty())
    {
        auto r = dp::loadPersonaXml (assetXml (juce::String (id), "personas"));
        if (auto* pe = std::get_if<dp::PersonaDef> (&r)) drummerDefaults = pe->introDefaults;
    }
    return structure_.resolveIntroDials (i, drummerDefaults);
}

void DrumPersonaProcessor::setPartOutroOverride (std::size_t i, std::optional<dp::OutroDials> dials)
{
    editHead (i, [&] (dp::Part& p) { p.outroOverride = dials; });
}

dp::OutroDials DrumPersonaProcessor::resolvedOutroDials (std::size_t i) const
{
    dp::OutroDials drummerDefaults = drums().persona_.outroDefaults;
    if (auto id = structure_.resolvePersonaOverride (i); ! id.empty())
    {
        auto r = dp::loadPersonaXml (assetXml (juce::String (id), "personas"));
        if (auto* pe = std::get_if<dp::PersonaDef> (&r)) drummerDefaults = pe->outroDefaults;
    }
    return structure_.resolveOutroDials (i, drummerDefaults);
}

dp::FillDials DrumPersonaProcessor::resolvedFillDials (std::size_t i) const
{
    // The drummer in effect for this part, in the part's moods (a mood may change its fills).
    return editedSongView().resolveFillDials (i, drummerInPart (i).fillDefaults);
}

void DrumPersonaProcessor::setPartPocketOverride (std::size_t i, const dp::PartPocket& pk)
{
    const bool perc = editedLayer_ == LayerId::Percussion; // the dock edits that layer's
    editHead (i, [&] (dp::Part& p) { (perc ? p.percussion.pocketOverride : p.pocketOverride) = pk; });
}

void DrumPersonaProcessor::clearPartPocketOverride (std::size_t i)
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    editHead (i, [&] (dp::Part& p) { (perc ? p.percussion.pocketOverride : p.pocketOverride).reset(); });
}

dp::PartPocket DrumPersonaProcessor::resolvedPocket (std::size_t i) const
{
    if (auto pk = editedSongView().resolvePocket (i)) return *pk;
    // No override: fold the part's drummer Feel into a PartPocket so the dock
    // shows the inherited starting point. The drummer is the part's persona
    // override if any, else the global drummer.
    const dp::PersonaDef pe = drummerInPart (i); // what plays: the drummer in the part's moods
    dp::PartPocket out; // defaults 0,0,0
    for (const auto& el : pe.personality)
        if (const auto* f = std::get_if<dp::FeelElement> (&el.element))
        {
            float sum = 0.0f;
            int n = 0;
            for (const auto& kv : f->pocketMsPerPiece)
            {
                sum += kv.second;
                ++n;
            }
            out.pocketMs = n > 0 ? sum / (float) n : 0.0f;
            out.timingVary = std::clamp (f->timingStdMs / 20.0f, 0.0f, 1.0f);
            out.powerVary = std::clamp (f->powerVary, 0.0f, 1.0f);
            break;
        }
    return out;
}

void DrumPersonaProcessor::setPartGhostLayerOverride (std::size_t i, const dp::GhostLayerElement& g)
{
    editHead (i, [&] (dp::Part& p) { p.ghostLayerOverride = g; });
}

void DrumPersonaProcessor::clearPartGhostLayerOverride (std::size_t i)
{
    editHead (i, [&] (dp::Part& p) { p.ghostLayerOverride.reset(); });
}

std::optional<dp::GhostLayerElement> DrumPersonaProcessor::resolvedGhostLayer (std::size_t i) const
{
    // Part override (walking the link chain) wins.
    if (auto ov = structure_.resolveGhostLayerOverride (i)) return ov;
    // Else the part's drummer's own GhostLayer, if it has one (nullopt = none).
    const dp::PersonaDef pe = drummerInPart (i); // what plays: the drummer in the part's moods
    for (const auto& el : pe.personality)
        if (const auto* g = std::get_if<dp::GhostLayerElement> (&el.element)) return *g;
    return std::nullopt;
}

void DrumPersonaProcessor::setPartTomPatternOverride (std::size_t i, const dp::TomPatternElement& t)
{
    editHead (i, [&] (dp::Part& p) { p.tomPatternOverride = t; });
}

void DrumPersonaProcessor::clearPartTomPatternOverride (std::size_t i)
{
    editHead (i, [&] (dp::Part& p) { p.tomPatternOverride.reset(); });
}

std::optional<dp::TomPatternElement> DrumPersonaProcessor::resolvedTomPattern (std::size_t i) const
{
    if (auto ov = structure_.resolveTomPatternOverride (i)) return ov;
    const dp::PersonaDef pe = drummerInPart (i); // what plays: the drummer in the part's moods
    for (const auto& el : pe.personality)
        if (const auto* t = std::get_if<dp::TomPatternElement> (&el.element)) return *t;
    return std::nullopt;
}

void DrumPersonaProcessor::setPartZoneHat (std::size_t i, float z)
{
    editHead (i, [&] (dp::Part& p) {
        if (z == 0.0f)
            p.zoneHat.reset();
        else
            p.zoneHat = z;
    });
}

void DrumPersonaProcessor::clearPartZoneHat (std::size_t i)
{
    editHead (i, [&] (dp::Part& p) { p.zoneHat.reset(); });
}

// 0 clears an optional<float> habit (it falls back to the drummer's own).
static void setOrClear (std::optional<float>& field, float v)
{
    if (v == 0.0f)
        field.reset();
    else
        field = v;
}
void DrumPersonaProcessor::setPartFlamAmount (std::size_t i, float v)
{
    editHead (i, [&] (dp::Part& p) { setOrClear (p.flamAmount, v); });
}
void DrumPersonaProcessor::setPartCrossStickThr (std::size_t i, float v)
{
    editHead (i, [&] (dp::Part& p) { setOrClear (p.crossStickThr, v); });
}
void DrumPersonaProcessor::setPartRimshotThr (std::size_t i, float v)
{
    editHead (i, [&] (dp::Part& p) { setOrClear (p.rimshotThr, v); });
}

// Accents: the global value reaches the worker with the next block's params
// (ComposeParams::accents); a part's own value lives on the group head like
// the other habits. 0 is a real setting here (no accents), so clearing is a
// separate call, not "set 0".
void DrumPersonaProcessor::setAccents (float v) { accents_.store (juce::jlimit (0.0f, 2.0f, v)); }
void DrumPersonaProcessor::setPartAccents (std::size_t i, float v)
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    editHead (i, [&] (dp::Part& p) { (perc ? p.percussion.accents : p.accents) = juce::jlimit (0.0f, 2.0f, v); });
}
void DrumPersonaProcessor::clearPartAccents (std::size_t i)
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    editHead (i, [&] (dp::Part& p) { (perc ? p.percussion.accents : p.accents).reset(); });
}
float DrumPersonaProcessor::resolvedAccents (std::size_t i) const
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    return editedSongView().resolveAccents (i).value_or ((perc ? edited().accents_ : accents_).load());
}
void DrumPersonaProcessor::setPartSimplify (std::size_t i, float v)
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    editHead (i, [&] (dp::Part& p) { (perc ? p.percussion.simplify : p.simplify) = juce::jlimit (0.0f, 1.0f, v); });
}
void DrumPersonaProcessor::clearPartSimplify (std::size_t i)
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    editHead (i, [&] (dp::Part& p) { (perc ? p.percussion.simplify : p.simplify).reset(); });
}
float DrumPersonaProcessor::resolvedSimplify (std::size_t i) const
{
    const bool perc = editedLayer_ == LayerId::Percussion;
    return editedSongView().resolveSimplify (i).value_or ((perc ? percSimplifyParam_ : simplifyParam_)->load());
}
bool DrumPersonaProcessor::partHasSimplify (std::size_t i) const
{ return editedSongView().resolveSimplify (i).has_value(); }

// resolved*: part override (link-aware) -> else the drummer's own element value.
std::optional<float> DrumPersonaProcessor::resolvedFlamAmount (std::size_t i) const
{
    if (auto v = structure_.resolveFlamAmount (i)) return v;
    const dp::PersonaDef pe = drummerInPart (i); // what plays: the drummer in the part's moods
    for (const auto& el : pe.personality)
        if (const auto* f = std::get_if<dp::FlamElement> (&el.element)) return f->amount;
    return std::nullopt;
}
std::optional<float> DrumPersonaProcessor::resolvedCrossStickThr (std::size_t i) const
{
    if (auto v = structure_.resolveCrossStickThr (i)) return v;
    const dp::PersonaDef pe = drummerInPart (i); // what plays: the drummer in the part's moods
    for (const auto& el : pe.personality)
        if (const auto* c = std::get_if<dp::AutoCrossStickElement> (&el.element)) return c->threshold;
    return std::nullopt;
}
std::optional<float> DrumPersonaProcessor::resolvedRimshotThr (std::size_t i) const
{
    if (auto v = structure_.resolveRimshotThr (i)) return v;
    const dp::PersonaDef pe = drummerInPart (i); // what plays: the drummer in the part's moods
    for (const auto& el : pe.personality)
        if (const auto* rr = std::get_if<dp::AutoRimshotElement> (&el.element)) return rr->threshold;
    return std::nullopt;
}

void DrumPersonaProcessor::setPartLink (std::size_t i, int target)
{
    if (auto* p = structure_.at (i); p != nullptr && ! p->locked)
    {
        // Only link to an EARLIER part of the SAME type.
        const auto* tgt = structure_.at ((std::size_t) target);
        const int resolved = (target >= 0 && target < (int) i && tgt && tgt->kind == p->kind) ? target : -1;
        if (resolved == p->linkedTo) return; // nothing changes
        rememberParts (resolved >= 0 ? TRANS ("Part %1 now follows part %2; its own settings are set aside.")
                                           .replace ("%1", partNumber (i))
                                           .replace ("%2", partNumber ((std::size_t) resolved))
                                     : TRANS ("Part %1 no longer follows part %2; it keeps what it played.")
                                           .replace ("%1", partNumber (i))
                                           .replace ("%2", partNumber ((std::size_t) p->linkedTo)));
        // Unlinking: keep what the group was playing by copying the shared state
        // onto this part BEFORE cutting the link, so it becomes an independent
        // part with the same performance rather than falling back to globals.
        if (resolved < 0 && p->linkedTo >= 0) structure_.materializeFromGroup (i);
        p->linkedTo = resolved;
        sealParts();
        restructure();
    }
}


// --- Bar editor: preview + rich note edits ---------------------------------


// --- Percussion styles -------------------------------------------------------

namespace
{
/**
 * @param id a percussion style's id.
 * @return its definition (user file first, then the library), or none.
 */
std::optional<dp::PercussionStyleDef> loadPercussionStyle (const juce::String& id)
{
    if (id.isEmpty()) return std::nullopt;
    const auto r = percussionAsset (id);
    if (const auto* s = std::get_if<dp::PercussionStyleDef> (r.get())) return *s;
    return std::nullopt;
}
} // namespace

std::vector<std::pair<juce::String, juce::StringArray>> DrumPersonaProcessor::percussionStyleGroups()
{
    const AssetScanScope scope; // the folders are listed once for the whole grouping
    std::map<juce::String, juce::StringArray> byFamily;
    for (const auto& id : sortedByLabel (assetIds ("percussion"), &DrumPersonaProcessor::percussionStyleLabel))
        if (const auto s = loadPercussionStyle (id)) byFamily[juce::String (s->family)].add (id);
    return { byFamily.begin(), byFamily.end() };
}

juce::String DrumPersonaProcessor::percussionStyleLabel (const juce::String& id)
{
    if (const auto s = loadPercussionStyle (id))
        return juce::String (s->displayName) + juce::String::fromUTF8 (" \xE2\x80\x94 ") + juce::String (s->family);
    return id;
}

juce::StringArray DrumPersonaProcessor::percussionistsOf (const juce::String& id)
{
    juce::StringArray out;
    if (const auto s = loadPercussionStyle (id))
        for (const auto& p : s->suggestedPersonas) out.add (juce::String (p));
    return out;
}

void DrumPersonaProcessor::setPercussionStyle (const juce::String& id)
{
    drums().loadedPercussionStyle = id;
    publishPercussionStyle();
}

juce::String DrumPersonaProcessor::effectivePercussionStyle (const Layer& L) const
{
    // The song's: a part plays its own (setPartPercussionStyle) instead.
    // shortcut: under a global drummer the song has none, so a part's own percussionist plays
    // nothing until its part names one; give it its starred style if that surprises.
    if (! L.persona_.percussionist) return {};
    if (loadPercussionStyle (L.loadedPercussionStyle)) return L.loadedPercussionStyle;
    for (const auto& id : sortedByLabel (assetIds ("percussion"), &DrumPersonaProcessor::percussionStyleLabel))
        if (percussionistsOf (id).contains (juce::String (L.persona_.id))) return id;
    return {};
}

void DrumPersonaProcessor::publishPercussionStyle() { publishPercussionStyle (drums()); }

void DrumPersonaProcessor::publishPercussionStyle (Layer& L)
{
    L.percussionStyleDef_ = loadPercussionStyle (effectivePercussionStyle (L));
    if (L.worker_) L.worker_->setPercussionStyle (L.percussionStyleDef_);
}

void DrumPersonaProcessor::setLayerPercussionStyle (LayerId id, const juce::String& styleId)
{
    layer (id).loadedPercussionStyle = styleId;
    publishPercussionStyle (layer (id));
}
