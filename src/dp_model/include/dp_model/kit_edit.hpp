// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Editing a kit (the kit editor's model). A kit is the set of pads that play
// (KitDef::pieces, each with its MIDI note and an optional label) plus the
// routes of the pieces that do not: muted, or redirected to another pad.
// A piece with neither is "absent": the engine finds an automatic stand-in for
// it. Every operation here keeps that consistent, so the
// UI cannot build a kit that points at a pad that is not there.
//
// Pure model, no JUCE.

#include "dp_model/def.hpp"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace dp
{

enum class PadState
{
    Active,   // the pad plays
    Auto,     // not in the kit, no route: the engine uses a stand-in
    Muted,    // not in the kit; its hits are dropped
    Redirect  // not in the kit; its hits go to another pad
};

inline constexpr std::size_t kMaxPadLabel = 40;

/**
 * @param kit the kit.
 * @param p a piece.
 * @return the pad of `p`, or nullptr when it is not played.
 */
const KitPiece* findKitPiece (const KitDef& kit, Piece p);

/**
 * @param kit the kit.
 * @param p a piece.
 * @param a an articulation (Brush, Mallet).
 * @return the pad's own note and sound for that stroke, or nullptr when the kit does not sound it apart.
 */
const KitArticulation* findKitArticulation (const KitDef& kit, Piece p, Articulation a);

/**
 * @param kit the kit.
 * @return the pieces the kit plays.
 */
std::set<Piece> kitActivePieces (const KitDef& kit);

/**
 * @param kit the kit.
 * @param p a piece.
 * @return how `p` is handled by the kit.
 */
PadState padState (const KitDef& kit, Piece p);

/**
 * @param kit the kit.
 * @param p a piece.
 * @return the pad its hits go to, when `p` is redirected.
 */
std::optional<Piece> padRedirectTarget (const KitDef& kit, Piece p);

/**
 * Make `p` play, on its General MIDI note. Clears its route.
 * @return the pieces freed from a route (always empty: a new target breaks nothing).
 */
std::vector<Piece> activatePad (KitDef& kit, Piece p);

/**
 * Take `p` out of the kit: its hits get the engine's automatic stand-in.
 * @return the redirected pieces that pointed at `p`; they are back to Auto.
 */
std::vector<Piece> removePad (KitDef& kit, Piece p);

/**
 * Take `p` out of the kit and silence it.
 * @return the redirected pieces that pointed at `p`; they are back to Auto.
 */
std::vector<Piece> mutePad (KitDef& kit, Piece p);

/**
 * Take `from` out of the kit and send its hits to `to`.
 * @param reset out: the redirected pieces that pointed at `from`, back to Auto.
 * @return false (nothing changed) when `to` is not played or is `from` itself.
 */
bool redirectPad (KitDef& kit, Piece from, Piece to, std::vector<Piece>& reset);

/**
 * Change the MIDI note an active pad sends (clamped to 0..127). Ignored when
 * the pad is not played.
 */
void setPadNote (KitDef& kit, Piece p, int note);

/**
 * Give an active pad a label (cut to kMaxPadLabel bytes; "" = its own name).
 * Ignored when the pad is not played.
 */
void setPadLabel (KitDef& kit, Piece p, std::string label);

/**
 * Start a choke group with one piece (it cuts nothing until a second piece joins, or it cuts itself).
 * @param kit the kit.
 * @param first the group's first piece.
 * @return the new group's index, or nothing when the kit has kMaxKitChokeGroups already.
 */
std::optional<std::size_t> addChokeGroup (KitDef& kit, Piece first);

/**
 * Put a piece in a choke group or take it out. Ignored for a group that does not exist.
 * @param kit the kit.
 * @param group the group's index.
 * @param p the piece.
 * @param member true to put it in (once), false to take it out.
 */
void setChokeMember (KitDef& kit, std::size_t group, Piece p, bool member);

/**
 * Make a piece one of the pads that cut a group (KitChokeGroup::cutBy) or not. With no cutter
 * left, any pad of the group cuts the others again. Ignored for a group that does not exist.
 * @param kit the kit.
 * @param group the group's index.
 * @param p the piece.
 * @param cutter true to make it a cutter (once), false to take it out.
 */
void setChokeCutter (KitDef& kit, std::size_t group, Piece p, bool cutter);

/**
 * @param kit the kit.
 * @param p a piece.
 * @return the indexes of the choke groups that hold `p`, in order.
 */
std::vector<std::size_t> chokeGroupsOf (const KitDef& kit, Piece p);

/**
 * How long a sound the group cuts takes to fade (clamped to kMinChokeFadeMs..kMaxChokeFadeMs).
 * Ignored for a group that does not exist.
 */
void setChokeFade (KitDef& kit, std::size_t group, float fadeMs);

/** Whether a hit of the group's pieces cuts its own piece's last hit. Ignored for a group that does not exist. */
void setChokeCutsItself (KitDef& kit, std::size_t group, bool cutsItself);

/** Delete a choke group (the later ones move down by one). Ignored for a group that does not exist. */
void removeChokeGroup (KitDef& kit, std::size_t group);

/**
 * Repair a kit loaded from a file or a project: one pad per piece, notes in
 * range, labels cut, and only the routes that can work (not on an active pad,
 * once per piece, a redirect to an active pad other than itself). A choke group
 * names each piece once and fades within kMinChokeFadeMs..kMaxChokeFadeMs; an
 * empty one is dropped, and at most kMaxKitChokeGroups are kept.
 * @return the pieces whose route was dropped.
 */
std::vector<Piece> sanitizeKit (KitDef& kit);

/**
 * Whether two kits sound the same: same pads (piece, note, label), routes and
 * choke groups, whatever their id, name or order. Used for the "modified" mark.
 */
bool sameKitContent (const KitDef& a, const KitDef& b);
// shortcut: voices are not compared; compare them when a patch editor can change one (T7c).

/** Picker group titles that are not genres. A kit is filed by what it is, not by its file's format. */
inline constexpr const char* kDrumSamplesKitGroup = "Drum samples"; // kits made from a .sf2 or .sfz file
inline constexpr const char* kPercussionSamplesKitGroup = "Percussion samples"; // those holding only percussion
inline constexpr const char* kUserKitGroup = "My kits";                         // the other user kits
inline constexpr const char* kMidiOnlyKitGroup = "MIDI only";
/** The genre an imported .sf2 kit carries. */
inline constexpr const char* kSoundFontGenre = "SoundFont";
/** The genre an imported .sfz kit carries. */
inline constexpr const char* kSfzGenre = "SFZ";
/** Between a group title and its sub-group's ("SoundFont (.sf2)" + this + the file's name): the
    picker shows a sub-menu in the sub-menu. A control character, so no name contains it. */
inline constexpr const char* kKitSubGroupSeparator = "\x1f";

/** A kit as the picker sees it. `kit` is borrowed for the call. */
struct KitEntry
{
    std::string id;
    const KitDef* kit{};
    bool isUser{ false };
};

/** One sub-menu of the kit picker. */
struct KitGroup
{
    std::string title;
    std::vector<std::string> ids; // in the order the caller gave
};

/**
 * The kit picker's sub-menus: the kits made from a sample file (SoundFont or SFZ), drums then
 * percussion only, one sub-menu per file (by its name); the shipped sound kits by genre
 * (alphabetical: FM); the user's other kits (My kits); the MIDI-only kits. A group with no kit is
 * left out.
 * @param entries the kits, in the order each group keeps.
 * @return the groups, in the picker's order.
 */
std::vector<KitGroup> groupKits (const std::vector<KitEntry>& entries);

/**
 * The XML of a kit (the inverse of loadKitXml).
 */
std::string kitToXml (const KitDef& kit);

} // namespace dp
