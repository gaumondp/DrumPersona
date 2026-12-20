// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginProcessor.h"
#include "ProcessorInternal.h"

#include "dp_model/io.hpp"

#include <algorithm>
#include <variant>

// Styles built from a step grid: the working style a project carries, its sending to a part and its
// writing in the user's library. Split out of PluginProcessor.cpp for file size.
using namespace dp::plug;

namespace
{
/** @return the grid's name for a message. */
juce::String gridName (std::uint16_t subdivision)
{ return subdivision == 12 ? TRANS ("triplets") : TRANS ("straight sixteenths"); }

/** @return why a grid is no style (translated). */
juce::String gridErrorText (dp::GridError e)
{
    switch (e)
    {
        case dp::GridError::Silent:       return TRANS ("The grid has no note, so there is no style to write.");
        case dp::GridError::None:
        case dp::GridError::BadMeter:
        case dp::GridError::WrongLength:
        case dp::GridError::DuplicateRow: break;
    }
    return TRANS ("The grid does not fit its time signature.");
}

// The Grid drummer's id (frozen in its file): a quantised machine, no feel, no fills, no accents.
constexpr const char* kGridPersonaId = "3rssqg75";

/** @return whether another style than `exceptId` carries `name` (case apart). */
bool styleNameTaken (const juce::String& name, const juce::String& exceptId)
{
    for (const auto& id : assetIds ("styles"))
    {
        if (id == exceptId) continue;
        auto r = dp::loadStyleXml (assetXml (id, "styles"));
        if (auto* s = std::get_if<dp::StyleDef> (&r);
            s != nullptr && juce::String (s->displayName).equalsIgnoreCase (name))
            return true;
    }
    return false;
}
} // namespace

DrumPersonaProcessor::StyleImport DrumPersonaProcessor::workingStyleFromGrid (const dp::StyleGrid& grid,
                                                                              const juce::String& name,
                                                                              const juce::String& suggestedPersona)
{
    const auto id = freshIdIn ("styles");
    const auto shown = name.trim().isEmpty() ? TRANS ("New style") : name.trim();
    std::vector<std::string> personas;
    if (suggestedPersona.isNotEmpty()) personas.push_back (suggestedPersona.toStdString());
    const auto made = dp::styleFromGrid (grid, id.toStdString(), shown.toStdString(), personas);
    if (made.error != dp::GridError::None) return { {}, gridErrorText (made.error) };
    setWorkingStyle (id, dp::styleToXml (made.style));
    return { id, {} };
}

juce::String DrumPersonaProcessor::startGridLoop (const dp::StyleGrid& grid, double bpm, const juce::String& personaId)
{
    if (! (bpm >= 20.0 && bpm <= 400.0)) return TRANS ("The tempo must be between 20 and 400.");
    const auto made = dp::styleFromGrid (grid, "gridloop", "Grid loop", {});
    if (made.error != dp::GridError::None) return gridErrorText (made.error);
    const auto persona = loadPersonaDef (personaId.isEmpty() ? juce::String (kGridPersonaId) : personaId);
    if (! persona) return TRANS ("No such drummer.");

    // One bar, the grid as the drummer plays it at full power; the audio thread loops it.
    GridLoop loop;
    loop.bar = dp::composeBar (made.style, *persona, 1.0f, 1u);
    loop.bpm = bpm;
    loop.ticksPerBar = dp::gridSteps (grid.timeSignature, grid.subdivision);
    loop.sigNum = grid.timeSignature.first;
    loop.sigDen = grid.timeSignature.second;
    loop.serial = ++gridLoopSerial_;
    gridLoop_.publish (std::make_shared<const GridLoop> (std::move (loop)));
    gridLoopOn_.store (true, std::memory_order_release);
    return {};
}

bool DrumPersonaProcessor::scheduleGridLoop (int numSamples, juce::MidiBuffer& midi) noexcept
{
    if (! gridLoopOn_.load (std::memory_order_acquire))
    {
        if (gridRunning_)
        {
            gridRunning_ = false;
            nextPpq_ = -1.0e9; // the host's transport starts over: its next play is a start
        }
        return false;
    }
    auto& drums = layers_[(std::size_t) LayerId::Drums];
    const GridLoopSnapshot::RealtimeRead loop (gridLoop_);
    const KitSnapshot::RealtimeRead kit (drums.kit_);
    const BridgeSnapshot::RealtimeRead bridge (drums.bridge_);
    if (! loop || ! kit || ! bridge) return true; // on, but nothing to play yet: the song stays silent
    if (gridSeen_ != loop->serial) // a new grid: from its first bar
    {
        gridSeen_ = loop->serial;
        gridPpq_ = 0.0;
        gridRunning_ = false;
    }
    const double quartersPerBar = (double) loop->sigNum * 4.0 / (double) loop->sigDen;
    const double samplesPerQuarter = 60.0 / loop->bpm * sampleRate_;
    dp::BlockWindow w;
    w.ppqStart = gridPpq_;
    w.ppqEnd = gridPpq_ + (double) numSamples / samplesPerQuarter;
    w.samplesPerQuarter = samplesPerQuarter;
    w.msPerQuarter = 60000.0 / loop->bpm;
    w.ticksPerQuarter = (double) loop->ticksPerBar / quartersPerBar;
    w.ticksPerBar = loop->ticksPerBar;
    w.numSamples = numSamples;
    w.continuous = gridRunning_;
    if (layerHeard (LayerId::Drums)) // muted: the clock runs, nothing sounds
        dp::forEachHitInBlock (
            w, [&loop] (std::uint64_t) { return &loop->bar; }, // the same bar, on every pass
            [&] (const dp::Event& ev, int sampleOffset) {
                emitHit (drums, ev, sampleOffset, numSamples, *kit, *bridge, midi);
            });
    gridPpq_ = w.ppqEnd;
    gridRunning_ = true;
    return true;
}

