// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Shared processor-internal helpers (asset resolution + override publishing),
// used by the PluginProcessor translation units (PluginProcessor.cpp,
// ProcessorParts.cpp, ProcessorMidiIO.cpp, ProcessorThemes.cpp). Kept here as
// `inline` free functions in dp::plug so the processor can be split across
// several .cpp files without each one re-declaring the same static helpers.

#include "dp_model/data_root.hpp"
#include "dp_model/drummer_edit.hpp" // shortUuid
#include "dp_model/io.hpp"
#include "dp_model/output_layout.hpp"
#include "dp_model/patch.hpp"
#include "dp_model/prefs.hpp"
#include "dp_model/robust.hpp"
#include "dp_model/song_shape.hpp"
#include "dp_rt/bar_cache.hpp"
#include <BinaryData.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace dp::plug
{

// Read an embedded XML asset by its BinaryData resource name (file stem + _xml,
// e.g. "basic_rock_xml"). Returns empty on miss.
inline std::string embeddedXml (const char* resourceName)
{
    int size = 0;
    const char* data = BinaryData::getNamedResource (resourceName, size);
    return (data != nullptr && size > 0) ? std::string (data, (std::size_t) size) : std::string{};
}

/**
 * A song part with only its kind and length set (every other field keeps its
 * default). Spelled out instead of a partial aggregate `Part{ k, b, r }`, which
 * -Wmissing-field-initializers flags.
 * @param kind section kind.
 * @param bars bars per repetition.
 * @param reps repetitions.
 * @return the part.
 */
inline dp::Part makePart (dp::SectionKind kind, std::uint16_t bars, std::uint16_t reps)
{
    dp::Part p;
    p.kind = kind;
    p.bars = bars;
    p.reps = reps;
    return p;
}

/**
 * Where DrumPersona keeps the user's files on this system, one folder: macOS
 * ~/Library/Application Support/DrumPersona, Windows %LOCALAPPDATA%\DrumPersona, Linux
 * $XDG_DATA_HOME/DrumPersona (else ~/.local/share/DrumPersona). The rule is dp::dataRootPath;
 * docs/FILES_AND_REMOVAL.md tells the user.
 * @return the folder (the DP_DATA_DIR override is not looked at here).
 */
inline juce::File defaultDataRoot()
{
    const auto env = [] (const char* name) {
        return juce::SystemStats::getEnvironmentVariable (name, {}).toStdString();
    };
    const auto path = dp::dataRootPath (
#if JUCE_MAC
        dp::Os::Mac,
#elif JUCE_WINDOWS
        dp::Os::Windows,
#else
        dp::Os::Linux,
#endif
        { juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName().toStdString(),
          env ("LOCALAPPDATA"), env ("XDG_DATA_HOME") });
    return juce::File (juce::String::fromUTF8 (path.c_str()));
}

/**
 * DrumPersona's data root: `user/`, `themes/` and `trash/` live under it. The
 * DP_DATA_DIR environment variable overrides it (the plugin tests point it at a
 * temp dir so they never touch the real user files).
 * @return the folder in use.
 */
inline juce::File dataRoot()
{
    if (const auto o = juce::SystemStats::getEnvironmentVariable ("DP_DATA_DIR", {}); o.isNotEmpty())
        return juce::File (o);
    return defaultDataRoot();
}

// The user asset dir for a category (styles/personas/kits/bridges):
// <dataRoot>/user/<category>.
inline juce::File userAssetDir (const char* category)
{ return dataRoot().getChildFile ("user").getChildFile (category); }

/**
 * A translated message with its values put in: "%1", "%2"... in the already
 * translated `text` are replaced by `args`, in order (a translation may move
 * them around).
 * @param text the translated template, e.g. the translation of "Exported %1 bars to %2.".
 * @param args the values.
 * @return the message.
 */
inline juce::String fillIn (juce::String text, std::initializer_list<juce::String> args)
{
    int i = 1;
    for (const auto& a : args) text = text.replace ("%" + juce::String (i++), a);
    return text;
}

/**
 * The text of a user data file (a style, drummer, kit, bridge, theme, prefs),
 * read only when it is within the data size limit: a file someone sent cannot
 * exhaust memory before it is parsed.
 * @param f the file.
 * @return its text, or empty when it is missing, unreadable or too big.
 */
/** User files read so far by readUserFile, for the tests that bound a job's disk reads. */
inline std::atomic<long> userFileReads{ 0 };

inline std::string readUserFile (const juce::File& f)
{
    ++userFileReads;
    if (! f.existsAsFile() || ! dp::withinSizeLimit ((std::size_t) std::max<juce::int64> (0, f.getSize()))) return {};
    return f.loadFileAsString().toStdString();
}

/**
 * Write a user file safely: juce::File::replaceWithText writes a hidden temp
 * file next to it, then moves it over the target (juce_File.cpp, TemporaryFile),
 * so a crash never leaves half a file and two instances never share a temp
 * name. UTF-8, the line endings kept as written (no CRLF conversion).
 * @param f the file (its folder is created when missing).
 * @param text the contents, UTF-8.
 * @return true when written.
 */
inline bool writeUserFile (const juce::File& f, const std::string& text)
{
    f.getParentDirectory().createDirectory();
    return f.replaceWithText (juce::String::fromUTF8 (text.data(), (int) text.size()), false, false, nullptr);
}

// XML for an asset id, USER FILE FIRST (overlay), then the embedded library.
// Assets are keyed by their INTERNAL id (the `id="..."` attribute, a short
// uuid), NOT the file stem. We scan candidates (embedded + user) and return the
// one whose internal id matches. The file name stays human-readable but is not
// the identity (see AGENTS.md "Asset identity").

/**
 * The internal id of an asset, read by the loader of its category (the root
 * element's `id`, whatever a comment or another attribute says before it).
 * @param xml the asset text.
 * @param category styles / personas / kits / bridges / patches.
 * @return its id, or empty when the text is not an asset of that category.
 */
inline juce::String assetIdAs (const std::string& xml, const char* category)
{
    const auto idOf = [] (const auto& loaded) -> juce::String {
        using Def = std::variant_alternative_t<0, std::decay_t<decltype (loaded)>>;
        if (const auto* d = std::get_if<Def> (&loaded)) return juce::String::fromUTF8 (d->id.c_str());
        return {};
    };
    if (std::strcmp (category, "styles") == 0) return idOf (dp::loadStyleXml (xml));
    if (std::strcmp (category, "personas") == 0) return idOf (dp::loadPersonaXml (xml));
    if (std::strcmp (category, "kits") == 0) return idOf (dp::loadKitXml (xml));
    if (std::strcmp (category, "patches") == 0) return idOf (dp::loadPatchXml (xml));
    if (std::strcmp (category, "shapes") == 0) return idOf (dp::loadSongShapeXml (xml));
    if (std::strcmp (category, "percussion") == 0) return idOf (dp::loadPercussionStyleXml (xml));
    if (std::strcmp (category, "layouts") == 0) return idOf (dp::loadOutputLayoutXml (xml));
    return idOf (dp::loadBridgeXml (xml));
}

/**
 * The user file of a category whose internal id is `id` (the file name is free).
 * @param id the asset's internal id.
 * @param category styles / personas / kits / bridges / patches.
 * @return the matching file, or an invalid juce::File when none carries that id.
 */
inline juce::File userFileForId (const juce::String& id, const char* category)
{
    auto dir = userAssetDir (category);
    if (id.isNotEmpty() && dir.isDirectory())
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.xml"))
            if (assetIdAs (readUserFile (f), category) == id) return f;
    return {};
}

/** One asset of a category: its internal id and its XML text. */
struct AssetEntry
{
    juce::String id;
    std::string xml;
};
using AssetList = std::shared_ptr<const std::vector<AssetEntry>>;

/** @return how many times a folder of assets was listed in this process (the tests count it). */
inline std::atomic<int>& assetScanCount()
{
    static std::atomic<int> count{ 0 };
    return count;
}

/**
 * Every asset of a category, user files first (an overlay: same id wins over the
 * embedded one), then the embedded library. The embedded part is parsed once;
 * the user part is re-read only when the folder changed (a file added, saved or
 * removed), so an imported or created asset still shows up without a restart.
 * @param category styles / personas / kits / bridges / patches.
 * @return the assets (never null).
 */
inline AssetList scanAssetList (const char* category)
{
    assetScanCount().fetch_add (1, std::memory_order_relaxed);
    static std::mutex mutex;
    static std::map<std::string, std::vector<AssetEntry>> embedded;
    struct Cached
    {
        juce::String signature;
        AssetList list;
    };
    static std::map<std::string, Cached> cache;
    const std::lock_guard<std::mutex> lock (mutex);

    auto emb = embedded.find (category);
    if (emb == embedded.end())
    {
        std::vector<AssetEntry> found;
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        {
            int size = 0;
            const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            if (data == nullptr || size <= 0) continue;
            std::string xml (data, (std::size_t) size);
            if (auto id = assetIdAs (xml, category); id.isNotEmpty()) found.push_back ({ id, std::move (xml) });
        }
        emb = embedded.emplace (category, std::move (found)).first;
    }

    juce::Array<juce::File> files;
    if (auto dir = userAssetDir (category); dir.isDirectory())
        dir.findChildFiles (files, juce::File::findFiles, false, "*.xml");
    std::sort (files.begin(), files.end(),
               [] (const juce::File& a, const juce::File& b) { return a.getFullPathName() < b.getFullPathName(); });
    juce::String signature;
    for (const auto& f : files)
        signature << f.getFullPathName() << '|' << f.getLastModificationTime().toMilliseconds() << '|' << f.getSize()
                  << ';';

    auto& slot = cache[category];
    if (slot.list != nullptr && slot.signature == signature) return slot.list;

    auto list = std::make_shared<std::vector<AssetEntry>>();
    for (const auto& f : files)
    {
        auto xml = readUserFile (f);
        if (auto id = assetIdAs (xml, category); id.isNotEmpty()) list->push_back ({ id, std::move (xml) });
    }
    const auto userCount = (long) list->size();
    for (const auto& e : emb->second)
        if (std::none_of (list->begin(), list->begin() + userCount, [&] (const AssetEntry& u) { return u.id == e.id; }))
            list->push_back (e);
    slot = { signature, list };
    return slot.list;
}

/** What an AssetScanScope keeps on this thread: the lists seen since the scope began. */
struct AssetScanState
{
    int holds{ 0 };
    std::map<std::string, AssetList> seen;
};
inline AssetScanState& assetScanState()
{
    thread_local AssetScanState state;
    return state;
}

/**
 * While one is alive, each folder is listed once on this thread: the lists are kept until the scope ends.
 * For a call that asks for the same folder for every item of a list (a sort by label): nothing changes the
 * folders while it runs, and the next call looks again. Scopes nest.
 */
class AssetScanScope
{
public:
    AssetScanScope() { ++assetScanState().holds; }
    ~AssetScanScope()
    {
        auto& state = assetScanState();
        if (--state.holds == 0) state.seen.clear();
    }
    AssetScanScope (const AssetScanScope&) = delete;
    AssetScanScope& operator= (const AssetScanScope&) = delete;
};

/**
 * Every asset of a category (scanAssetList), listing the folder once per AssetScanScope.
 * @param category styles / personas / kits / bridges / patches.
 * @return the assets (never null).
 */
inline AssetList assetList (const char* category)
{
    auto& state = assetScanState();
    if (state.holds > 0)
        if (const auto it = state.seen.find (category); it != state.seen.end()) return it->second;
    auto list = scanAssetList (category);
    if (state.holds > 0) state.seen[category] = list;
    return list;
}

/**
 * The styles a project carries without having written them in the user's library (built from a
 * grid): by id, for the whole process (two instances may use one) until they are written or the
 * process ends. A project saves the ones its parts use and registers them again when it opens.
 * Mutex-guarded; message thread only in practice.
 */
inline std::map<std::string, std::string>& workingStyles()
{
    static std::map<std::string, std::string> styles;
    return styles;
}
inline std::mutex& workingStylesMutex()
{
    static std::mutex mutex;
    return mutex;
}

/** Keep a style (its XML) as a working style. */
inline void setWorkingStyle (const juce::String& id, std::string xml)
{
    const std::lock_guard<std::mutex> lock (workingStylesMutex());
    workingStyles()[id.toStdString()] = std::move (xml);
}

/** Forget a working style (it was written in the library, or is gone). */
inline void dropWorkingStyle (const juce::String& id)
{
    const std::lock_guard<std::mutex> lock (workingStylesMutex());
    workingStyles().erase (id.toStdString());
}

/** @return a working style's XML, or empty. */
inline std::string workingStyleXml (const juce::String& id)
{
    const std::lock_guard<std::mutex> lock (workingStylesMutex());
    const auto it = workingStyles().find (id.toStdString());
    return it == workingStyles().end() ? std::string() : it->second;
}

/** @return the ids of the working styles. */
inline juce::StringArray workingStyleIds()
{
    const std::lock_guard<std::mutex> lock (workingStylesMutex());
    juce::StringArray out;
    for (const auto& [id, xml] : workingStyles()) out.add (juce::String (id));
    return out;
}

/**
 * XML for an asset id, user file first, then the embedded library; for a style, then the working
 * styles (a style written in the library wins over its working copy).
 * @param id the asset's internal id.
 * @param category styles / personas / kits / bridges / patches.
 * @return its XML, or empty when no asset carries that id.
 */
inline std::string assetXml (const juce::String& id, const char* category)
{
    for (const auto& e : *assetList (category))
        if (e.id == id) return e.xml;
    if (std::strcmp (category, "styles") == 0) return workingStyleXml (id);
    return {};
}

/** @return how many asset files cachedAsset has parsed in this process (the tests count it: a hit must not parse). */
inline std::atomic<int>& assetParseCount()
{
    static std::atomic<int> count{ 0 };
    return count;
}

/**
 * An asset's file, parsed once: the pickers ask for the label of every style, kit, bridge, drummer and
 * layout, several times each while a window opens, and parsing a file takes far longer than comparing it
 * with the text it was parsed from. The answer is kept for as long as the file's text is the same, so a file
 * edited, replaced or taken out is read again (the same rule for a working style, which has no file).
 * Safe from any thread.
 * @param category styles / personas / kits / bridges / percussion / layouts.
 * @param id the asset's internal id.
 * @param load the parser of the category (dp::loadStyleXml, ...).
 * @return the parse (an error when there is no such asset), shared and never changed.
 */
template <class Def, class Load>
std::shared_ptr<const dp::LoadResult<Def>> cachedAsset (const char* category, const juce::String& id, Load load)
{
    struct Entry
    {
        std::string xml;
        std::shared_ptr<const dp::LoadResult<Def>> parsed;
    };
    static std::mutex mutex;
    static std::map<std::string, Entry> cache;

    const auto list = assetList (category); // keeps the text alive while it is compared
    const std::string* xml = nullptr;
    for (const auto& e : *list)
        if (e.id == id)
        {
            xml = &e.xml;
            break;
        }
    std::string working;
    if (xml == nullptr)
    {
        if (std::strcmp (category, "styles") == 0) working = workingStyleXml (id);
        xml = &working;
    }
    const auto key = std::string (category) + '/' + id.toStdString();
    const std::lock_guard<std::mutex> lock (mutex);
    if (const auto it = cache.find (key); it != cache.end() && it->second.xml == *xml) return it->second.parsed;
    assetParseCount().fetch_add (1, std::memory_order_relaxed);
    auto parsed = std::make_shared<const dp::LoadResult<Def>> (load (*xml));
    cache[key] = { *xml, parsed };
    return parsed;
}

/** The parse of a style, a drummer, a kit, a bridge, a percussion style or an output layout (cachedAsset). */
inline auto styleAsset (const juce::String& id) { return cachedAsset<dp::StyleDef> ("styles", id, dp::loadStyleXml); }
inline auto personaAsset (const juce::String& id)
{ return cachedAsset<dp::PersonaDef> ("personas", id, dp::loadPersonaXml); }
inline auto kitAsset (const juce::String& id) { return cachedAsset<dp::KitDef> ("kits", id, dp::loadKitXml); }
inline auto bridgeAsset (const juce::String& id)
{ return cachedAsset<dp::BridgeDef> ("bridges", id, dp::loadBridgeXml); }
inline auto percussionAsset (const juce::String& id)
{ return cachedAsset<dp::PercussionStyleDef> ("percussion", id, dp::loadPercussionStyleXml); }
inline auto layoutAsset (const juce::String& id)
{ return cachedAsset<dp::OutputLayoutDef> ("layouts", id, dp::loadOutputLayoutXml); }

/** @return whether `id` is a style only the project holds: a working style no file of the library carries. */
inline bool isWorkingStyle (const juce::String& id)
{
    for (const auto& e : *assetList ("styles"))
        if (e.id == id) return false;
    return ! workingStyleXml (id).empty();
}

/**
 * The internal ids of a category (embedded + user, and for the styles the working ones), in id order.
 * @param category styles / personas / kits / bridges / patches.
 * @return the ids.
 */
inline juce::StringArray assetIds (const char* category)
{
    juce::StringArray out;
    for (const auto& e : *assetList (category)) out.addIfNotAlreadyThere (e.id);
    if (std::strcmp (category, "styles") == 0)
        for (const auto& id : workingStyleIds()) out.addIfNotAlreadyThere (id);
    out.sort (true);
    return out;
}

/**
 * @param category styles / personas / kits / bridges / patches / shapes.
 * @return a fresh id no asset of the category carries.
 */
inline juce::String freshIdIn (const char* category)
{
    const auto taken = assetIds (category);
    juce::String id;
    do { id = juce::String (dp::shortUuid()); } while (taken.contains (id));
    return id;
}

/**
 * Order asset ids the way the user reads them: by displayed label (natural,
 * case-insensitive), never by the private id, which is a random short uuid.
 * @param ids asset ids (any order).
 * @param label the id -> displayed label function of the category.
 * @return the same ids, sorted by label (ties keep the id order).
 */
inline juce::StringArray sortedByLabel (const juce::StringArray& ids, juce::String (*label) (const juce::String&))
{
    const AssetScanScope scope; // each folder is listed once for the whole sort
    std::vector<std::pair<juce::String, juce::String>> rows; // (label, id)
    rows.reserve ((std::size_t) ids.size());
    for (const auto& id : ids) rows.emplace_back (label (id), id);
    std::stable_sort (rows.begin(), rows.end(),
                      [] (const auto& a, const auto& b) { return a.first.compareNatural (b.first) < 0; });
    juce::StringArray out;
    for (const auto& r : rows) out.add (r.second);
    return out;
}

/** @return <data>/names.xml, the personal drummer names of this computer. */
inline juce::File namesFile() { return dataRoot().getChildFile ("names.xml"); }

/** The personal names, and whether names.xml exists but could not be read. */
struct NamesState
{
    dp::Names names;
    bool unreadable{ false };
};

/**
 * The personal drummer names, re-read only when names.xml changed (another
 * instance may write it), so a picker can ask for every drummer cheaply.
 * @param forget drop the cache first (after this process wrote the file).
 * @return the current state (never null).
 */
inline std::shared_ptr<const NamesState> personalNames (bool forget = false)
{
    static std::mutex mutex;
    static juce::String signature;
    static std::shared_ptr<const NamesState> cached;
    const std::lock_guard<std::mutex> lock (mutex);
    const auto f = namesFile();
    juce::String sig;
    if (f.existsAsFile()) sig << f.getLastModificationTime().toMilliseconds() << '|' << f.getSize();
    if (! forget && cached != nullptr && sig == signature) return cached;
    auto state = std::make_shared<NamesState>();
    if (f.existsAsFile())
    {
        if (auto n = dp::loadNamesXml (readUserFile (f)))
            state->names = std::move (*n);
        else
            state->unreadable = true;
    }
    signature = std::move (sig);
    cached = state;
    return cached;
}

// Resolve every part's override ids to StyleDef/PersonaDef and hand them to the
// worker, so a part with a styleOverride/personaOverride composes with it.
inline void publishOverrides (dp::ComposeWorker* worker, const dp::SongStructure& s)
{
    if (worker == nullptr) return;
    std::map<std::string, dp::StyleDef> styles;
    std::map<std::string, dp::PersonaDef> personas;
    std::map<std::string, dp::PercussionStyleDef> percussion;
    for (const auto& part : s.parts())
    {
        if (! part.styleOverride.empty() && styles.find (part.styleOverride) == styles.end())
        {
            auto r = dp::loadStyleXml (assetXml (part.styleOverride, "styles"));
            if (auto* st = std::get_if<dp::StyleDef> (&r)) styles[part.styleOverride] = *st;
        }
        if (! part.personaOverride.empty() && personas.find (part.personaOverride) == personas.end())
        {
            auto r = dp::loadPersonaXml (assetXml (part.personaOverride, "personas"));
            if (auto* pe = std::get_if<dp::PersonaDef> (&r)) personas[part.personaOverride] = *pe;
        }
        if (const auto& id = part.percussionStyleOverride; ! id.empty() && percussion.find (id) == percussion.end())
        {
            auto r = dp::loadPercussionStyleXml (assetXml (id, "percussion"));
            if (auto* ps = std::get_if<dp::PercussionStyleDef> (&r)) percussion[id] = *ps;
        }
    }
    worker->setOverrides (std::move (styles), std::move (personas), std::move (percussion));
}

} // namespace dp::plug
