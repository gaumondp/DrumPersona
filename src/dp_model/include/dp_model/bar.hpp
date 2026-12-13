// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Composed output: Event (one strike) and Bar (the memoized arrangement unit).

#include "dp_model/domain.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace dp
{

// Where a note comes from, for the Bar Lab to show: the groove, the drummer's accents, the fill
// (its crash landing on the next bar too), or the user's edit. No playing rule reads it.
enum class NoteOrigin : std::uint8_t
{
    Groove,
    Accent,
    Fill,
    Edit
};

// One composed strike at a bar-grid tick.
struct Event
{
    std::uint16_t tick{ 0 };
    Limb limb{};
    Piece piece{};
    std::uint8_t velocity{ 0 };
    Articulation articulation{ Articulation::Single };
    float microTimingMs{ 0.0f }; // signed feel offset
    std::uint8_t priority{ 0 };
    NoteOrigin origin{ NoteOrigin::Groove };
};

// A composed bar. Groove, accents and fill are merged into `groove`
// (playback plays `groove` + `locked`); separate aspect layers (the bar editor) are a v2 model change.
struct Bar
{
    std::vector<Event> groove;
    std::vector<Event> locked;
    std::uint64_t seed{ 0 }; // stored so replay is identical
    bool isFill{ false };    // the worker swapped this bar's groove for a fill
    // The crash this bar's fill resolves on, played on the NEXT bar's downbeat (the worker lands it).
    std::optional<Event> landing;
    bool frozen{ false }; // a locked part's bar: it plays its frozen notes, no crash lands on it
};

} // namespace dp
