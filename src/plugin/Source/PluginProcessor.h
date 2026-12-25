// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include <array>

#include "dp_compose/compose.hpp"
#include "dp_compose/style_grid.hpp"
#include "dp_engine/bridge.hpp"
#include "dp_engine/rhythm_view.hpp"
#include "dp_rt/play_clock.hpp"
#include "dp_model/catalog.hpp"
#include "dp_model/def.hpp"
#include "dp_model/patch.hpp"
#include "dp_model/piece_mask.hpp"
#include "dp_model/prefs.hpp"
#include "dp_model/song_shape.hpp"
#include "dp_model/theme.hpp"
#include "dp_rt/bar_cache.hpp"
#include "dp_rt/emit.hpp"
#include "dp_synth/pad_mix.hpp"
#include "dp_synth/sound_board.hpp"
#include "dp_time/time.hpp"
#include "ProcessorLayer.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <bitset>
#include <functional>

// T5: the real DrumPersona plugin. Loads a style + persona + kit + bridge from
// the XML asset library, composes bars with the REAL engine (dp_compose), and
// emits them as MIDI through the Kit->Bridge pipeline (dp_engine), synced to
// the host playhead. Power is a host-automatable APVTS parameter.
class DrumPersonaProcessor : public juce::AudioProcessor
{
public:
    DrumPersonaProcessor();
    ~DrumPersonaProcessor() override { *alive_ = false; } // a pending state apply finds us gone

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    /**
     * Bypassed: silence and no MIDI out, while the internal sound runs on with no new hit, so a
     * tail ringing at the bypass dies out then instead of coming back with the sound.
     * @param buffer the block, cleared.
     * @param midi the host's MIDI, dropped.
     */
    void processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    /**
     * The layouts it plays into: a mono or stereo main output (a disabled one has nowhere to play).
     * @param layouts the layout the host proposes.
     * @return true for a mono or stereo main output.
     */
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto playable = [] (const juce::AudioChannelSet& s) {
            return s == juce::AudioChannelSet::mono() || s == juce::AudioChannelSet::stereo();
        };
        // Outputs 2 to 16: off (their sound goes to output 1), mono or stereo.
        for (int b = 1; b < layouts.outputBuses.size(); ++b)
            if (! layouts.outputBuses[b].isDisabled() && ! playable (layouts.outputBuses[b])) return false;
        return playable (layouts.getMainOutputChannelSet());
    }

    // The internal sound: one switch for all of it. The MIDI is emitted either way.
    void setInternalSound (bool on) noexcept { internalSound_.store (on, std::memory_order_relaxed); }
    bool internalSound() const noexcept { return internalSound_.load (std::memory_order_relaxed); }

    // A pad's place in the mix: where its hits go (internal sound, MIDI, both), its level and pan.
    // Message thread only. Saved with the project.
    void setPadMix (dp::Piece piece, const dp::synth::PadMixEntry& entry);
    dp::synth::PadMixState padMix() const;
    /** The same for a layer other than the edited one (the Outputs window). */
    void setPadMix (dp::plug::LayerId id, dp::Piece piece, const dp::synth::PadMixEntry& entry);
    dp::synth::PadMixState padMix (dp::plug::LayerId id) const;

    // Solo and Mute, for listening: they silence a pad's internal sound (never its MIDI). Mute wins
    // over Solo; when any pad is soloed only the soloed pads are heard. Not saved with the project.
    void setPadSolo (dp::Piece piece, bool on) noexcept { setBit (edited().soloMask_, piece, on); }
    void setPadMute (dp::Piece piece, bool on) noexcept { setBit (edited().muteMask_, piece, on); }
    bool padSoloed (dp::Piece piece) const noexcept { return bitOf (edited().soloMask_, piece); }
    bool padMuted (dp::Piece piece) const noexcept { return bitOf (edited().muteMask_, piece); }

    // The main output: reverb, compressor, volume, No effect. Message thread only. Saved with the project.
    void setMaster (const dp::synth::MasterSettings& settings);
    dp::synth::MasterSettings master() const;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "DrumPersona"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // What is loaded (for the editor to show). Empty id = load failed.
    juce::String loadedStyle; // the song's style (the drums', whose grid the percussion follows)

    // The instance's two players. The audio thread plays both; the UI's kit, pad, mixer and
    // sound calls act on the edited one (the layer the dock follows).
    using Layer = dp::plug::Layer;
    using LayerId = dp::plug::LayerId;
    Layer& layer (LayerId id) noexcept { return layers_[static_cast<std::size_t> (id)]; }
    const Layer& layer (LayerId id) const noexcept { return layers_[static_cast<std::size_t> (id)]; }
    Layer& drums() noexcept { return layer (LayerId::Drums); }
    const Layer& drums() const noexcept { return layer (LayerId::Drums); }
    /** @return the layer the UI edits (message thread). */
    Layer& edited() noexcept { return layer (editedLayer_); }
    const Layer& edited() const noexcept { return layer (editedLayer_); }
    LayerId editedLayer() const noexcept { return editedLayer_; }

    // The arrangement being played, and the bar currently sounding (written by
    // the audio thread, read by the editor via a Timer -- atomic, no lock).
    /** How a new part relates to the earlier parts of its kind (the project's choice). */
    enum class NewPartLink
    {
        SameSettings, // it follows the first earlier part of its kind, with its own notes
        SameNotes,    // it follows that part and plays its notes too
        Independent   // it follows no part
    };
    /** One part edit Undo can take back: the song before it, what it did, when. */
    struct PartsEdit
    {
        dp::SongStructure before;
        juce::String text;
        std::int64_t when{ 0 }; // seconds since 1970
        // The style and drummer before it, when the edit changed them too (the Song wizard).
        juce::String styleBefore, drummerBefore;
    };
    /** How many part edits Undo keeps (for this session: never saved with the project). */
    static constexpr std::size_t kMaxUndo = 5;
    dp::SongStructure structure_;
    // The last part edits Undo can take back, oldest first (at most kMaxUndo). UI thread.
    std::vector<PartsEdit> undoHistory_;
    std::string undoPartsAfter_; // the song just after the newest edit
    /** One note edit Undo can take back: the layer's notes before and after it. */
    struct BarNotesEdit
    {
        LayerId layer{ LayerId::Drums };
        dp::BarEdits before, after;
        juce::String text;
    };
    std::vector<BarNotesEdit> barUndo_, barRedo_; // oldest first, UI thread
    /** Hand a layer's notes to its worker. */
    void publishBarNotes (LayerId id)
    {
        if (layer (id).worker_) layer (id).worker_->setBarEdits (layer (id).barEdits_);
    }
    NewPartLink newPartLink_{ NewPartLink::SameSettings };
    std::size_t songFingerprint_ = 0; // what noteSongChanges last saw (0: not looked yet)
    /**
     * Keep the song as it is now, for Undo, before a part edit.
     * @param what the sentence saying what the edit does.
     */
    void rememberParts (const juce::String& what)
    {
        if (! canUndoParts()) undoHistory_.clear(); // a change since: the older edits cannot come back
        undoHistory_.push_back ({ structure_, what, juce::Time::currentTimeMillis() / 1000, {}, {} });
        if (undoHistory_.size() > kMaxUndo) undoHistory_.erase (undoHistory_.begin());
    }
    /** Mark the end of a part edit: Undo stays valid while the song is still this one. */
    void sealParts() { undoPartsAfter_ = dp::serializeStructure (structure_); }
    /** @return whether Undo has an edit to take back and nothing changed the song since. */
    bool canUndoParts() const
    { return ! undoHistory_.empty() && dp::serializeStructure (structure_) == undoPartsAfter_; }
    std::atomic<std::uint64_t> currentBar_{ 0 };
    std::atomic<bool> playing_{ false };
    // Where the playhead is inside the sounding bar, 0..1 (audio thread writes
    // once per block, the rhythm visualizer reads it every screen refresh).
    std::atomic<float> barPhase_{ 0.0f };
    // The same playhead with the time it was taken and the tempo, so the screen can move it on
    // between two blocks instead of showing it in steps and a half block late.
    dp::PlayClock playClock_;
    // Counts processBlock calls. A host may stop processing an idle instrument,
    // which leaves playing_ at true: the UI treats a counter that stopped as stopped.
    std::atomic<std::uint32_t> blockCount_{ 0 };
    // Audition: the editor sets a bit (per Piece) of the edited layer when the user clicks a pad;
    // the audio thread takes it next block and emits that note once. UI -> audio, the mirror of a
    // layer's hitMask_ (audio -> UI, the pads flash). Lock-free, no alloc.
    void auditionPiece (int pieceIndex) noexcept
    {
        if (pieceIndex >= 0 && pieceIndex < dp::kNumPieces) edited().auditionMask_.set ((dp::Piece) pieceIndex);
    }

    // Trigger table published for the audio thread: (note -> part start
    // bar), rebuilt whenever the structure changes. The audio thread reads it
    // wait-free (never touches structure_), and arms a bar offset on a matching NoteOn.
    using Triggers = std::vector<std::pair<int, std::uint32_t>>;
    using TriggerSnapshot = dp::RtSnapshot<Triggers>;
    TriggerSnapshot triggers_;
    std::atomic<std::int64_t> triggerBarOffset_{ 0 };
    void publishTriggers();


    // Persisted editor window size: the editor writes its size here on
    // resize; getStateInformation saves it, createEditor restores it. 0 = use
    // the built-in default.
    int editorW_{ 0 }, editorH_{ 0 };
    // Whether the editor shows the mixer (true) or the pads: the editor writes it, the project keeps it.
    bool mixerView_{ false };
    // Whether the pads, the mixer and the pad list show the percussion slots after the drum pads
    // (Show percussion). The slots play either way: this is the view, kept with the project.
    bool showPercussion_{ false };
    // The editor's sections open (Global controls, Parts, Pads): kept with the project, all open in a new one.
    std::array<bool, 3> sectionsOpen_{ true, true, true };
    // Tell the host the project changed in something that is not a parameter (a fold, a view): it
    // then marks the project modified, so it asks to save and keeps it. JUCE: ChangeDetails.
    // The state is kept first: a host that saves on this news from another thread reads it.
    void markProjectChanged()
    {
        keepSavedState (currentState());
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }
    /**
     * Tell the host the project changed when the song did (its parts and takes, the style, the
     * drummer, the kit and its retouches, the MIDI map, the mood, the new-part choice): JUCE
     * turns it into each format's own call (VST3 restartComponent with the dirty flag, CLAP
     * state.mark_dirty, AU's ClassInfo property), so the host offers to save. Cheap; the editor
     * calls it about once a second. A project just loaded is not a change.
     */
    void noteSongChanges()
    {
        const auto now = songFingerprint();
        if (now == songFingerprint_) return;
        const bool first = songFingerprint_ == 0;
        songFingerprint_ = now;
        if (! first) markProjectChanged();
    }
    /** @return a hash of what noteSongChanges watches. */
    std::size_t songFingerprint() const
    {
        const auto text = dp::serializeStructure (structure_) + '|' + loadedStyle.toStdString() + '|'
            + drums().loadedPersona.toStdString() + '|' + drums().loadedKit.toStdString() + '|'
            + drums().loadedBridge.toStdString() + '|' + drums().songMood_.toStdString() + '|'
            + std::to_string ((int) newPartLink_) + '|' + std::to_string (kitRevision()) + '|'
            + std::to_string (accents_.load()) + '|' + dp::synth::padMixToString (padMix()) + '|'
            + dp::synth::masterSettingsToString (master());
        return std::hash<std::string>{}(text) | 1u; // never 0: 0 means "not looked yet"
    }
    static constexpr const char* kSectionKeys[3] = { "global", "parts", "pads" }; // in the saved state

    // Set by the open editor (and cleared when it closes): called after a
    // project load replaced the arrangement / the saved window size, so the
    // processor needs no knowledge of the editor class.
    std::function<void()> onStructureRestored;
    std::function<void()> onSizeRestored;
    std::function<void()> onViewRestored; // the pads or mixer view of a loaded project

    // The UI theme and language in effect, read by the editor: copies of
    // the preferences in effect (prefs(): the project's, else the global ones),
    // refreshed by setPrefs and a project load. The theme list is the built-ins
    // (Green first) plus any user themes from the user data dir (loadThemes()).
    juce::String themeName_{ "Green" };
    juce::String langCode_{ "en" }; // UI language: en (default) / fr / es
    // A project load changed the preferences in effect (theme, language, note
    // names): the open editor re-applies them.
    std::function<void()> onPrefsRestored;
    // The editor that set the callbacks above (the newest): only it clears them when it closes.
    const void* callbacksEditor_ = nullptr;
    // Accents (complexity), the global setting 0..2 (1 = each drummer's own).
    // A composition setting saved with the project, not host-automatable
    //; read by the audio thread, so atomic.
    std::atomic<float> accents_{ 1.0f };
    void setAccents (float v); // UI thread: store + recompose

    /** A mood a picker offers: its id and its name, translated when it is a shipped word. */
    struct MoodChoice
    { juce::String id, label; };
    /**
     * @param pe a drummer.
     * @return its song moods, in file order (its section moods play by themselves).
     */
    static std::vector<MoodChoice> moodChoices (const dp::PersonaDef& pe);
    /** @return the global drummer's song moods (UI thread). */
    std::vector<MoodChoice> songMoodChoices() const { return moodChoices (drums().persona_); }
    /** @return the song moods of part `i`'s drummer (UI thread). */
    std::vector<MoodChoice> partMoodChoices (std::size_t i) const { return moodChoices (personaFor (i)); }
    /** @return the song's mood id (empty: the drummer as written). */
    juce::String songMood() const { return drums().songMood_; }
    /**
     * The song's mood, for every part that does not name its own (UI thread). Kept with the
     * project. An id the drummer does not have plays the drummer as written.
     * @param id a mood id of the global drummer, or empty.
     */
    void setSongMood (const juce::String& id);
    /** A layer's song mood (a mood id of its player, or empty). */
    void setLayerSongMood (LayerId id, const juce::String& mood);
    // Which Global controls columns are open (the view, kept with the project): the drums open and
    // the percussion folded in a new one. Folding both folds Global controls.
    bool drumsOpen_{ true }, percOpen_{ false };
    /**
     * Part `i`'s mood, on its link group (refused on a locked part).
     * @param i the part.
     * @param id a mood id of the part's drummer, dp::kNoMood (the drummer as written) or empty
     *        (the song's mood).
     */
    void setPartMood (std::size_t i, const juce::String& id);
    /**
     * Whether part `i`'s drummer plays its mood for the part's section on top (link group; refused
     * on a locked part).
     * @param i the part.
     * @param on the choice.
     */
    void setPartSectionMood (std::size_t i, bool on);
    void setPartAccents (std::size_t i, float v); // this part's Accents (0..2)
    void clearPartAccents (std::size_t i);         // back to the global setting
    float resolvedAccents (std::size_t i) const;   // the part's, else the global
    void setPartSimplify (std::size_t i, float v); // this part's Simplify (0..1), the edited layer's
    void clearPartSimplify (std::size_t i);         // back to the global Simplify (and its automation)
    float resolvedSimplify (std::size_t i) const;   // the part's, else the global
    bool partHasSimplify (std::size_t i) const;
    dp::ThemeDef currentTheme() const;
    juce::StringArray themeNames() const;
    // The same themes as "<name> - <style>", for the pickers (the stored name stays plain).
    juce::StringArray themeLabels() const;

    // The user themes directory (`themes/` in the data folder, see dataRoot()). Shown to the
    // user; *.xml files there become themes.
    static juce::File userThemesDir();

    // Human-readable names of the loaded drummer's persona elements (the "Pocket"
    // tab content): Feel, Lead hand, Reduction, ... Built from persona_.
    juce::StringArray personaElementNames() const;

    // The embedded library, for the UI pickers. Ids are the asset file stems.
    static juce::StringArray styleIds();
    static juce::StringArray personaIds();
    /**
     * The styles a part may take as its override: those on the global style's
     * grid (a song has one grid), in label order.
     * @return their ids.
     */
    juce::StringArray styleIdsOnGrid() const;
    // Load a drummer's full definition by id (user overlay first, else embedded).
    static std::optional<dp::PersonaDef> loadPersonaDef (const juce::String& id);
    // Save a user-made drummer to <userdata>/user/personas/<id>.xml (atomic).
    // Returns true on success. The id must be a safe relative file stem.
    static bool saveUserPersona (const dp::PersonaDef&);
    // Analyse one or more drum MIDI files (the SAME player) and build a persona
    // from the measurable feel. Returns the persona + an advisory message
    // (measured traits, quantized warning). `files` may be one .mid or many.
    struct MidiPersonaOutcome
    {
        dp::PersonaDef persona;
        bool ok{ false };
        juce::String message;
    };
    static MidiPersonaOutcome createPersonaFromMidi (const juce::Array<juce::File>& files,
                                                     const juce::String& displayName);
    // Ids of user-created (Custom) drummers only -- i.e. an <id>.xml exists in
    // the user personas dir. These are the editable/deletable ones.
    static juce::StringArray customPersonaIds();
    // Move a user drummer's file to the trash (only a user file; shipped assets
    // have no user file so this is a no-op-safe guard). Returns true if removed.
    static bool trashUserPersona (const juce::String& id);
    // Human label for a picker: "DisplayName — menuDesc" (drummer) or
    // "DisplayName — Family" (style). The id stays the selected value; this is
    // only the shown text, so e.g. "grid" reads "Grid — Quantised machine feel".
    static juce::String personaLabel (const juce::String& id);
    /**
     * The name a drummer shows: the one the user gave it on this computer, else
     * its own displayName. Every picker and the status line go through it.
     * @param id the drummer's internal id.
     * @return the shown name (the id when no drummer carries it).
     */
    static juce::String personaName (const juce::String& id);
    /**
     * The drummer's own name, when a personal name hides it.
     * @param id the drummer's internal id.
     * @return e.g. "Benny" for a renamed shipped drummer; empty when not renamed.
     */
    static juce::String originalPersonaName (const juce::String& id);
    enum class RenameResult
    {
        Renamed,  // the new name shows
        Restored, // the drummer shows its own name again
        Taken,    // another drummer already shows that name
        Failed    // no such drummer, an empty name for a custom one, or a write error
    };
    /**
     * Rename a drummer for this computer. A shipped drummer keeps its file: the
     * name goes to <data>/names.xml, keyed by its id, and an empty name (or its
     * own) restores it. A custom drummer is the user's file: the name is written
     * in it. Trimmed, at most 60 characters.
     * @param id the drummer's internal id.
     * @param name the wanted name.
     * @return what happened.
     */
    static RenameResult renamePersona (const juce::String& id, const juce::String& name);
    static juce::String styleLabel (const juce::String& id);
    /**
     * The kit a drummer suggests: the installed kit that suits it best (kitSuggestionsFor), else
     * the one its file names (recommendedKit).
     * @param id the drummer's id.
     * @return the kit's id, empty when it suggests none.
     */
    static juce::String suggestedKitOf (const juce::String& id);
    /** A kit that suits a drummer: a kit installed, or a catalogue kit to install. */
    struct KitSuggestion
    {
        juce::String id;   // the kit's id, or the catalogue kit's id when not installed
        bool installed{ false };
        juce::String name; // shown
    };
    /**
     * The kits that suit a drummer, the best first, at most 3 (dp::suggestKits): among the sound
     * kits installed and the catalogue kits not installed (knownCatalog, no network). A
     * percussionist is weighed by the pieces it plays and the instruments it is written for; a
     * drummer by the style families of the styles that suggest it.
     * @param personaId the drummer's id.
     * @return the suggestions; empty when none suits.
     */
    static std::vector<KitSuggestion> kitSuggestionsFor (const juce::String& personaId);
    /**
     * kitSuggestionsFor read from the files, with no cache: what it answers, and what the tests hold it to.
     * @param personaId the drummer's id.
     * @return the suggestions.
     */
    static std::vector<KitSuggestion> computeKitSuggestions (const juce::String& personaId);
    /** @return how many times computeKitSuggestions has run in this process (the tests count it: the cache must spare it). */
    static int kitSuggestionReads() noexcept;
    /** @return the kit catalogue known without the network: the embedded one, merged with the one last read online. */
    static dp::Catalog knownCatalog();
    /** @return where the catalogue last read online is kept. */
    static juce::File savedCatalogFile();
    /**
     * The drummers a style suggests (its SuggestedPersona entries), in file order.
     * @param id the style's id.
     * @return the drummers' ids, empty when it suggests none.
     */
    static juce::StringArray suggestedPersonasOf (const juce::String& id);
    /**
     * A kit's shown name alone (no kind or pad count), for a mention in another label.
     * @param id the kit's id.
     * @return its display name, or the id when it has none.
     */
    static juce::String kitName (const juce::String& id);
    // Kit picker label: "DisplayName — <kind>, N pads" (e.g. "Standard — Drums
    // only, 12 pads"), plus ", MIDI only" when no pad has an internal voice.
    static juce::String kitLabel (const juce::String& id);
    // Bridge (MIDI map) display name for the status line.
    static juce::String bridgeLabel (const juce::String& id);
    // Picker lists grouped for sectioned menus. Each entry is a section title
    // followed by its member ids, in menu order. Styles group by `family`,
    // drummers by `category` (Inspired / Generic). The flat id order across all
    // groups matches the sequence the editor adds items in.
    static std::vector<std::pair<juce::String, juce::StringArray>> styleGroups();
    static std::vector<std::pair<juce::String, juce::StringArray>> personaGroups();
    // Kits in sub-menus: sound kits by genre, then Custom (the user's), then MIDI only.
    static std::vector<std::pair<juce::String, juce::StringArray>> kitGroups();
    static juce::StringArray kitIds();
    static juce::StringArray bridgeIds();

    // Switch the loaded style / drummer (rebuilds the compose worker). Called
    // from the editor's pickers. id must be one of the embedded ids.
    void setStyle (const juce::String& id);
    void setPersona (const juce::String& id);

    // --- Percussion styles: a percussionist's rhythm, chosen apart from the drum style it plays
    // along with (the persona brings its manner). Assets under assets-xml/percussion.
    /** @return the percussion styles by family (families sorted, labels in order), for the picker. */
    static std::vector<std::pair<juce::String, juce::StringArray>> percussionStyleGroups();
    /**
     * @param id a percussion style's id.
     * @return "DisplayName — Family" (the id when no style carries it).
     */
    static juce::String percussionStyleLabel (const juce::String& id);
    /**
     * @param id a percussion style's id.
     * @return the percussionists it stars (its SuggestedPersona entries), in file order.
     */
    static juce::StringArray percussionistsOf (const juce::String& id);
    /**
     * Choose the percussion style; the project keeps it.
     * @param id its id; empty: none chosen (a percussionist plays the first style that stars it).
     */
    void setPercussionStyle (const juce::String& id);
    /**
     * @return the percussion style playing: the one chosen, else the first that stars the
     *         percussionist (the global one, else a part's); empty when no percussionist plays.
     */
    juce::String effectivePercussionStyle() const { return effectivePercussionStyle (drums()); }
    juce::String effectivePercussionStyle (const Layer& L) const;
    /** The percussion style a layer's percussionist plays (empty: the first that stars it). */
    void setLayerPercussionStyle (LayerId id, const juce::String& styleId);
    /** @return whether the global drummer is a percussionist (the percussion style picker shows). */
    bool percussionistPlays() const noexcept { return drums().persona_.percussionist; }
    // Switch kit / bridge. The kit shapes the composition (what the drummer can
    // play) as well as the MIDI notes; published atomically to the audio thread.
    // Choosing a kit drops the retouches made to the previous one.
    void setKit (const juce::String& id);
    void setBridge (const juce::String& id);

    // --- The two layers: the drums and the percussion (ProcessorLayer.h). The percussion plays
    // along with the drums: the same parts, style (its grid), tempo and triggers; its own player,
    // kit, MIDI channel, Mute and Solo, and Power (linked to the drums' by default).
    /** @return whether the layer has a player (the drums always do; the percussion when one is chosen). */
    bool hasLayer (LayerId id) const
    {
        // The Soundless drummer is "no drums": the percussion alone.
        return layer (id).loadedPersona.isNotEmpty() && ! layer (id).persona_.soundless;
    }
    /**
     * The layer's player. The percussion's first player brings the kit it suggests.
     * @param id the layer.
     * @param personaId the persona's id; empty takes the percussion out (the drums keep theirs).
     */
    void setLayerPersona (LayerId id, const juce::String& personaId);
    /**
     * The layer's kit (a new kit starts without retouches).
     * @param id the layer.
     * @param kitId the kit's id.
     */
    void setLayerKit (LayerId id, const juce::String& kitId);
    /** @return the MIDI channel the layer plays on, 1..16 (the drums: their MIDI map's). */
    int layerChannel (LayerId id) const noexcept;
    /**
     * @param id the layer.
     * @param channel 1..16 (held in range); 0 for the drums: their MIDI map's.
     */
    void setLayerChannel (LayerId id, int channel);
    /** Mute a layer: its MIDI and its sound (a host-automatable parameter, kept with the project). */
    void setLayerMuted (LayerId id, bool on);
    bool layerMuted (LayerId id) const noexcept;
    /** Solo a layer, for listening: the other one is silent while any layer is soloed. Not saved. */
    void setLayerSoloed (LayerId id, bool on) noexcept { layer (id).soloed_.store (on, std::memory_order_relaxed); }
    bool layerSoloed (LayerId id) const noexcept { return layer (id).soloed_.load (std::memory_order_relaxed); }
    /** @return whether the layer is heard: not muted, and soloed when any layer is (Mute wins). */
    bool layerHeard (LayerId id) const noexcept;
    /** @return whether the percussion's Power follows the drums' (with its offset). */
    bool powerLinked() const noexcept { return powerLinked_.load (std::memory_order_relaxed); }
    /**
     * Link or unlink the percussion's Power (kept with the project, not automatable). Unlinked, it
     * starts from what it played linked: its Power and each part's power.
     * @param on true to link.
     */
    void setPowerLinked (bool on);
    /** @return what the percussion adds to the drums' Power while linked, -0.5..+0.5. */
    float percussionPowerOffset() const noexcept { return percOffset_.load (std::memory_order_relaxed); }
    void setPercussionPowerOffset (float offset);
    // --- Outputs: 16 stereo outputs, an output layout per layer (assets-xml/layouts) ---------
    /** @return every output layout (shipped and the user's), by name. */
    static juce::StringArray layoutIds();
    /** @return its shown name, or the id when none carries it. */
    static juce::String layoutLabel (const juce::String& id);
    /** @return the layout, or nullopt when none carries that id. */
    static std::optional<dp::OutputLayoutDef> loadLayout (const juce::String& id);
    /** @return whether a user file carries it (Save and Delete act on it). */
    static bool isUserLayout (const juce::String& id);
    /**
     * The layer's layout; it drops the retouches of the previous one.
     * @param id a layout id; empty: every pad on output 1.
     */
    void setLayerLayout (LayerId id, const juce::String& layoutId);
    /** @return the layer's layout as it plays (the chosen one with the project's retouches). */
    const dp::OutputLayoutDef& layerLayout (LayerId id) const { return layer (id).layout_; }
    /** @return whether retouches make it differ from the layout as loaded. */
    bool layoutModified (LayerId id) const;
    /**
     * Retouch the layer's layout (a pad's output, an output's effects), then publish it.
     * @param edit receives the layout.
     */
    void editLayout (LayerId id, const std::function<void (dp::OutputLayoutDef&)>& edit);
    /** Drop the retouches: the layout as loaded. */
    void revertLayout (LayerId id);
    /**
     * Save the layer's layout as a new user layout (fresh id) and make it the layer's.
     * @param name its name.
     * @return its id, empty when it could not be written.
     */
    juce::String saveLayoutAsNew (LayerId id, const juce::String& name);
    /** Save the retouches over the layer's user layout. @return false for a shipped one or a write error. */
    bool saveLayout (LayerId id);
    /** Put a user layout in the trash; a layer playing it goes back to every pad on output 1. */
    bool deleteLayout (const juce::String& layoutId);
    /** @return where the layer's layout output 1 lands, 1..16. */
    int firstOutput (LayerId id) const noexcept { return layer (id).firstOutput_.load (std::memory_order_relaxed); }
    void setFirstOutput (LayerId id, int output);
    /** @return where a pad of the layer plays (0-based output, shared send, MIDI channel). */
    dp::OutputRoute padRoute (LayerId id, dp::Piece piece) const
    { return dp::routeOf (layer (id).layout_, piece, firstOutput (id)); }
    /** @return whether every output is summed on output 1 (the default: a host may leave the others unrouted). */
    bool mixAllToOne() const noexcept { return mixAll_.load (std::memory_order_relaxed); }
    void setMixAllToOne (bool on) noexcept { mixAll_.store (on, std::memory_order_relaxed); }
    /** Mute or solo an output, for listening (not saved). @param output 0-based. */
    void setOutputMuted (int output, bool on) noexcept { setBitOf (outputMute_, output, on); }
    void setOutputSoloed (int output, bool on) noexcept { setBitOf (outputSolo_, output, on); }
    bool outputMuted (int output) const noexcept { return (outputMute_.load() >> output) & 1u; }
    bool outputSoloed (int output) const noexcept { return (outputSolo_.load() >> output) & 1u; }
    /** @return an output's peak since the last call (the meters), 0-based. Message thread. */
    float takeOutputPeak (int output) noexcept
    { return output >= 0 && output < dp::kNumOutputs ? outputPeak_[(std::size_t) output].exchange (0.0f) : 0.0f; }
    /** @return the layer's volume as a gain (its dB parameter; the bottom of its range is silence). */
    float layerGain (LayerId id) const noexcept
    {
        const float dB = (id == LayerId::Drums ? drumsVolumeParam_ : percVolumeParam_)->load();
        return juce::Decibels::decibelsToGain (dB, -60.0f);
    }
    /** @return the Power the layer plays at (linked, the percussion's is the drums' plus its offset). */
    float layerPower (LayerId id) const noexcept;
    /**
     * Whether the percussion plays in part `i` (its link group's).
     * @param i the part.
     * @param on the choice.
     */
    void setPartPercussionPlays (std::size_t i, bool on);
    /** Part `i`'s percussionist (its link group's); empty: the song's. */
    void setPartPercussionist (std::size_t i, const juce::String& personaId);
    /** Part `i`'s percussion power (its link group's), -0.5..+0.5; ignored while the power is linked. */
    void setPartPercussionPower (std::size_t i, float offset);
    /** The layer the UI edits (the dock, the kit and pad calls). Message thread. */
    void setEditedLayer (LayerId id) noexcept { editedLayer_ = id; }
    /** @return the song as the percussion layer composes it (dp::percussionView). */
    dp::SongStructure percussionStructure() const;

    // --- Kit editor (UI thread). The kit in effect is the loaded kit plus the
    // project's retouches (pads on/off, muted, redirected, notes, labels). They
    // are saved with the project (dp_kitedit); "Save as new kit" makes them a
    // permanent user kit. A shipped kit is never overwritten. ---
    enum class KitSaveResult
    {
        Ok,
        NoName,
        NotYourKit, // "Save" on a kit that is not a user kit
        WriteFailed
    };
    /** @return the kit in effect (the loaded kit plus the retouches). */
    dp::KitDef effectiveKit() const { return effectiveKit (edited()); }
    dp::KitDef effectiveKit (const Layer& L) const;
    /** @return the kit as loaded, without the retouches. */
    const dp::KitDef& baseKit() const { return edited().baseKit_; }
    /** @return a number that changes whenever the kit in effect changes (a cheap "has it moved?"). */
    unsigned kitRevision() const { return edited().kitRevision_.load (std::memory_order_relaxed); }
    /** @return whether the retouches make it differ from the loaded kit. */
    bool kitModified() const;
    /**
     * Retouch the kit in effect, repair it, and publish it (audio thread and
     * composition). Refused while the host plays.
     * @param edit receives the kit in effect.
     * @return false when refused.
     */
    bool editKit (const std::function<void (dp::KitDef&)>& edit);
    /** Drop the retouches: back to the kit as loaded. */
    void revertKit();
    /**
     * Save the kit in effect as a new user kit (fresh private id, never one that
     * already names a kit) and make it the loaded kit.
     * @param displayName the kit's name.
     */
    KitSaveResult saveKitAsNew (const juce::String& displayName);
    /** Save the kit in effect over the user kit being edited (never a shipped kit). */
    KitSaveResult saveKit();
    /** @return whether the loaded kit is a user kit (the one "Save" may overwrite). */
    bool loadedKitIsUser() const;
    /**
     * Move a user kit's file to the trash. If it was the loaded kit, the default
     * kit is loaded instead.
     * @return false when `id` is not a user kit.
     */
    bool deleteUserKit (const juce::String& id);

    // --- The sound of a pad (the sound editor, SE-17) ------------------------
    /**
     * The patch a pad of the kit in effect plays.
     * @param piece the pad.
     * @return the patch, or nullopt when the pad has no sound (MIDI only) or its patch is missing.
     */
    std::optional<dp::PatchDef> padPatch (dp::Piece piece) const;
    /**
     * Change the sound of a pad. A shipped patch is never changed: the first change makes
     * a user copy named `copyName`, and the pad plays the copy from then on (the kit becomes
     * modified). Each change is written to the user patch at once and heard from the next hit.
     * @param piece the pad.
     * @param edit what to change.
     * @param copyName the copy's name when one is made, e.g. "eKit-P1 snare (copy)".
     * @return false when the pad has no sound or the patch could not be written.
     */
    bool editPadPatch (dp::Piece piece, const std::function<void (dp::PatchDef&)>& edit, const juce::String& copyName);
    /**
     * Play another patch on a pad (the kit becomes modified).
     * @param piece the pad.
     * @param patchId any patch of the library.
     * @return false when no patch carries that id.
     */
    bool setPadPatch (dp::Piece piece, const juce::String& patchId);
    /**
     * A new user sound from an engine's defaults, written to the library and played on the pad.
     * @param piece the pad.
     * @param engine FM.
     * @param model a model of that engine.
     * @param name its name.
     * @return the new patch's id, or empty when it could not be written.
     */
    juce::String newPadPatch (dp::Piece piece, dp::EngineKind engine, const juce::String& model,
                              const juce::String& name);
    /**
     * A user copy of the pad's sound, played on the pad.
     * @param piece the pad.
     * @param name the copy's name.
     * @return the copy's id, or empty.
     */
    juce::String duplicatePadPatch (dp::Piece piece, const juce::String& name);
    /**
     * Rename the pad's sound, when it is a user one.
     * @param piece the pad.
     * @param name the new name (trimmed; empty is refused).
     * @return false for a shipped sound or an empty name.
     */
    bool renamePadPatch (dp::Piece piece, const juce::String& name);
    /**
     * Move the pad's user sound to the trash; the pad plays its sound in the kit as loaded again.
     * @param piece the pad.
     * @return false for a shipped sound.
     */
    bool deletePadPatch (dp::Piece piece);
    /**
     * Put a pad's card back as it starts: both routes, its default level, centre, dry,
     * Tune/Decay/Tone at 50, Solo and Mute off. Its sound is not changed.
     * @param piece the pad.
     */
    void resetPadSettings (dp::Piece piece);
    /**
     * Play the sound the loaded kit gives this pad again. A user sound it played stays in the library.
     * @param piece the pad.
     */
    void resetPadSound (dp::Piece piece);
    /**
     * Every pad of the kit as resetPadSettings, and with sounds also as resetPadSound: the
     * Mixer's "Reset all pad settings..." and "Reset all pad settings and sounds...".
     * @param sounds true to give each pad the loaded kit's sound again too.
     */
    void resetAllPads (bool sounds);
    /** What importing a .syx file did. */
    struct SysexImport
    {
        juce::StringArray ids;  // the new user sounds, in the file's order
        int outOfRange{ 0 };    // DX7 parameters the file set out of range, held in range
        bool badChecksum{ false };
        juce::String error;     // English; empty when sounds were imported
    };
    /**
     * Import a DX7 sysex file (a 32-voice bank or a single voice): each voice becomes a user
     * sound of the library, under a fresh id, its name as in the file. No pad changes.
     * @param file the .syx file.
     * @return the new sounds' ids, or an error.
     */
    SysexImport importSysex (const juce::File& file);
    /** What importing a .sf2 or an .sfz file did. */
    struct SoundFontImport
    {
        juce::StringArray kitIds; // one user kit per drum preset, in the file's order (an .sfz: one)
        juce::StringArray kitNames;
        juce::String error;       // English; empty when kits were made
        juce::StringArray warnings; // English: what of the file is not played (an .sfz's opcodes, a missing sample)
    };
    /**
     * Import a SoundFont 2 file: it is copied into the user library (so a project keeps playing
     * if the original moves) and each drum preset (its first drum bank of 128, 127 and 120, or every
     * preset when the file has none) becomes a user kit over the General MIDI layout, a pad for each key that has a
     * sample. The loaded kit does not change.
     * @param file the .sf2 file.
     * @param fromCatalog the catalogue kit the file was downloaded for, or nullptr: its name names the
     *        kits, its key map plays a piece on another key (or on none), its origin is kept in each kit.
     * @return the new kits, or an error.
     */
    SoundFontImport importSoundFont (const juce::File& file, const dp::CatalogKit* fromCatalog = nullptr);
    /**
     * Import an SFZ kit: the .sfz, the files it includes and the samples it plays (WAV, FLAC, AIFF,
     * Ogg) are copied into the user library, keeping their layout (a kit may reach up to two folders
     * above its .sfz, as "Programs/" beside "Samples/"), and become one user kit over the General
     * MIDI layout: a pad for each key that sounds, its regions' group and off_by as choke groups.
     * What the file asks that DrumPersona does not play is listed in the result's warnings.
     * The loaded kit does not change.
     * @param file the .sfz file.
     * @param fromCatalog the catalogue kit the file was downloaded for, or nullptr (as importSoundFont).
     * @return the new kit, or an error.
     */
    SoundFontImport importSfz (const juce::File& file, const dp::CatalogKit* fromCatalog = nullptr);
    /**
     * The kits installed from the catalogue.
     * @return (catalogue id, SHA-256 of the file installed) of each user kit that has an origin.
     */
    static std::vector<dp::InstalledCatalogKit> installedCatalogKits();
    /**
     * Give the kits installed from this catalogue kit the pads and strokes its map now adds, on the
     * samples already installed: nothing is downloaded, each kit keeps its id, and the pads the
     * user kept, retouched, muted or took out are left as they are.
     * @param kit the catalogue kit, as the index has it now (the same file: its SHA-256).
     * @return how many installed kits were refreshed.
     */
    int refreshCatalogKitMap (const dp::CatalogKit& kit);
    /**
     * Uninstall a catalogue kit: every kit made from it, the sounds they play and the SoundFont
     * file they use (unless another sound still plays it) go to the trash. A kit in use falls back
     * to the default kit.
     * @param catalogId the catalogue kit's id.
     * @return how many kits were removed.
     */
    int uninstallCatalogKit (const std::string& catalogId);
    /**
     * Whether a patch is the user's (it has a file in the user library).
     * @param patchId the patch's id.
     * @return true for a user patch.
     */
    static bool isUserPatch (const juce::String& patchId);
    /** A patch of the library as a picker lists it. */
    struct PatchEntry
    {
        juce::String id, name;
        dp::PatchCategory category;
    };
    /**
     * Every patch of the library (shipped and user), by name.
     * @return id, name and kind of each, sorted by name.
     */
    static std::vector<PatchEntry> patchList();
    /**
     * The patches as the sound pickers group them: one group per kind (every snare together),
     * kinds in drum-kit order, empty kinds left out.
     * @param names out: id -> displayed name.
     * @return (untranslated group title, ids by name) per kind.
     */
    static std::vector<std::pair<juce::String, juce::StringArray>>
    patchGroups (std::map<juce::String, juce::String>& names);
    /**
     * A message about the kit the project asked for (it was not found, so the
     * default kit is used), once.
     * @return the English message, or empty.
     */
    /**
     * What the last project load could not restore (a missing kit, style, drummer
     * or MIDI map), once: English keys, each to translate.
     * @return the notices, then empty until the next load.
     */
    juce::StringArray takeLoadNotices();

    // --- Preferences (how MIDI notes are named). Kept for every project (a file
    // in the user data folder) or in this project only; the project's wins. ---
    enum class PrefsScope
    {
        Global, // every project, this computer
        Project // this project only
    };
    /** @return the preferences in effect (the project's, else the global ones). */
    dp::Prefs prefs() const;
    /** @return where they come from. */
    PrefsScope prefsScope() const { return projectPrefs_ ? PrefsScope::Project : PrefsScope::Global; }
    /**
     * Keep preferences. Global writes the user file and drops this project's own
     * copy (so the global ones apply); Project keeps them in the project and
     * leaves the file alone.
     * @return false when the file could not be written.
     */
    bool setPrefs (const dp::Prefs& p, PrefsScope scope);
    /**
     * A note as the note list shows it: "60 . C4 . Do4 - Hi Bongo" (the number,
     * the name in the chosen notation and convention, the General MIDI name when
     * there is one, translated).
     * @param note 0..127.
     */
    juce::String noteLabel (int note) const;
    /** @return just the note's name in the chosen notation ("C4", "Do4"). */
    juce::String noteNameOnly (int note) const;
    // Import a drum .mid as a user Style. Reads the file with
    // juce::MidiFile, folds it via dp::styleFromMidi, writes the style XML into
    // the user styles dir and reloads the style picker. Returns a result message.
    juce::String importMidiFile (const juce::File& midiFile);
    /** What a MIDI import made: the new style's id (empty on failure) and the message to show. */
    struct StyleImport
    {
        juce::String id;
        juce::String message;
    };
    /**
     * Fold a drum .mid into a new user style (importMidiFile's work, with the id).
     * @param midiFile the clip.
     * @return the new style's id, or an empty id and why it failed; the message is translated.
     */
    static StyleImport importMidiStyle (const juce::File& midiFile);
    // Export the whole arrangement to a .mid. Composes every bar (UI
    // thread), renders Kit->Bridge MIDI + hi-hat CC, writes an SMF. Returns a
    // result message.
    /** What a song .mid holds: both layers (each on its channel), or one alone. */
    enum class MidiLayers
    {
        Both,
        Drums,
        Percussion
    };
    juce::String exportMidiFile (const juce::File& dest, double bpm, MidiLayers which = MidiLayers::Both);
    // Per-part MIDI (drag-export of a part, and import per part). Export: only the selected part's bars. Import: fold a
    // .mid into a user style and assign it as THIS part's style override.
    juce::String exportPartMidi (std::size_t partIndex, const juce::File& dest, double bpm);
    /**
     * Write one bar as it plays (both layers, each on its channel) to a .mid file.
     * @param bar the absolute bar.
     * @param dest the file (".mid" added when missing).
     * @param bpm the tempo when the host gave none.
     * @return what happened, for the user.
     */
    juce::String exportBarMidi (std::uint64_t bar, const juce::File& dest, double bpm);
    juce::String importMidiToPart (std::size_t partIndex, const juce::File& midiFile);

    // --- Styles built from a step grid --------------------------------------------------------
    // A grid is first a WORKING style: only the project holds it (it saves it with the parts that
    // use it, and registers it again on opening), and the style pickers list it. Writing it makes
    // it a file of the user's styles, under the same id, so the parts that use it keep it.

    /**
     * Make a working style from a grid.
     * @param grid the grid.
     * @param name its name (a default when empty).
     * @param suggestedPersona the drummer it is suggested with (id), or empty.
     * @return the new style's id, or an empty id and why (the message is translated).
     */
    static StyleImport workingStyleFromGrid (const dp::StyleGrid& grid, const juce::String& name,
                                             const juce::String& suggestedPersona);
    /**
     * Make a working style the style of a part (its group's). Refused when it is not on the song's grid.
     * @param id the working style (or any style) id.
     * @param partIndex the part.
     * @return the id, or an empty id and why.
     */
    StyleImport sendStyleToPart (const juce::String& id, std::size_t partIndex);
    /**
     * Write a working style in the user's styles, under its id; it is not a working style any more.
     * @param id the working style.
     * @param name its name; a name another style carries gets a number.
     * @return the id, or an empty id and why.
     */
    static StyleImport writeWorkingStyle (const juce::String& id, const juce::String& name);
    /**
     * Audition a grid in a loop, on its own clock: its own tempo and signature, the host's transport
     * (stopped, or playing a song) neither followed nor heard. The drums layer plays it, composed
     * by the drummer given (the Grid drummer by default: exactly the grid, no feel, no fills). The
     * loop starts at its first bar on the next block; another grid replaces it. Message thread.
     * @param grid the grid.
     * @param bpm the loop's tempo.
     * @param personaId the drummer's id, or empty for the Grid drummer.
     * @return empty when it started, else why not (translated).
     */
    juce::String startGridLoop (const dp::StyleGrid& grid, double bpm, const juce::String& personaId);
    /** Stop the loop: the host's transport is followed again. */
    void stopGridLoop() noexcept { gridLoopOn_.store (false, std::memory_order_release); }
    /** @return whether a grid loops now. */
    bool gridLoopActive() const noexcept { return gridLoopOn_.load (std::memory_order_acquire); }
    /** @return the working styles this project uses (the song's and its parts'), as the state saves them. */
    juce::String workingStylesInUse() const;
    /** Register the working styles a saved project carries (an id the library already has is left). */
    static void restoreWorkingStyles (const juce::String& saved);


    /** One bar as the Bar Lab shows it: what plays there, and the grid it plays on. */
    struct ViewBar
    {
        dp::Bar bar;
        std::uint16_t ticksPerBar{ 16 };
        std::uint8_t sigNum{ 4 }, sigDen{ 4 };
    };
    /**
     * The bars `count` bars from `firstBar` of one layer as they play: the export's path (its
     * worker's composer, each bar with the values it was played with, in the meter the host gave
     * it). Message thread; never touches the audio path.
     * @param id the layer.
     * @param firstBar the first absolute bar.
     * @param count how many bars.
     * @return one per bar; empty with no library, worker or supported meter.
     */
    std::vector<ViewBar> barsForView (LayerId id, std::uint64_t firstBar, std::size_t count) const;

    /**
     * @param id a layer.
     * @return its user's notes (the Bar Lab).
     */
    const dp::BarEdits& barEdits (LayerId id) const noexcept { return layer (id).barEdits_; }
    /**
     * Change a layer's notes: Undo keeps them as they were, the worker plays them from the next
     * bars. A change that changes nothing is not kept. Message thread.
     * @param id the layer.
     * @param what what it does, for Undo ("Add a note").
     * @param change the change.
     */
    void editBarNotes (LayerId id, const juce::String& what, const std::function<void (dp::BarEdits&)>& change);
    /** @return whether Undo has a note edit to take back. */
    bool canUndoBarNotes() const noexcept { return ! barUndo_.empty(); }
    /** @return whether Redo has a note edit to make again. */
    bool canRedoBarNotes() const noexcept { return ! barRedo_.empty(); }
    /** @return what Undo takes back, or empty. */
    juce::String barNotesUndoText() const { return barUndo_.empty() ? juce::String() : barUndo_.back().text; }
    /** @return what Redo makes again, or empty. */
    juce::String barNotesRedoText() const { return barRedo_.empty() ? juce::String() : barRedo_.back().text; }
    /** Take the last note edit back. */
    void undoBarNotes();
    /** Make the last note edit taken back again. */
    void redoBarNotes();
    /** How many note edits Undo keeps (for the session: never saved with the project). */
    static constexpr std::size_t kMaxBarUndo = 200;

    // Structure editing (UI thread). Each mutates structure_ and reconfigures
    // the worker so playback reflects the change.
    void addPart (dp::SectionKind kind);
    void removePart (std::size_t i);
    void movePart (std::size_t i, int dir);   // dir -1 up / +1 down
    void setPartKind (std::size_t i, dp::SectionKind kind);
    void setPartBars (std::size_t i, int bars); // ignored while the part is locked
    void setPartReps (std::size_t i, int reps); // ignored while the part is locked
    /**
     * Lock part i on the notes it plays now (the current Power, Accents and host
     * meter), or unlock it. A locked part ignores every composition setting; the
     * kit, bridge and Timing still apply.
     * @param i the part.
     * @param locked true to lock, false to unlock.
     * @return false when nothing changed (no such part, no worker, no meter yet).
     */
    bool setPartLocked (std::size_t i, bool locked);
    /**
     * Play part i's kicks on the 2nd kick and its snare strokes on the 2nd snare
     * (when the kit has them). A choice of drums, like the kit: a locked part follows it.
     * @param i the part.
     * @param on the flag.
     */
    void setPartSecondKickSnare (std::size_t i, bool on);
    /**
     * Half time for part `i` and its link group: the backbeat on 3.
     * Ignored while the part is locked.
     * @param i the part.
     * @param on the flag.
     */
    void setPartHalfTime (std::size_t i, bool on);
    /**
     * Phrase part i's groove over the bar in another meter (shared by its link group); refused on
     * a locked part.
     * @param i the part.
     * @param num the phrase's beats, 0 for none.
     * @param den its note value (2, 4, 8 or 16).
     */
    void setPartPhrase (std::size_t i, std::uint8_t num, std::uint8_t den);
    /**
     * The limbs part i's phrase over the bar moves (shared by its link group); refused on a locked
     * part.
     * @param i the part.
     * @param limbs all, the feet alone or the hands alone.
     */
    void setPartPhraseLimbs (std::size_t i, dp::PhraseLimbs limbs);
    /**
     * Power for part `i` and its link group: added to the Power dial
     * while the part plays. Ignored while the part is locked.
     * @param i the part.
     * @param offset -0.5..+0.5 (held in range).
     */
    void setPartPowerOffset (std::size_t i, float offset);
    /**
     * Part `i`'s Power at the end (its link group's): the power offset its last bar reaches, in a
     * straight line from its Part power. A value equal to its Part power stores no ramp.
     * @param i the part (a locked part keeps its notes: nothing changes).
     * @param end -0.5..+0.5 (held in range).
     */
    void setPartPowerEnd (std::size_t i, float end);
    /**
     * The style part `i` plays: its link group's override when it has one, else the global style.
     * @param i the part.
     * @return the style.
     */
    dp::StyleDef partStyle (std::size_t i) const;
    /**
     * The style pattern part `i` and its link group play ("" = each bar draws one). Ignored while
     * the part is locked.
     * @param i the part.
     * @param name a pattern of the part's style, or "".
     */
    void setPartStylePattern (std::size_t i, const juce::String& name);
    /**
     * How much part `i` and its link group use a style option (0 = off). Ignored while locked.
     * @param i the part.
     * @param name an option of the part's style.
     * @param amount 0..1 (held in range).
     */
    void setPartStyleOption (std::size_t i, const juce::String& name, float amount);
    // Per-part style/drummer override ("" clears it, inheriting the global).
    void setPartStyleOverride (std::size_t i, const juce::String& id);
    /**
     * The percussion style part `i`'s percussionist plays (its link group's), instead of the song's.
     * @param i the part.
     * @param id a percussion style id; empty: the song's.
     */
    void setPartPercussionStyle (std::size_t i, const juce::String& id);
    void setPartPersonaOverride (std::size_t i, const juce::String& id);
    // Per-part extras (link/trigger/fill flags/shuffle/timing). Each mutates the
    // structure and reconfigures the worker.
    void setPartTrigger (std::size_t i, int note);
    void setPartRf (std::size_t i, int mode);        // 0 inherit / 1 on / 2 off
    void setPartTf (std::size_t i, int mode);
    void setPartLink (std::size_t i, int target);   // -1 = unlinked
    /**
     * A new take for part `i`: other notes, the same settings (refused on a locked part and on a
     * part that plays its lead's notes). `wholeGroup`: every unlocked part of its link group.
     * @param i the part.
     * @param wholeGroup whether every part of its group takes a new take too.
     */
    void newPartTake (std::size_t i, bool wholeGroup);
    /**
     * Part `i` plays one of its listed takes again (dp::takesOf). Refused when locked.
     * @param i the part.
     * @param take the take's number.
     */
    void choosePartTake (std::size_t i, std::uint32_t take);
    /**
     * How a time reads in the takes and Undo lists: hh:mm:ss today, with the date on another day.
     * @param when the time (seconds since 1970).
     * @return the text.
     */
    static juce::String timeLabel (std::int64_t when);
    /**
     * Whether linked part `i` plays its lead's notes too, not only its settings. Refused on an
     * unlinked or a locked part.
     * @param i the part.
     * @param on the choice.
     */
    void setPartSameNotes (std::size_t i, bool on);

    // ---- Song shapes and the Song wizard (ProcessorShapes.cpp) ----
    /** @return every song shape (yours, then the shipped examples), each group by name. */
    static juce::StringArray shapeIds();
    /** @return whether shape `id` is one of the shipped examples. */
    static bool isShippedShape (const juce::String& id);
    /** @return shape `id`, or nullopt when there is none. */
    static std::optional<dp::SongShape> loadShape (const juce::String& id);
    /**
     * Save a shape of your own (user/shapes/): a new one gets a fresh id, one of yours is
     * overwritten; a shipped example is never touched.
     * @param s the shape.
     * @return its id, empty when it could not be written.
     */
    static juce::String saveShape (dp::SongShape s);
    /** Rename a shape of yours. @return false for an example, or when it could not be written. */
    static bool renameShape (const juce::String& id, const juce::String& name);
    /** Put a shape of yours in the trash. @return false for an example, or when it failed. */
    static bool deleteShape (const juce::String& id);
    /** @return the shapes this computer picked last and starred. */
    static dp::ShapePicks shapePicks();
    /** Keep the shapes this computer picked last and starred. */
    static void setShapePicks (const dp::ShapePicks& p);
    /** What the Song wizard creates. */
    struct WizardChoice
    {
        dp::SongShape shape;     // its parts (and the shape it came from: id, the last used)
        juce::String style;      // the song's style, empty to keep it
        juce::String drummer;    // the song's drummer, empty to keep it
        bool replace{ true };    // replace the parts, or add these at the end
        dp::ShapeLinks links{ dp::ShapeLinks::SameSettings };
    };
    /**
     * Create the song the wizard shows (Undo takes it back); refused while the host plays.
     * @param c the choice.
     * @return whether it was done.
     */
    bool applyWizard (const WizardChoice& c);
    /** @return the tempo the host played last (120 before it has played), for a song's duration. */
    double lastTempo() const
    {
        const double b = lastBpm_.load (std::memory_order_relaxed);
        return b > 0.0 ? b : 120.0;
    }
    /**
     * @param styleId the style to count in before the host has played (empty: the song's style).
     * @return quarter notes in a bar of the meter the host played last (the style's before).
     */
    double lastQuartersPerBar (const juce::String& styleId = {}) const;

    /** @return the project's choice for new parts. */
    NewPartLink newPartLink() const noexcept { return newPartLink_; }
    /**
     * Set how new parts relate to the earlier parts of their kind (kept with the project).
     * @param mode the choice.
     */
    void setNewPartLink (NewPartLink mode) noexcept { newPartLink_ = mode; }

    /**
     * @return the sentence saying which part edit Undo takes back; empty when there is none, or
     *         when the song has changed since (Undo would lose that change).
     */
    juce::String partsUndoText() const { return canUndoParts() ? undoHistory_.back().text : juce::String(); }
    /** @return the part edits Undo can take back, oldest first (none when the song changed since). */
    std::vector<PartsEdit> partsUndoHistory() const { return canUndoParts() ? undoHistory_ : std::vector<PartsEdit>{}; }
    /**
     * Take back the last part edit (adding, removing, moving, retyping or linking a part, a new
     * take): the song as it was just before it.
     * @return whether there was an edit to take back.
     */
    bool undoParts() { return canUndoParts() && undoPartsTo (undoHistory_.size() - 1); }
    /**
     * Go back to the song as it was before part edit `k` (partsUndoHistory), taking back it and
     * every edit after it.
     * @param k the edit.
     * @return whether it was done.
     */
    bool undoPartsTo (std::size_t k);
    void setPartColor (std::size_t i, const juce::String& hex); // "" = clear (type tint)
    // Per-part fill dials override. set = this part overrides the
    // drummer's fillDefaults; clear = inherit (drummer defaults / linked head).
    void setPartFillOverride (std::size_t i, const dp::FillDials& dials);
    /**
     * Set (or clear, with nullopt) part `i`'s intro override, on its group head.
     * @param i part index.
     * @param dials the intro to play, or nullopt to follow the drummer.
     */
    void setPartIntroOverride (std::size_t i, std::optional<dp::IntroDials> dials);
    /**
     * The intro part `i` plays: its override (or its link head's), else its drummer's.
     * @param i part index.
     * @return the resolved intro dials.
     */
    dp::IntroDials resolvedIntroDials (std::size_t i) const;
    /**
     * Set how the song ends when part `i` is its last part (shared by its link group); nullopt =
     * the drummer's. Refused while the host plays, as the intro.
     */
    void setPartOutroOverride (std::size_t i, std::optional<dp::OutroDials> dials);
    /** @return the part's ending: its own (or its link head's), else its drummer's. */
    dp::OutroDials resolvedOutroDials (std::size_t i) const;
    void clearPartFillOverride (std::size_t i);
    // The fill dials in effect for part `i`, resolving drummer defaults -> part
    // override -> linked head (what the fill dock shows). The drummer is the
    // part's persona override if any, else the global drummer.
    dp::FillDials resolvedFillDials (std::size_t i) const;
    // Structured (JSON) dump of the whole composed song: per part the resolved
    // settings (what it inherits, its fill triggers and dials), per bar every
    // event (tick, piece, limb, velocity, microTiming, fill flag). Off the audio
    // thread; the same compose path as playback and the .mid export. For
    // offline analysis of DrumPersona's output (musical invariants) -- a
    // companion to the .mid (the .mid is for the ear/DAW, the JSON for analysis).
    // Numbers carry 3 decimals (0..1 settings), 2 for ms and BPM.
    juce::String describeSongJson() const;
    /**
     * The pads the whole song strikes, through the kit (a muted pad is never struck, a
     * redirected hit lands on its target): the same bars as playback, the .mid export and
     * describeSongJson. UI thread; it composes the song, so call it on a change, not per frame.
     * @return one bit per piece.
     */
    std::bitset<dp::kNumPieces> songPads() const;
    // Whether part `i` has its own fill override (vs inheriting).
    bool partHasFillOverride (std::size_t i) const
    {
        const auto* p = structure_.at (i);
        return p && (editedLayer_ == LayerId::Percussion ? p->percussion.fillOverride : p->fillOverride).has_value();
    }
    // Per-part pocket override. Does NOT edit the drummer.
    void setPartPocketOverride (std::size_t i, const dp::PartPocket& pk);
    void clearPartPocketOverride (std::size_t i);
    // The pocket in effect for part `i` (part override -> linked head, else the
    // drummer's Feel folded into a PartPocket). What the pocket dock shows.
    dp::PartPocket resolvedPocket (std::size_t i) const;
    bool partHasPocketOverride (std::size_t i) const
    {
        const auto* p = structure_.at (i);
        return p
            && (editedLayer_ == LayerId::Percussion ? p->percussion.pocketOverride : p->pocketOverride).has_value();
    }

    // Per-part Habits tab: GhostLayer override (1b). Mirrors the pocket API.
    void setPartGhostLayerOverride (std::size_t i, const dp::GhostLayerElement& g);
    void clearPartGhostLayerOverride (std::size_t i);
    // The GhostLayer in effect for part `i` (part override -> linked head,
    // else the part's drummer's own GhostLayer, else nullopt = none).
    std::optional<dp::GhostLayerElement> resolvedGhostLayer (std::size_t i) const;
    bool partHasGhostLayerOverride (std::size_t i) const
    {
        const auto* p = structure_.at (i);
        return p && p->ghostLayerOverride.has_value();
    }

    // Per-part Tom pattern override (roll/amount only). Mirrors the ghosts API.
    void setPartTomPatternOverride (std::size_t i, const dp::TomPatternElement& t);
    void clearPartTomPatternOverride (std::size_t i);
    std::optional<dp::TomPatternElement> resolvedTomPattern (std::size_t i) const;
    bool partHasTomPatternOverride (std::size_t i) const
    {
        const auto* p = structure_.at (i);
        return p && p->tomPatternOverride.has_value();
    }

    // Per-part Zone (hi-hat bias slider, -1..+1; 0 clears it).
    void setPartZoneHat (std::size_t i, float z);
    void clearPartZoneHat (std::size_t i);
    std::optional<float> resolvedZoneHat (std::size_t i) const { return structure_.resolveZoneHat (i); }
    bool partHasZoneHat (std::size_t i) const
    {
        const auto* p = structure_.at (i);
        return p && p->zoneHat.has_value();
    }

    // More per-part single-float habits (Flam amount, cross-stick & rimshot
    // thresholds). 0 clears. resolved* falls back to the part's drummer's own.
    void setPartFlamAmount (std::size_t i, float v);
    void setPartCrossStickThr (std::size_t i, float v);
    void setPartRimshotThr (std::size_t i, float v);
    std::optional<float> resolvedFlamAmount (std::size_t i) const;
    std::optional<float> resolvedCrossStickThr (std::size_t i) const;
    std::optional<float> resolvedRimshotThr (std::size_t i) const;
    bool partHasHabitExtras (std::size_t i) const
    {
        const auto* p = structure_.at (i);
        return p && (p->flamAmount || p->crossStickThr || p->rimshotThr || p->accents);
    }

    // Diagnostics for the editor: current style's lane count + whether the last
    // setStyle actually loaded (so the UI can show if a change took effect).
    int styleLaneCount() const { return (int) style_.lanes.size(); }

    // Which pieces the loaded kit actually contains (for the pad grid: present
    // pads are live, absent ones draw as pale disabled placeholders).
    dp::PieceMask kitPieceMask() const
    {
        dp::PieceMask m;
        if (const auto k = edited().kit_.load())
            for (const auto& kp : k->pieces) m.set (kp.piece);
        return m;
    }

    /** What the rhythm visualizer draws right now (message thread). */
    struct RhythmFrame
    {
        dp::BarView view;       // the polygons; pads always listed, hits only when hasBar
        bool hasBar{ false };   // a composed bar has sounded (false before the first play)
        bool playing{ false };  // the host transport runs: show the playhead
        float phase{ 0.0f };    // the playhead inside the bar, 0..1
    };
    /**
     * The visualizer's data: the last sounding bar as polygons, in the host's
     * signature, over the pads the song can ever play (recomputed only when
     * the kit, a style or the structure changes).
     * @return the frame to draw.
     */
    RhythmFrame rhythmFrame (double leadSeconds = 0.0);
    /** @return how far ahead of the sound the visualizer draws, in ms (this computer's setting). */
    int visualOffsetMs() const { return globalPrefs_.visualOffsetMs; }
    /**
     * Set it and keep it in this computer's preferences file (never in the project).
     * @param ms clamped to dp::kVisualOffsetMinMs..kVisualOffsetMaxMs.
     */
    void setVisualOffsetMs (int ms);
    /** The visualizer window's saved size and place (juce window state string), kept for the session. */
    juce::String rhythmWindowState;
    /** The Bar Lab window's saved size and place, and whether its inspector is open (the session). */
    juce::String barLabWindowState;
    bool barLabInspectorOpen{ true };