DrumPersonaProcessor::StyleImport DrumPersonaProcessor::sendStyleToPart (const juce::String& id, std::size_t partIndex)
{
    if (structure_.at (partIndex) == nullptr) return { {}, TRANS ("No such part.") };
    auto r = dp::loadStyleXml (assetXml (id, "styles"));
    const auto* s = std::get_if<dp::StyleDef> (&r);
    if (s == nullptr) return { {}, TRANS ("No such style.") };
    if (! dp::sameGrid (*s, style_)) // a song has one grid: as the worker, a style on another is not played
        return { {},
                 fillIn (TRANS ("The song plays in %1 and this grid is in %2: write it as a style to use it in "
                                "another song."),
                         { gridName (style_.subdivision), gridName (s->subdivision) }) };
    setPartStyleOverride (partIndex, id);
    return { id,
             fillIn (TRANS ("Style '%1' sent to part %2."),
                     { juce::String::fromUTF8 (s->displayName.c_str()), juce::String ((int) partIndex + 1) }) };
}

DrumPersonaProcessor::StyleImport DrumPersonaProcessor::writeWorkingStyle (const juce::String& id,
                                                                           const juce::String& name)
{
    if (! isWorkingStyle (id)) return { {}, TRANS ("No such style.") };
    auto r = dp::loadStyleXml (workingStyleXml (id));
    auto* loaded = std::get_if<dp::StyleDef> (&r);
    if (loaded == nullptr) return { {}, TRANS ("No such style.") };
    dp::StyleDef style = *loaded;

    const auto wanted = name.trim().isEmpty() ? juce::String::fromUTF8 (style.displayName.c_str()) : name.trim();
    auto unique = wanted;
    for (int n = 2; styleNameTaken (unique, id); ++n) unique = wanted + " " + juce::String (n); // never two of a name
    style.displayName = unique.toStdString();

    auto dir = userAssetDir ("styles");
    dir.createDirectory();
    const auto stem =
        juce::File::createLegalFileName (unique).isEmpty() ? id : juce::File::createLegalFileName (unique);
    auto out = dir.getChildFile (stem + ".xml");
    for (int n = 2; out.existsAsFile(); ++n) out = dir.getChildFile (stem + "-" + juce::String (n) + ".xml");
    if (! writeUserFile (out, dp::styleToXml (style))) return { {}, TRANS ("Could not write the style file.") };
    dropWorkingStyle (id); // the file carries the id now
    return { id, fillIn (TRANS ("Style '%1' written. It is in the Style list."), { unique }) };
}

juce::String DrumPersonaProcessor::workingStylesInUse() const
{
    juce::StringArray ids;
    ids.add (loadedStyle);
    for (std::size_t i = 0; i < structure_.size(); ++i)
        if (const auto* part = structure_.at (i); part != nullptr && ! part->styleOverride.empty())
            ids.addIfNotAlreadyThere (juce::String (part->styleOverride));
    juce::XmlElement root ("WorkStyles");
    for (const auto& id : ids)
        if (isWorkingStyle (id))
            if (auto* e = root.createNewChildElement ("Style"))
            {
                e->setAttribute ("id", id);
                e->addTextElement (juce::String::fromUTF8 (workingStyleXml (id).c_str()));
            }
    return root.getNumChildElements() > 0 ? root.toString (juce::XmlElement::TextFormat().singleLine())
                                          : juce::String();
}

void DrumPersonaProcessor::restoreWorkingStyles (const juce::String& saved)
{
    if (saved.isEmpty()) return;
    const auto root = juce::parseXML (saved);
    if (root == nullptr || ! root->hasTagName ("WorkStyles")) return;
    for (const auto* e : root->getChildWithTagNameIterator ("Style"))
    {
        const auto id = e->getStringAttribute ("id");
        const auto xml = e->getAllSubText().toStdString();
        if (id.isEmpty() || xml.empty() || ! assetXml (id, "styles").empty()) continue; // the library has it
        // Only a style that reads, with the id it was saved under.
        auto r = dp::loadStyleXml (xml);
        const auto* s = std::get_if<dp::StyleDef> (&r);
        if (s != nullptr && juce::String (s->id) == id) setWorkingStyle (id, xml);
    }
}
