// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// An output layout: where one layer's pads play among the plug-in's 16 stereo outputs (and on which
// MIDI channel), and the effects of each output. An asset (assets-xml/layouts), one per layer; the
// pads' level, pan and reverb send stay the project's pad mix.

#include "dp_model/domain.hpp"
#include "dp_model/io.hpp"

#include <optional>
#include <string>
#include <vector>

namespace dp
{
/** How many stereo outputs the plug-in has. */
inline constexpr int kNumOutputs = 16;

/** What a layout routes by: a kind of piece. */
enum class PieceFamily
{
    Kick,
    Snare,
    Toms,
    HiHat,
    Cymbals,
    HandDrums,  // the four hand drums and the General MIDI ones (congas, bongo, timbale)
    Percussion, // the eight percussions and the General MIDI ones (shakers, bells, claves...)
    Other
};

/**
 * @param p a piece.
 * @return its family.
 */
PieceFamily pieceFamilyOf (Piece p) noexcept;

/** The reverb an output has (the engine's types, in its order). */
enum class LayoutReverb
{
    Plate,
    Room,
    Hall,
    Gated
};

/** One output: its name and effects, its pads' MIDI channel. */
struct LayoutOutput
{
    int number{ 1 }; // 1..16, counted from the layer's first output
    std::string name;
    float volumeDb{ 0.0f };   // -30..+6
    float compressor{ 0.0f }; // 0 = off .. 1 = strong
    LayoutReverb reverbType{ LayoutReverb::Room };
    float reverbSize{ 0.4f };
    float reverbLevel{ 0.0f }; // 0: no reverb on this output
    float room{ 1.0f };        // how much of its pads' shared sends reaches the shared reverb, 0..1
    int midiChannel{ 0 };      // 1..16; 0: the layer's
};

/** A line of routing: a family, or one piece (which wins over its family). */
struct LayoutRoute
{
    std::optional<PieceFamily> family;
    std::optional<Piece> piece;
    int output{ 1 };
    float shared{ 0.0f }; // into the shared reverb, 0..1
};

/** The reverb every output's pads send to, its return on one output. */
struct SharedReverbDef
{
    LayoutReverb type{ LayoutReverb::Room };
    float size{ 0.6f };
    float level{ 1.0f };
    int output{ 1 };
};

struct OutputLayoutDef
{
    std::uint32_t schemaVersion{ 1 };
    std::string id, displayName, description;
    std::string layer;                // "Drums", "Percussion", or empty: either
    std::vector<std::string> forKits; // catalogue kit ids it is made for (a star in the picker)
    std::vector<LayoutOutput> outputs;
    std::optional<SharedReverbDef> shared;
    std::vector<LayoutRoute> routes;
};

/** Where a pad plays, resolved for a layer. */
struct OutputRoute
{
    int output{ 0 };      // 0-based, 0..kNumOutputs - 1
    float shared{ 0.0f }; // its send into the shared reverb, its output's room applied
    int midiChannel{ 0 }; // 1..16; 0: the layer's
};

/**
 * A layout output number on the plug-in's outputs.
 * @param number 1..16 in the layout.
 * @param firstOutput the layer's first output, 1..16.
 * @return 0-based, held in 0..kNumOutputs - 1.
 */
int absoluteOutput (int number, int firstOutput) noexcept;

/**
 * @param l a layout.
 * @param number an output number of it.
 * @return that output, or nullptr when the layout does not name it.
 */
const LayoutOutput* layoutOutput (const OutputLayoutDef& l, int number) noexcept;

/**
 * Where a pad plays: its own line, else its family's, else Other's, else output 1.
 * @param l the layout.
 * @param p the pad.
 * @param firstOutput the layer's first output, 1..16.
 * @return its output, shared send and MIDI channel.
 */
OutputRoute routeOf (const OutputLayoutDef& l, Piece p, int firstOutput) noexcept;

/**
 * Give a pad its own line on an output (a retouch), keeping its shared send.
 * @param l the layout.
 * @param p the pad.
 * @param number the output, 1..16.
 */
void setPadOutput (OutputLayoutDef& l, Piece p, int number);

/**
 * @param l the layout.
 * @param p the pad.
 * @return its send into the shared reverb, 0..1, before its output's room.
 */
float padShared (const OutputLayoutDef& l, Piece p) noexcept;

/**
 * Give a pad its own line with that shared send (a retouch), on the output it played on.
 * @param l the layout.
 * @param p the pad.
 * @param shared 0..1.
 */
void setPadShared (OutputLayoutDef& l, Piece p, float shared);

/** @return the layout with no line: every pad on output 1 (the default). */
OutputLayoutDef allOnOneLayout();

LoadResult<OutputLayoutDef> loadOutputLayoutXml (const std::string& xml);
/**
 * @param l a layout.
 * @return its XML, which loadOutputLayoutXml reads back as it was.
 */
std::string outputLayoutToXml (const OutputLayoutDef& l);

/** @return the family's name in a file ("Kick", "HiHat"...). */
const char* toString (PieceFamily f) noexcept;
const char* toString (LayoutReverb r) noexcept;
} // namespace dp
