// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Load definitions from a dp::Tree (parsed from XML ValueTree assets), with two
// guarantees:
//   * refuse a schemaVersion newer than kCurrentSchemaVersion (never a silent
//     partial load);
//   * VALIDATE every enum string (unknown -> error).
// Kit and Bridge come first because they carry the Kit->Bridge->MIDI
// mapping. Style/Persona follow.

#include "dp_model/def.hpp"
#include "dp_model/theme.hpp"
#include "dp_model/tree.hpp"

#include <string>
#include <variant>

namespace dp
{

struct LoadError
{
    enum class Kind
    {
        FutureVersion,
        BadStructure,
        BadEnum,
        MissingField,
        BadValue
    };
    Kind kind{};
    std::string message;
};

template <typename T> using LoadResult = std::variant<T, LoadError>;

// Load a KitDef / BridgeDef / StyleDef / PersonaDef from a dp::Tree.
LoadResult<KitDef> loadKit (const Tree&);
LoadResult<BridgeDef> loadBridge (const Tree&);
LoadResult<StyleDef> loadStyle (const Tree&);
LoadResult<PersonaDef> loadPersona (const Tree&);
LoadResult<ThemeDef> loadTheme (const Tree&);

// Convenience: parse XML text then load. Returns a LoadError on malformed XML.
LoadResult<KitDef> loadKitXml (const std::string& xml);
LoadResult<BridgeDef> loadBridgeXml (const std::string& xml);
LoadResult<StyleDef> loadStyleXml (const std::string& xml);
LoadResult<PersonaDef> loadPersonaXml (const std::string& xml);

/**
 * A percussion style (<PercussionStyleDef>): the rhythm a percussionist plays.
 * @param xml the file's text.
 * @return the style, or why it is refused (no id, name or family; a bad lane; no lane).
 */
LoadResult<PercussionStyleDef> loadPercussionStyleXml (const std::string& xml);

/**
 * @param s a percussion style.
 * @return its XML, which loadPercussionStyleXml reads back as it was.
 */
std::string percussionStyleToXml (const PercussionStyleDef& s);
LoadResult<ThemeDef> loadThemeXml (const std::string& xml);

// Serialize a StyleDef back to XML (the inverse of loadStyleXml): used to write
// an imported or user-edited style to disk. Round-trips through loadStyleXml.
std::string styleToXml (const StyleDef&);

/**
 * @param p a drummer.
 * @param id a mood id.
 * @return its mood with that id, or null.
 */
const Mood* findMood (const PersonaDef& p, const std::string& id) noexcept;

/**
 * @param p a drummer.
 * @param section a section kind.
 * @return its mood for that section (at most one: the loader refuses two), or null.
 */
const Mood* sectionMood (const PersonaDef& p, SectionKind section) noexcept;

/**
 * The drummer playing in a mood: each element patch merged into the drummer's element of that
 * kind (the one with the same `from` for Redirection and TomRedirect, the same `piece` for Bias),
 * or added when it has none; the fill patch merged into the fill defaults; the mood's power shift
 * added to moodPowerBias, its density multiplied into moodDensity. A mood that does not load on
 * this drummer (it was checked when the file loaded) changes nothing of it.
 * @param p the drummer (a copy).
 * @param mood the mood.
 * @return the drummer in that mood.
 */
PersonaDef withMood (PersonaDef p, const Mood& mood);

/**
 * The two layers a part plays: the song mood, then the section mood on top.
 * @param p the drummer (a copy).
 * @param songMoodId the song's (or the part's) mood id; empty or unknown = none.
 * @param section the part's section, or nullopt when its section mood is off.
 * @return the drummer in those moods.
 */
PersonaDef applyMoods (PersonaDef p, const std::string& songMoodId, std::optional<SectionKind> section);

// Serialize a drummer's fill defaults as a self-closing <FillDefaults .../>
// element (the inverse of loadPersona's parse). Ready to embed inside a full
// personaToXml for the drummer editor; standalone for now.
std::string fillDefaultsToXml (const FillDials&);

// Serialize a whole drummer to XML, the inverse of loadPersona. Round-trips
// through loadPersonaXml. Used by the drummer editor to save a user persona.
std::string personaToXml (const PersonaDef&);

} // namespace dp
