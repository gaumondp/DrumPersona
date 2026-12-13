// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_engine/bridge.hpp"

#include <algorithm>

namespace dp
{

std::optional<std::uint8_t> kitNote (const KitDef& kit, Piece piece)
{
    for (const auto& kp : kit.pieces)
        if (kp.piece == piece) return kp.gmNote;
    return std::nullopt;
}

std::optional<std::uint8_t> kitNote (const KitDef& kit, Piece piece, Articulation art) noexcept
{
    for (const auto& kp : kit.pieces)
        if (kp.piece == piece)
        {
            for (const auto& a : kp.articulations)
                if (a.articulation == art) return a.note;
            return kp.gmNote;
        }
    return std::nullopt;
}

std::uint8_t bridgeNote (const BridgeDef& bridge, std::uint8_t gmNote)
{
    auto it = bridge.noteMap.find (gmNote);
    return it == bridge.noteMap.end() ? gmNote : it->second;
}

std::optional<std::uint8_t> hatOpenness (Piece p) noexcept
{
    switch (p)
    {
        case Piece::PedalHat:    return std::uint8_t{ 0 };
        case Piece::ClosedHat:   return std::uint8_t{ 32 };
        case Piece::HalfOpenHat: return std::uint8_t{ 70 };
        case Piece::OpenHat:     return std::uint8_t{ 110 };
        default:                 return std::nullopt;
    }
}

namespace
{
std::optional<Piece> pieceOfGm (const KitDef& kit, std::uint8_t n)
{
    for (const auto& kp : kit.pieces)
        if (kp.gmNote == n) return kp.piece;
    return std::nullopt;
}

// Shorten a note so a later same-group onset cuts it (NoteOff choke strategy).
void applyChoke (std::vector<NoteEvent>& notes, const KitDef& kit, const BridgeDef& bridge)
{
    if (bridge.chokeStrategy.kind != ChokeStrategy::Kind::NoteOff) return;

    auto groupOf = [&] (std::uint8_t note) -> std::optional<std::size_t> {
        // Reverse the bridge note back to a GM note, then to a piece.
        std::uint8_t gm = note;
        for (const auto& [k, v] : bridge.noteMap)
            if (v == note)
            {
                gm = k;
                break;
            }
        auto piece = pieceOfGm (kit, gm);
        if (! piece) return std::nullopt;
        for (std::size_t i = 0; i < bridge.chokeGroups.size(); ++i)
            if (std::find (bridge.chokeGroups[i].begin(), bridge.chokeGroups[i].end(), *piece)
                != bridge.chokeGroups[i].end())
                return i;
        return std::nullopt;
    };

    std::vector<std::optional<std::size_t>> grp (notes.size());
    for (std::size_t i = 0; i < notes.size(); ++i) grp[i] = groupOf (notes[i].note);

    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        if (! grp[i]) continue;
        std::uint32_t end = notes[i].tick + notes[i].duration;
        for (std::size_t j = 0; j < notes.size(); ++j)
        {
            if (j == i || grp[j] != grp[i]) continue;
            if (notes[j].tick > notes[i].tick && notes[j].tick < end) end = notes[j].tick;
        }
        notes[i].duration = std::max<std::uint32_t> (1, end - notes[i].tick);
    }
}
} // namespace

std::vector<NoteEvent> renderBar (const Bar& bar, const KitDef& kit, const BridgeDef& bridge,
                                  std::uint32_t barStartTick, std::uint16_t ticksPerBar, std::uint32_t midiTicksPerBar)
{
    std::vector<NoteEvent> out;
    const std::uint16_t tpb = std::max<std::uint16_t> (ticksPerBar, 1);
    const std::uint8_t channel = bridge.channel > 0 ? static_cast<std::uint8_t> (bridge.channel - 1) : 0;

    auto emit = [&] (const std::vector<Event>& evs) {
        for (const auto& ev : evs)
        {
            auto gm = kitNote (kit, ev.piece, ev.articulation);
            if (! gm) continue; // piece not in kit -> dropped
            const std::uint8_t target = bridgeNote (bridge, *gm);
            const std::uint32_t at = barStartTick + static_cast<std::uint32_t> (ev.tick) * midiTicksPerBar / tpb;
            NoteEvent n;
            n.tick = at;
            n.channel = channel;
            n.note = target;
            n.velocity = std::max<std::uint8_t> (1, ev.velocity);
            n.duration = kHitDurationTicks;
            out.push_back (n);
        }
    };

    emit (bar.groove);
    emit (bar.locked);

    applyChoke (out, kit, bridge);
    std::stable_sort (out.begin(), out.end(), [] (const NoteEvent& a, const NoteEvent& b) { return a.tick < b.tick; });
    return out;
}

} // namespace dp
