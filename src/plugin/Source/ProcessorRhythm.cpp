// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginProcessor.h"
#include "ProcessorInternal.h"

#include "dp_compose/compose.hpp"
#include "dp_model/io.hpp"

// The rhythm visualizer's data (message thread), split out of PluginProcessor.cpp.
using namespace dp::plug;

DrumPersonaProcessor::RhythmFrame DrumPersonaProcessor::rhythmFrame (double leadSeconds)
{
    RhythmFrame f;
    // Where the playhead will be when this frame is on the screen: moved on from the last block by
    // the clock (smooth, not half a block late), plus the lead; possibly already in the next bar.
    const auto clock = playClock_.read();
    const auto at = dp::positionAt (clock, (double) juce::Time::getMillisecondCounterHiRes() * 0.001, leadSeconds);
    const std::uint64_t shownBar = clock.bar == 0 ? currentBar_.load (std::memory_order_relaxed) : at.bar;

    // The pads: only recomputed when the kit, a style or the structure changes.
    // shortcut: the key is a short string built each frame (a few microseconds for a dozen
    // parts); a structure revision counter would skip it, if a song of hundreds of parts shows up.
    bool secondKickSnare = false;
    std::string key = std::to_string (kitRevision()) + '|' + style_.id + '|' + edited().persona_.id;
    key += editedLayer() == LayerId::Percussion ? "|perc" : "|drums"; // it shows the edited layer
    for (std::size_t i = 0; i < structure_.size(); ++i)
    {
        key += '|' + structure_.resolveStyleOverride (i);
        key += '/' + structure_.resolvePersonaOverride (i);
        secondKickSnare = secondKickSnare || structure_.parts()[i].secondKickSnare;
    }
    key += secondKickSnare ? "|2" : "|1";
    if (key != rhythmKey_)
    {
        std::vector<dp::StyleDef> styles{ style_ };
        for (std::size_t i = 0; i < structure_.size(); ++i)
            if (const auto id = structure_.resolveStyleOverride (i); ! id.empty())
            {
                // As the worker: a style on another grid is ignored, so it adds no pad.
                auto r = dp::loadStyleXml (assetXml (juce::String (id), "styles"));
                if (auto* s = std::get_if<dp::StyleDef> (&r); s != nullptr && dp::sameGrid (*s, style_))
                    styles.push_back (*s);
            }
        dp::KitDef kit;
        if (const auto k = edited().kit_.load())
            kit = *k;
        else // no kit: every piece plays
            for (int p = 0; p < dp::kNumPieces; ++p) kit.pieces.push_back ({ (dp::Piece) p, 0 });
        bool percussionist = edited().persona_.percussionist;
        for (std::size_t i = 0; i < structure_.size() && ! percussionist; ++i)
            if (! structure_.resolvePersonaOverride (i).empty()) percussionist = personaFor (i).percussionist;
        rhythmPads_ = dp::visiblePads (styles, kit, secondKickSnare, percussionist);
        rhythmKey_ = key;
    }

    // The signature: the host's once it has played, else the style's.
    const std::uint32_t grid = styleGrid_.load (std::memory_order_relaxed);
    std::uint8_t num = (std::uint8_t) (grid >> 24), den = (std::uint8_t) (grid >> 16);
    const auto sub = (std::uint16_t) grid;
    const std::uint16_t sig = lastSig_.load (std::memory_order_relaxed);
    if (sig != 0)
    {
        num = (std::uint8_t) (sig >> 8);
        den = (std::uint8_t) (sig & 0xFF);
    }
    std::uint16_t ticksPerBar = 0;
    if (const auto ts = dp::TimeSignature::make (num, den))
        ticksPerBar = ts->ticksPerBar (dp::playbackSubdivision (sub, num, den)).value_or (0);

    dp::Bar empty;
    const dp::Bar* bar = &empty;
    const auto cache = edited().worker_ ? edited().worker_->currentCache() : nullptr;
    if (sig != 0 && cache != nullptr)
        if (const auto* b = cache->bar (shownBar))
        {
            bar = b;
            f.hasBar = true;
        }
    f.view = dp::buildBarView (*bar, num, den, ticksPerBar, style_.beatGrouping ? &*style_.beatGrouping : nullptr,
                               rhythmPads_);
    // Playing = the audio thread says so AND blocks still arrive (a host that stops
    // processing an idle instrument leaves playing_ true; 300 ms is far over any block).
    const auto blocks = blockCount_.load (std::memory_order_relaxed);
    const auto now = juce::Time::getMillisecondCounter();
    if (blocks != rhythmSeenBlocks_)
    {
        rhythmSeenBlocks_ = blocks;
        rhythmSeenAtMs_ = now;
    }
    f.playing = playing_.load (std::memory_order_relaxed) && now - rhythmSeenAtMs_ < 300;
    f.phase = (float) at.phase;
    return f;
}