private:
    std::uint32_t rhythmSeenBlocks_{ 0 };  // blockCount_ as rhythmFrame last saw it...
    juce::uint32 rhythmSeenAtMs_{ 0 };     // ...and when it last changed
    std::string rhythmKey_;                // what rhythmPads_ was computed for
    std::vector<dp::Piece> rhythmPads_;
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    void loadLibrary();
    // Edit the head of part i's link group, then recompose (ProcessorParts.cpp).
    template <class Edit> void editHead (std::size_t i, Edit&& edit);
    dp::PersonaDef personaFor (std::size_t i) const; // part's drummer, else global
    /**  the song as the edited layer plays it: the parts, or percussionView for the percussion. */
    dp::SongStructure editedSongView() const;
    dp::PersonaDef drummerInPart (std::size_t i) const; // personaFor in the part's moods (what plays)
    void loadThemes();                 // built-ins + user dir -> themes_
    void ensureUserTree();             // create the user dirs + drop examples (1st launch)

    // processBlock helpers, all audio-thread-safe (no alloc, no lock). Split out
    // so processBlock reads as its three phases: arm triggers, then emit bars.
    // Arm the trigger bar offset from any matching incoming NoteOn.
    // `notes` are the incoming NoteOn numbers, taken before the input is cleared.
    void armTriggersFromMidi (const int* notes, int count, std::int64_t rawBlockBar) noexcept;
    // Emit one scheduled hit into `midi` at `sampleOffset` via the Kit->Bridge
    // map, and OR the hit mask for the pads (dp::forEachHitInBlock picks when).
    // Its note-off goes one sample later, kept inside the block (`numSamples`).
    void emitHit (Layer& L, const dp::Event& ev, int sampleOffset, int numSamples, const dp::KitDef& kit,
                  const dp::BridgeDef& bridge, juce::MidiBuffer& midi) noexcept;
    // The hits of one block: MIDI out and, for the internal sound, queued on board_.
    void scheduleBlock (int numSamples, juce::MidiBuffer& midi);
    // Play the queued hits into the (cleared) audio buffer.
    void renderInternalSound (juce::AudioBuffer<float>& buffer) noexcept;
    // The pads a hit of `piece` cuts, by the bridge's choke groups (bit = Piece ordinal).
    static dp::PieceMask chokeMaskFor (dp::Piece piece, const dp::BridgeDef& bridge) noexcept;

    // The internal sound (each layer has its voicing, its board and its pads' mix).
    using KitSnapshot = Layer::KitSnapshot;
    using BridgeSnapshot = Layer::BridgeSnapshot;
    using VoicingSnapshot = Layer::VoicingSnapshot;
    using PadMixSnapshot = Layer::PadMixSnapshot;
    std::atomic<bool> internalSound_{ true };
    using MasterSnapshot = dp::RtSnapshot<dp::synth::MasterSettings>;
    MasterSnapshot master_; // read once per block by the audio thread
    void applyPadMix() noexcept;                         // audio thread, start of a block
    void applyPadMix (Layer& L, bool layerHeard) noexcept;
    void applyMaster() noexcept;                         // audio thread, start of a block
    static void setBit (dp::AtomicPieceMask& mask, dp::Piece piece, bool on) noexcept { mask.set (piece, on); }
    static bool bitOf (const dp::AtomicPieceMask& mask, dp::Piece piece) noexcept { return mask.test (piece); }
    void publishVoicing (Layer& L, const dp::KitDef& kit);
    /**
     * Point a pad of the kit in effect at a patch and publish the kit. Unlike editKit, also while
     * playing: the sound a pad plays is not a composition setting.
     * @param piece the pad.
     * @param patchId the patch.
     */
    void setPadVoice (dp::Piece piece, const std::string& patchId);
    /**
     * Write a user patch to the user library (its file is <id>.xml, or the file already carrying its id).
     * @param patch the patch.
     * @param isNew true for a patch just given a fresh id: no other file can carry it, so the
     *        folder is not searched (an import writes hundreds).
     * @return false when it could not be written.
     */
    static bool writeUserPatch (const dp::PatchDef& patch, bool isNew = false);
    // What the audio thread needs from the loaded style: its meter and its
    // subdivision, packed (num << 24 | den << 16 | subdivision) so setStyle can
    // change them without a data race. Updated by publishStyleGrid().
    std::atomic<std::uint32_t> styleGrid_{ 0 };
    void publishStyleGrid();
    // Host-automatable parameters, looked up once (no name search per block).
    std::atomic<float>* powerParam_{ nullptr };
    std::atomic<float>* percParam_{ nullptr };
    std::atomic<float>* timingParam_{ nullptr };
    std::atomic<float>* powerMinParam_{ nullptr };
    std::atomic<float>* powerMaxParam_{ nullptr };
    // The percussion layer's own (its Power is read only while unlinked) and the layers' Mute.
    std::atomic<float>* percPowerParam_{ nullptr };
    std::atomic<float>* percDensityParam_{ nullptr };
    std::atomic<float>* percTimingParam_{ nullptr };
    std::atomic<float>* simplifyParam_{ nullptr };
    std::atomic<float>* percSimplifyParam_{ nullptr };
    std::atomic<float>* percPowerMinParam_{ nullptr };
    std::atomic<float>* percPowerMaxParam_{ nullptr };
    std::atomic<float>* drumsMuteParam_{ nullptr };
    std::atomic<float>* percMuteParam_{ nullptr };
    std::atomic<float>* drumsVolumeParam_{ nullptr };
    std::atomic<float>* percVolumeParam_{ nullptr };
    std::array<float, 2> shownGain_{
        1.0f, 1.0f
    }; // audio thread: each layer's gain at the end of the last block (a ramp to the next)
    std::atomic<bool> powerLinked_{ true };
    std::atomic<float> percOffset_{ 0.0f };
    std::atomic<bool> mixAll_{ true };
    std::atomic<std::uint32_t> outputMute_{ 0 }, outputSolo_{ 0 }; // bit = output
    std::array<std::atomic<float>, dp::kNumOutputs> outputPeak_{};
    static void setBitOf (std::atomic<std::uint32_t>& bits, int output, bool on) noexcept
    {
        if (output < 0 || output >= dp::kNumOutputs) return;
        const auto bit = 1u << output;
        if (on)
            bits.fetch_or (bit);
        else
            bits.fetch_and (~bit);
    }
    // Each layer's sound per output, before it is added to the host's buses (audio thread).
    std::array<std::vector<float>, dp::kNumOutputs> outL_, outR_;
    /** Resolve layer `L`'s layout for the audio thread (per pad, per output). */
    void publishLayout (Layer& L);
    /** Hand the song to both workers (the percussion's as percussionView), with the parts' overrides when asked. */
    void restructure (bool overrides = false);
    /** Load layer `L`'s percussion style in effect and hand it to its worker. */
    void publishPercussionStyle (Layer& L);
    /**
     * The composition params the host's parameters give now: the one place they are read, for
     * playback, the stopped transport and every off-line view (wait-free: atomic loads only).
     * @param num the meter's numerator.
     * @param den the meter's denominator.
     * @param bpm the tempo (rounded to a whole BPM).
     * @return the params.
     */
    dp::ComposeParams hostComposeParams (std::uint8_t num, std::uint8_t den, double bpm) const noexcept
    { return hostComposeParams (LayerId::Drums, num, den, bpm); }
    /**
     * The same for one layer: the percussion's Power, Density (its percussion limit), Timing and
     * velocity bounds; linked, its Power is the drums' plus its offset.
     * @param id the layer.
     * @param num the meter's numerator.
     * @param den the meter's denominator.
     * @param bpm the tempo.
     * @return the params.
     */
    dp::ComposeParams hostComposeParams (LayerId id, std::uint8_t num, std::uint8_t den, double bpm) const noexcept;
    // Host position the next block should start at if playback is continuous;
    // a mismatch means start / locate / loop wrap. Audio thread only.
    double nextPpq_{ -1.0e9 };
    std::int64_t lastBarOffset_{ 0 }; // trigger offset of the previous block

    // The grid loop: one composed bar and the clock it plays on, published by the message thread;
    // the audio thread keeps its own position in it (never the host's).
    struct GridLoop
    {
        dp::Bar bar;
        double bpm{ 120.0 };
        std::uint16_t ticksPerBar{ 16 };
        std::uint8_t sigNum{ 4 }, sigDen{ 4 };
        std::uint64_t serial{ 0 }; // each start has its own: the clock goes back to the first bar
    };
    using GridLoopSnapshot = dp::RtSnapshot<GridLoop>;
    GridLoopSnapshot gridLoop_;
    std::atomic<bool> gridLoopOn_{ false };
    std::uint64_t gridLoopSerial_{ 0 }; // message thread: the last serial given
    double gridPpq_{ 0.0 };             // audio thread: where the loop is, in quarters since its start
    std::uint64_t gridSeen_{ 0 };       // audio thread: the serial it plays
    bool gridRunning_{ false };         // audio thread: the loop played the block before
    /**
     * The grid loop's block, if it is on: its hits, on its own clock. Audio thread; allocation-free.
     * @param numSamples the block's length.
     * @param midi the block's MIDI out.
     * @return true when the loop took the block (the host's transport is then not followed).
     */
    bool scheduleGridLoop (int numSamples, juce::MidiBuffer& midi) noexcept;
    std::int64_t stoppedBar_{ -1 }; // the bar last requested while stopped. Audio thread only.
    /** Stopped: request the window under the playhead once per bar (audio thread, wait-free). */
    void prepareWindowWhileStopped (const juce::AudioPlayHead::PositionInfo& pos) noexcept;
    // Last tempo / meter playback ran at (0 = never played), read by .mid
    // export so the file matches what was heard.
    std::atomic<double> lastBpm_{ 0.0 };
    std::atomic<std::uint16_t> lastSig_{ 0 }; // (num << 8) | den
    // The ONE source for every off-line view of the song (.mid export, song
    // report, analysis JSON): the params, tempo and meter playback last ran at
    // (style meter / fallback tempo if the transport never ran). Paired with
    // ComposeWorker::composeBars, so all of them match what plays.
    struct PlaybackContext
    {
        dp::ComposeParams params;
        double bpm{ 120.0 };
        std::uint16_t ticksPerBar{ 0 };
        std::uint32_t midiTicksPerBar{ 0 };
    };
    std::optional<PlaybackContext> playbackContext (double fallbackBpm) const;
    // Render bars [firstBar, lastBar) through the playback compose path into
    // SMF bytes (export starts at tick 0). `notesOut` gets the note count.
    std::vector<std::uint8_t> renderMidi (std::uint32_t firstBar, std::uint32_t lastBar, double fallbackBpm,
                                          std::size_t& notesOut, MidiLayers which = MidiLayers::Both) const;

    std::vector<dp::ThemeDef> themes_; // the built-ins, then user themes

    // Engine inputs (loaded once at construction).
    dp::StyleDef style_;
    dp::Prefs globalPrefs_; // the user file's, else the defaults
    std::optional<dp::Prefs> projectPrefs_; // this project's own, when it has them
    void loadGlobalPrefs();
    /** Copy the theme and language of the preferences in effect into themeName_ / langCode_. */
    void applyPrefsLook();
    juce::StringArray loadNotices_; // what the last project load could not restore
    // A style id the project names that this machine lacks: saved back unchanged.
    juce::String missingStyle_;
    // A state given off the message thread, applied there next (setStateInformation).
    juce::CriticalSection pendingLock_;
    juce::ValueTree pendingState_;
    juce::ValueTree savedState_; // the state as the message thread last kept it (pendingLock_)
    /**
     * The whole state, as getStateInformation saves it. Message thread only: it reads the song.
     * @return the state tree.
     */
    juce::ValueTree currentState();
    /**
     * Keep a copy of the state for a save from another thread.
     * @param state the state, built on the message thread.
     */
    void keepSavedState (const juce::ValueTree& state);
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>> (true);
    /** Apply a saved state (message thread). */
    void applyState (const juce::ValueTree& tree);
    /** The percussion layer's part of applyState: its player, kit, MIDI map, mood, style, mix, channel, power link. */
    void applyPercussionState (const juce::ValueTree& tree);
    void publishKit (const dp::KitDef& kit) { publishKit (edited(), kit); } // the edited layer's
    void publishKit (Layer& L, const dp::KitDef& kit); // audio thread (snapshot) + composition worker
    void loadDefaultKit() { loadDefaultKit (edited()); } // the embedded Standard kit
    void loadDefaultKit (Layer& L);
    bool ready_{ false };

    // The song's meter + tempo map, learned from the host as it plays (no
    // format sends the whole map). Written by processBlock only, read by the
    // worker and the exports. Declared BEFORE worker_: it outlives the worker.
    dp::TimeMap timeMap_;

    // The two players (ProcessorLayer.h): each its worker (lock-free bar cache composed off the
    // audio thread), kit, MIDI map and internal sound. Declared AFTER timeMap_: the workers read it.
    std::array<Layer, 2> layers_;
    LayerId editedLayer_{ LayerId::Drums }; // message thread
    /** Resolve the percussion style in effect and hand it to the worker (after a drummer or a choice changes). */
    void publishPercussionStyle();

    double sampleRate_{ 44100.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumPersonaProcessor)
};
