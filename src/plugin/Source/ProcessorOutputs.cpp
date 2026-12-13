// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The outputs: an output layout per layer (assets-xml/layouts), resolved for the audio thread.

#include "PluginProcessor.h"
#include "ProcessorInternal.h"

#include "dp_model/io.hpp"
#include "dp_model/robust.hpp"

using namespace dp::plug;

juce::StringArray DrumPersonaProcessor::layoutIds()
{ return sortedByLabel (assetIds ("layouts"), &DrumPersonaProcessor::layoutLabel); }

std::optional<dp::OutputLayoutDef> DrumPersonaProcessor::loadLayout (const juce::String& id)
{
    auto r = dp::loadOutputLayoutXml (assetXml (id, "layouts"));
    if (auto* l = std::get_if<dp::OutputLayoutDef> (&r)) return std::move (*l);
    return std::nullopt;
}

juce::String DrumPersonaProcessor::layoutLabel (const juce::String& id)
{
    const auto l = loadLayout (id);
    return l && ! l->displayName.empty() ? juce::String (l->displayName) : id;
}

bool DrumPersonaProcessor::isUserLayout (const juce::String& id)
{ return id.isNotEmpty() && userFileForId (id, "layouts").existsAsFile(); }

void DrumPersonaProcessor::setLayerLayout (LayerId id, const juce::String& layoutId)
{
    auto& L = layer (id);
    const auto l = layoutId.isEmpty() ? std::nullopt : loadLayout (layoutId);
    L.baseLayout_ = l ? *l : dp::allOnOneLayout(); // none, or not found: every pad on output 1
    L.loadedLayout = l ? juce::String (l->id) : juce::String();
    L.missingLayout_ = {};
    L.layout_ = L.baseLayout_; // a new layout starts without retouches
    publishLayout (L);
}

bool DrumPersonaProcessor::layoutModified (LayerId id) const
{
    const auto& L = layer (id);
    return dp::outputLayoutToXml (L.layout_) != dp::outputLayoutToXml (L.baseLayout_);
}

void DrumPersonaProcessor::editLayout (LayerId id, const std::function<void (dp::OutputLayoutDef&)>& edit)
{
    auto& L = layer (id);
    edit (L.layout_);
    // What a file would give: the same limits wherever the retouch comes from.
    if (auto r = dp::loadOutputLayoutXml (dp::outputLayoutToXml (L.layout_));
        auto* l = std::get_if<dp::OutputLayoutDef> (&r))
        L.layout_ = std::move (*l);
    publishLayout (L);
}

void DrumPersonaProcessor::revertLayout (LayerId id)
{
    auto& L = layer (id);
    L.layout_ = L.baseLayout_;
    publishLayout (L);
}

juce::String DrumPersonaProcessor::saveLayoutAsNew (LayerId id, const juce::String& name)
{
    const auto shown = name.trim().substring (0, 60);
    if (shown.isEmpty()) return {};
    auto& L = layer (id);
    auto l = L.layout_;
    l.id = freshIdIn ("layouts").toStdString(); // never a shipped layout's: it can not be overwritten
    l.displayName = shown.toStdString();
    const auto xml = dp::outputLayoutToXml (l);
    if (! dp::withinSizeLimit (xml.size())) return {};
    auto dir = userAssetDir ("layouts");
    dir.createDirectory();
    auto stem = juce::File::createLegalFileName (shown);
    if (stem.isEmpty()) stem = juce::String (l.id);
    const auto target = dir.getNonexistentChildFile (stem, ".xml", false);
    if (! dp::isSafeRelative (target.getFileName().toStdString()) || ! writeUserFile (target, xml)) return {};
    L.baseLayout_ = L.layout_ = l; // the saved layout is now the loaded one, with no retouches left
    L.loadedLayout = juce::String (l.id);
    L.missingLayout_ = {};
    publishLayout (L);
    return L.loadedLayout;
}

bool DrumPersonaProcessor::saveLayout (LayerId id)
{
    auto& L = layer (id);
    const auto file = userFileForId (L.loadedLayout, "layouts");
    if (L.loadedLayout.isEmpty() || ! file.existsAsFile()) return false; // only a user layout is overwritten
    const auto xml = dp::outputLayoutToXml (L.layout_);
    if (! dp::withinSizeLimit (xml.size()) || ! writeUserFile (file, xml)) return false;
    L.baseLayout_ = L.layout_;
    return true;
}

bool DrumPersonaProcessor::deleteLayout (const juce::String& layoutId)
{
    const auto file = userFileForId (layoutId, "layouts");
    if (layoutId.isEmpty() || ! file.existsAsFile()) return false; // a shipped layout has no file to remove
    if (! dp::trash (dataRoot().getFullPathName().toStdString(), file.getFullPathName().toStdString()).has_value())
        return false;
    for (const auto id : { LayerId::Drums, LayerId::Percussion })
        if (layer (id).loadedLayout == layoutId) setLayerLayout (id, {});
    return true;
}

void DrumPersonaProcessor::setFirstOutput (LayerId id, int output)
{
    auto& L = layer (id);
    L.firstOutput_.store (juce::jlimit (1, dp::kNumOutputs, output), std::memory_order_relaxed);
    publishLayout (L);
}

void DrumPersonaProcessor::publishLayout (Layer& L)
{
    auto r = std::make_shared<Layer::Routing>();
    const int first = L.firstOutput_.load (std::memory_order_relaxed);
    for (int p = 0; p < dp::kNumPieces; ++p)
    {
        const auto route = dp::routeOf (L.layout_, static_cast<dp::Piece> (p), first);
        const auto k = static_cast<std::size_t> (p);
        r->output[k] = (std::uint8_t) route.output;
        r->shared[k] = route.shared;
        r->midiChannel[k] = (std::uint8_t) route.midiChannel;
    }
    for (const auto& o : L.layout_.outputs)
    {
        const auto k = static_cast<std::size_t> (dp::absoluteOutput (o.number, first));
        r->named[k] = true;
        r->outputs[k] = o;
    }
    if (const auto& s = L.layout_.shared)
    {
        r->room.on = true;
        r->room.type = (dp::synth::ReverbType) s->type; // the same types, in the same order
        r->room.size = s->size;
        r->room.level = s->level;
        r->room.output = dp::absoluteOutput (s->output, first);
    }
    L.routing_.publish (std::move (r));
}
