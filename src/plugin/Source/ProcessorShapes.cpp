// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Song shapes (the parts of a song with its style and drummer) and what the Song wizard creates.

#include "PluginProcessor.h"
#include "ProcessorInternal.h"

using namespace dp::plug;

namespace
{
/** @return <data>/shapes.xml, the shapes this computer picked last and starred. */
juce::File shapePicksFile() { return dataRoot().getChildFile ("shapes.xml"); }

/** @return a shape's name, for sorting. */
juce::String shapeNameOf (const juce::String& id)
{
    const auto s = DrumPersonaProcessor::loadShape (id);
    return s ? juce::String::fromUTF8 (s->name.c_str()) : id;
}
} // namespace

std::optional<dp::SongShape> DrumPersonaProcessor::loadShape (const juce::String& id)
{
    auto r = dp::loadSongShapeXml (assetXml (id, "shapes"));
    if (auto* s = std::get_if<dp::SongShape> (&r)) return *s;
    return std::nullopt;
}

bool DrumPersonaProcessor::isShippedShape (const juce::String& id)
{ return ! userFileForId (id, "shapes").existsAsFile(); }

juce::StringArray DrumPersonaProcessor::shapeIds()
{
    // Yours first, then the examples; each group by name.
    juce::StringArray yours, examples;
    for (const auto& id : assetIds ("shapes")) (isShippedShape (id) ? examples : yours).add (id);
    yours = sortedByLabel (yours, &shapeNameOf);
    examples = sortedByLabel (examples, &shapeNameOf);
    yours.addArray (examples);
    return yours;
}

juce::String DrumPersonaProcessor::saveShape (dp::SongShape s)
{
    if (! s.id.empty() && isShippedShape (juce::String (s.id))) s.id.clear(); // an example stays as shipped
    if (s.id.empty()) s.id = freshIdIn ("shapes").toStdString();
    const std::string xml = dp::songShapeToXml (s);
    if (! dp::withinSizeLimit (xml.size())) return {};
    auto dir = userAssetDir ("shapes");
    dir.createDirectory();
    // Overwrite the file already carrying this id (whatever its name), else <id>.xml.
    auto target = userFileForId (juce::String (s.id), "shapes");
    if (target == juce::File()) target = dir.getChildFile (juce::String (s.id) + ".xml");
    return writeUserFile (target, xml) ? juce::String (s.id) : juce::String();
}

bool DrumPersonaProcessor::renameShape (const juce::String& id, const juce::String& name)
{
    if (isShippedShape (id) || name.trim().isEmpty()) return false;
    auto s = loadShape (id);
    if (! s) return false;
    s->name = name.trim().toStdString();
    return saveShape (*s) == id;
}

bool DrumPersonaProcessor::deleteShape (const juce::String& id)
{
    const auto f = userFileForId (id, "shapes");
    if (! f.existsAsFile()) return false; // never an example
    return dp::trash (dataRoot().getFullPathName().toStdString(), f.getFullPathName().toStdString()).has_value();
}

dp::ShapePicks DrumPersonaProcessor::shapePicks()
{
    const auto f = shapePicksFile();
    if (! f.existsAsFile()) return {};
    return dp::loadShapePicksXml (readUserFile (f)).value_or (dp::ShapePicks{});
}

void DrumPersonaProcessor::setShapePicks (const dp::ShapePicks& p)
{
    dataRoot().createDirectory();
    writeUserFile (shapePicksFile(), dp::shapePicksToXml (p));
}

bool DrumPersonaProcessor::applyWizard (const WizardChoice& c)
{
    rememberParts (c.replace ? TRANS ("Song wizard: the song replaced.")
                             : TRANS ("Song wizard: parts added at the end."));
    // Undo brings back the style and the drummer too.
    undoHistory_.back().styleBefore = loadedStyle;
    undoHistory_.back().drummerBefore = drums().loadedPersona;
    auto built = dp::structureFromShape (c.shape, c.links);
    if (c.replace)
        structure_ = std::move (built);
    else
    {
        // Added at the end: each new part follows the first part of its kind, old ones included.
        for (const auto& p : built.parts())
        {
            auto part = p;
            part.linkedTo = -1;
            structure_.add (part);
            if (c.links != dp::ShapeLinks::Independent) structure_.autoLinkByKind (structure_.size() - 1);
        }
    }
    sealParts();
    restructure (true);
    publishTriggers();
    // The song's style and drummer: the parts are in place first, so they play them at once.
    if (c.style.isNotEmpty() && c.style != loadedStyle) setStyle (c.style);
    if (c.drummer.isNotEmpty() && c.drummer != drums().loadedPersona) setPersona (c.drummer);
    // The shape used last, for the next time the wizard opens.
    if (! c.shape.id.empty())
    {
        auto picks = shapePicks();
        picks.lastUsed = c.shape.id;
        setShapePicks (picks);
    }
    return true;
}

double DrumPersonaProcessor::lastQuartersPerBar (const juce::String& styleId) const
{
    auto [num, den] = style_.timeSignature;
    if (const auto sig = lastSig_.load (std::memory_order_relaxed); sig != 0)
    {
        num = sig >> 8; // the host's meter, once it has played: the song plays in it
        den = sig & 0xFF;
    }
    else if (styleId.isNotEmpty() && styleId != loadedStyle)
    {
        auto r = dp::loadStyleXml (assetXml (styleId, "styles"));
        if (const auto* s = std::get_if<dp::StyleDef> (&r)) std::tie (num, den) = s->timeSignature;
    }
    return den > 0 ? num * 4.0 / den : 4.0;
}
