// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The kit catalogue: drumpersona-kits-index.xml, the list of the free SoundFont kits
// DrumPersona can install (github.com/gaumondp/drumpersona-kits). A copy ships embedded;
// the online one is read only when the user asks. Both are untrusted text held to the same
// rules: an index that breaks them is refused whole, a kit that breaks them is refused alone.
// Pure model, no JUCE, no network.

#include "dp_model/def.hpp"
#include "dp_model/domain.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dp
{

/** Where every catalogue file must come from: a release asset of drumpersona-kits. */
inline constexpr const char* kCatalogUrlPrefix = "https://github.com/gaumondp/drumpersona-kits/releases/download/";
/** The largest file a catalogue kit may be. */
inline constexpr std::uint64_t kCatalogMaxSize = std::uint64_t{ 1 } << 30;

/** One kit of the catalogue: a SoundFont file and what to say about it. */
/** What a kit's file is: a SoundFont, or an SFZ kit in a .zip (its .sfz and its samples). */
enum class CatalogFormat
{
    Sf2,
    Sfz
};

/** A controller a piece's key plays with: the SFZ region it picks (the hi-hat's opening on CC64). */
struct CatalogController
{
    Piece piece{};
    int cc{ 0 }, value{ 0 };
    bool operator== (const CatalogController& o) const { return piece == o.piece && cc == o.cc && value == o.value; }
};

/** A pad's brush or mallet stroke on a key of its own (<Key piece="Snare" articulation="Brush" key="70"/>). */
struct CatalogArticulation
{
    Piece piece{};
    Articulation articulation{ Articulation::Brush };
    int key{ 0 };
    bool operator== (const CatalogArticulation& o) const
    { return piece == o.piece && articulation == o.articulation && key == o.key; }
};

/**
 * Another kit made from the same file, with no file of its own (<Variant name="Deep toms">): some
 * pads tuned (<Key piece="HighTom" tune="0.35"/>), some played on another pad (redirect="Cowbell")
 * or muted (none="true"). Installed with its kit, from the samples already there.
 */
struct CatalogVariant
{
    std::string name;                                  // 1 to 40 characters, shown after the kit's
    std::vector<std::pair<Piece, float>> tunes;        // KitPiece::tune, 0..1
    std::vector<std::pair<Piece, std::optional<Piece>>> routes; // a target: redirected; none: muted
    bool operator== (const CatalogVariant& o) const { return name == o.name && tunes == o.tunes && routes == o.routes; }
};

/** The most variants one catalogue kit may have. */
inline constexpr std::size_t kCatalogMaxVariants = 8;

struct CatalogKit
{
    std::string id;   // 8 chars, Crockford base32, never reused
    std::string name;
    CatalogFormat format{ CatalogFormat::Sf2 }; // format="sf2" (the default) or "sfz"
    std::string sfzPath;                        // an SFZ kit: its .sfz inside the archive ('/' separators)
    std::string collectionId, collectionName, author, licence, source; // the collection's
    bool originNotGuaranteed{ false };
    bool percussion{ false }; // nature="percussion" (a drum kit otherwise)
    std::string url, sha256;
    std::uint64_t size{ 0 };
    /** The pieces whose key is not the General MIDI one; a key of -1: the piece has no sound. */
    std::vector<std::pair<Piece, int>> keys;
    /** The pad names of the pieces that carry one (an instrument on a percussion slot: "Darbouka"). */
    std::vector<std::pair<Piece, std::string>> labels;
    /** The controllers a piece's key plays with (<Key ... cc64="60">: a half-open hat), in the index's order. */
    std::vector<CatalogController> controllers;
    /** The pads' brush and mallet strokes on keys of their own, in the index's order. */
    std::vector<CatalogArticulation> articulations;
    /** The (bank, preset) of the file that become kits, in this order; empty: every drum preset. */
    std::vector<std::pair<int, int>> presets;
    /** The pieces the kit plays (pieces="Kick Snare ...", measured by dp_kit_build); empty: not said. */
    std::vector<Piece> pieces;
    /** The style families it suits (families="Rock 70s|Jazz &amp; Fusion"), for the drummer's suggestion. */
    std::vector<std::string> families;
    /** The other kits made from the same file (installed with it, no file of their own). */
    std::vector<CatalogVariant> variants;
    bool withdrawn{ false }; // a newer index no longer lists it (set by mergeCatalogs)
};

struct Catalog
{
    int revision{ 0 };
    std::vector<CatalogKit> kits; // in the index's order
};

/** What reading an index gave. */
struct CatalogRead
{
    std::optional<Catalog> catalog; // nullopt: the index is refused whole (see error)
    std::string error;              // English, for the user; "newer" when made for a newer DrumPersona
    std::vector<std::string> refused; // "<kit id>: <reason>", one per kit left out
};

/**
 * Read and check an index.
 * @param xml the index's text.
 * @return the kits that pass, the ones refused and why, or the reason the whole index is refused.
 */
CatalogRead readCatalog (const std::string& xml);

/**
 * The licences a catalogue kit may have (SPDX ids, and the author licences read and accepted).
 * @return the list.
 */
const std::vector<std::string>& acceptedLicences();

/**
 * The embedded index and the online one, as one list: a kit takes the version of the index of
 * the higher revision; a kit only one index has is kept, marked withdrawn when the newer index
 * lacks it.
 * @param embedded the index the plug-in ships.
 * @param online the index read online.
 * @return the merged catalogue, in the newer index's order, the withdrawn kits last.
 */
Catalog mergeCatalogs (const Catalog& embedded, const Catalog& online);

/** Where a catalogue kit stands on this computer. */
enum class KitInstallState
{
    NotInstalled,
    Installed,
    NewVersion, // installed, from a file the catalogue no longer lists (its SHA-256 changed)
    MapUpdated, // installed from the same file, under a map the catalogue has changed since
};

/** A kit installed from the catalogue, as its kit file says (KitDef::Origin). */
struct InstalledCatalogKit
{
    std::string id, sha256;
    std::string map; // catalogMapText at install; "" for a kit installed before maps were kept
};

/**
 * The map of a catalogue kit as text, one entry per key and per stroke, in the index's order:
 * what an installed kit keeps, to tell when the catalogue's map changes.
 * shortcut: entries are ';'-separated, a label holding ';' splits its entry; escape it if one does.
 * @param kit a catalogue kit.
 * @return the text; empty for a kit with no key of its own (the General MIDI notes).
 */
std::string catalogMapText (const CatalogKit& kit);

/**
 * The keys and strokes of a kit's map that an older map did not have (a moved key counts): what a
 * map refresh may add to an installed kit. Every older entry stays out, so a pad the user took
 * out of the kit is not put back.
 * @param kit the catalogue kit, as the index has it now.
 * @param oldMap catalogMapText of the map it was installed with ("": every entry is new).
 * @return the kit with only those keys and strokes (its labels and controllers kept).
 */
CatalogKit catalogMapAdded (const CatalogKit& kit, const std::string& oldMap);
/**
 * A variant of an installed catalogue kit: the same pads and sounds, its tunes and routes applied
 * (a redirect to a pad the kit lacks mutes the piece). Its id is left to the caller.
 * @param base the kit as installed from the file.
 * @param variant the catalogue's variant.
 * @return the variant kit, named "<kit> - <variant>".
 */
KitDef catalogVariantKit (const KitDef& base, const CatalogVariant& variant);

/**
 * @param kit a catalogue kit.
 * @param installed each kit installed from the catalogue.
 * @return its state.
 */
KitInstallState installStateOf (const CatalogKit& kit, const std::vector<InstalledCatalogKit>& installed);

} // namespace dp
