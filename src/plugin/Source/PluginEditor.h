// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "FramedTabs.h"
#include "SectionFold.h"
#include "SectionSummary.h"
#include "ValueSlider.h"

#include "PluginProcessor.h"
#include "PartSetupDock.h"
#include "FillDock.h"
#include "PocketDock.h"
#include "HabitsDock.h"
#include "DrummerEditorPanel.h"
#include "Theme.h"
#include "HoverTip.h"
#include "Localisation.h"
#include "MixerPanel.h"
#include "LayerPanels.h"
#include "GroupedPicker.h"
#include "IconTextButton.h"
#include "dp_model/kit_edit.hpp"
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <memory>

namespace dp::ui
{
class RhythmWindow;
class SoundWindow;
class SoundEditorPanel;
class KitLibraryWindow;
class OutputsWindow;
class BarLabWindow;
}
namespace dp
{
class HttpClient;
}

// fillGroupedPicker: the pickers with one sub-menu per group (styles, drummers, kits, sounds).
using dp::ui::fillGroupedPicker;

class DrumPersonaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DrumPersonaEditor (DrumPersonaProcessor&);
    ~DrumPersonaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Paint and lay out the scrollable content (called by the inner canvas that
    // lives inside the Viewport). layoutContent stacks the widgets at a given
    // width and sizes the canvas to the height it actually used -- the same
    // single-source-of-truth pattern JUCE's PropertyPanel uses (the holder's
    // updateLayout ends with setSize(width, y)); there is no duplicated height.
    void paintContent (juce::Graphics&);
    void layoutContent (int width);
    /**
     * The width the part rows get in the structure block.
     * @param structureWidth the block's width.
     * @return 56% of it, more when a row needs it and the tabs keep 300 px.
     */
    static int structureLeftWidth (int structureWidth);
    static constexpr int kColumnHeaderH = 16; // the column header band over the part rows
    static constexpr int kToolLineH = 52;     // the Bar Lab / Song wizard line: twice the usual button height
    static constexpr int kPartsButtonGap = 8; // between Add part's line and the Bar Lab / Song wizard line
    void padClicked (juce::Point<int> pos); // hit-test the pad grid, audition + flash

    /**
     * Fold a drum .mid into a new user style and refresh the style picker (the
     * Import button's work, minus the file chooser and the message box).
     * @param midiFile the clip to import.
     * @return the user-facing outcome message.
     */
    juce::String importMidi (const juce::File& midiFile);

    /**
     * The pad grid's header: "Pads  (<kit display name>)".
     * @return the header text (never the kit's private id).
     */
    juce::String padsTitle();

    // Rebuild the part rows after the processor replaced the structure (e.g. a
    // project reload restored a saved arrangement).
    void refreshStructure() { rebuildPartRows(); }

    /** @return whether the kit editor is on (the pads edit instead of playing). */
    bool isKitEditMode() const { return kitEditMode_; }
    /**
     * Turn the kit editor on or off. Refused (stays off) while the host plays.
     * @param on the wish.
     */
    void setKitEditMode (bool on);

    /**
     * Grey out (and make read-only) everything that cannot change while the host
     * plays: the song structure, the Part panel, the style / drummer / kit
     * pickers, the drummer editor, the import and the exports. Power, Percussion,
     * Timing, Accents, the MIDI map, the theme, the language and the pad
     * audition stay live. Called by the timer; safe to call at any time.
     */
    void refreshTransportLock();

    /**
     * Grey what a locked part ignores: the Pocket, Habits and Fill tabs and the
     * composition fields of Part setup, for the selected part. The transport
     * lock still wins (both grey). Safe to call at any time.
     */
    void refreshPartLock();

    /**
     * Whether `c` is greyed because the selected part is locked.
     * @param c a component of the editor.
     * @return true when it sits in a tab the lock greys.
     */
    bool isPartLocked (const juce::Component* c) const;

    /** Re-resolve every TRANS() string in place, after a language change. */
    void rebuildUiText();

    /** Apply the processor's theme and language (after Prefs or a project load). */
    void applyPrefsLook();

    /** @return the part the right-hand tabs act on. */
    std::size_t selectedPart() const { return selectedPart_; }
    /** @return the open sound editor's panel, or nullptr when it was never opened (tests). */
    dp::ui::SoundEditorPanel* soundPanel();

    /**
     * Whether `c` is greyed because the host is playing.
     * @param c a component of the editor.
     * @return true when it is, or sits inside, a locked control.
     */
    bool isTransportLocked (const juce::Component* c) const;

    /**
     * The controls that lock while the host plays (the single list).
     * @return their pointers.
     */
    std::vector<juce::Component*> transportLockedComponents();

    /**
     * Rename a drummer on this computer (the Rename dialog's OK), then show the
     * name everywhere: both drummer pickers, the status line and the tooltip.
     * @param id the drummer's internal id.
     * @param name the wanted name; empty goes back to the shipped one.
     * @return what the processor did.
     */
    DrumPersonaProcessor::RenameResult applyDrummerName (const juce::String& id, const juce::String& name);

    // Item ids of the two menus (drummerMenu, midiMenu).
    enum : int
    {
        kDrummerRename = 1,
        kDrummerNew,
        kDrummerEdit,
        kDrummerFromMidi,
        kMidiImport = 1,
        kMidiExport,
        kMidiExportDrums,
        kMidiExportPerc,
        kMidiAnalysis,
        kMidiMapBase = 100 // + the map's index in bridgeIds_
    };
    /** @return the Drummer menu: Rename, then the custom drummers (greyed while the host plays). */
    juce::PopupMenu drummerMenu() const;
    /** @param itemId a drummerMenu item (0 = dismissed); acts on it. */
    void chooseDrummerMenuItem (int itemId);
    /** @return the MIDI and reports menu: the maps (ticked), import, export, analysis. */
    juce::PopupMenu midiMenu() const;
    /** @param itemId a midiMenu item (0 = dismissed); a map is live, the rest waits for the stop. */
    void chooseMidiMenuItem (int itemId);
    /** @return the MIDI and reports button's text (the map in use). */
    juce::String midiMenuButtonText() const { return midiMenuBtn_.getButtonText(); }

    /** @return whether the header logo loaded. */
    bool hasLogo() const { return logo_.isValid(); }
    /** @return where the header draws the logo (the header's height high, the picture's proportions wide). */
    juce::Rectangle<int> logoBounds() const { return logoArea_; }

private:
    void timerCallback() override; // polls currentBar_ to move the highlight

    DrumPersonaProcessor& processor_;
    // Install the project's UI language before ANY widget member below is built:
    // the tab docks are members, constructed before the editor's body runs.
    // (Members initialise in declaration order: keep this right after processor_.)
    bool languageInstalled_{ (dp::i18n::applyLanguage (processor_.langCode_), true) };

    dp::ThemeDef theme_;               // current theme (colours for paint())
    dp::theme::DpLookAndFeel lnf_;     // themed look, set on this editor
    // Constructor steps, one per area of the window (each adds its widgets to canvas_).
    void buildGlobalControls();    // dials, style and drummer pickers, custom-drummer buttons
    void buildKitThemePickers();   // kit, MIDI map and theme pickers
    void buildHeaderControls();    // language button, loaded-assets line, build stamp
    void buildPartAndBarControls(); // Add part + the (hidden) bar editor controls
    void applyTheme();                 // rebuild lnf_ from processor theme + repaint
    void tintSongTools();              // Bar Lab and Song wizard: the accent in Console, the look's own otherwise

    void applyMainTips(); // tooltips of the global dials and pickers (set + re-translate)
    void applyKitTexts();              // the kit controls' words (set + re-translate)

    ValueSlider powerSlider_, percSlider_, timingSlider_;
    TipLabel powerLabel_, percLabel_, timingLabel_;
    // Accents (complexity): a composition setting, not a host parameter.
    ValueSlider accentsSlider_, simplifySlider_;
    TipLabel accentsLabel_, simplifyLabel_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> simplifyAttach_;
    juce::ComboBox styleBox_, personaBox_;
    juce::Rectangle<int> globalTitleArea_;     // "Global controls" title, painted like the Parts title
    // The three sections' folds and cards (painted behind their controls), in canvas coordinates.
    SectionFold globalFold_{ "section.global", "Global controls" }; // named in rebuildUiText
    SectionFold partsFold_{ "section.parts", "Parts" }; // named in rebuildUiText
    SectionFold padsFold_{ "section.pads", "Pads" }; // named in rebuildUiText
    juce::Rectangle<int> globalCard_, partsCard_, padsCard_;
    static constexpr float kSectionTitlePx = 19.0f; // the three section titles (16 px + 20 %)
    static constexpr int kSectionTitleH = 30;        // their title bars
public:
    static constexpr int kSectionTitleHForTest = kSectionTitleH;

private:
    static constexpr int kFoldedPartsExtraH =
        14; // the first row of dots under the part letters, in the folded Parts bar (each further row adds its own)
    /** Show each section's controls only while it is open (and its own mode wants them). */
    void applySectionVisibility();
    /** Wire the three folds: their state from the project, their chevrons and title bars. */
    void buildSectionFolds();
    /** Paint the three cards, in the theme's section colours. */
    void paintCards (juce::Graphics&);
    juce::TextButton drummerMenuBtn_; // Drummer menu: rename, the custom drummers
    juce::TextButton midiMenuBtn_; // MIDI and reports menu; names the map in use
    void refreshMidiMenuButton(); // the button names the MIDI map in use
    void importMidiDialog(); // MIDI file -> a user style
    void exportMidiDialog (
        DrumPersonaProcessor::MidiLayers which = DrumPersonaProcessor::MidiLayers::Both); // the song -> a .mid
    void exportAnalysisDialog(); // the song -> the analysis JSON
    void openRenameDrummer(); // the Rename dialog
    void applyDrummerTip(); // the drummer picker's tooltip (+ its shipped name)
    void applyStyleTip();   // the style picker's tooltip (+ the drummers it suggests)
    juce::StringArray styleIds_, personaIds_; // picker index -> asset id (labels shown)
    juce::String padsTitleKit_, padsTitle_; // padsTitle() cache, keyed by the loaded kit id
    juce::StringArray kitIds_; // kit picker index -> kit id
    juce::StringArray bridgeIds_; // bridge picker index -> bridge id
    TipLabel styleBoxLabel_, personaBoxLabel_;
    // The song's mood, under the drummer: item 1 = Normal, item k + 2 = moodIds_[k].
    TipLabel moodBoxLabel_;
    juce::ComboBox moodBox_;
    juce::StringArray moodIds_;
    juce::String moodListFor_, moodShown_; // the drummer moodIds_ was listed for, the mood it shows
    void rebuildMoodPicker(); // the global drummer's song moods, the song's one selected
    // The percussion style (a percussionist's rhythm), beside the mood, under the style: shown
    // only while a percussionist plays.
    TipLabel percussionBoxLabel_;
    juce::ComboBox percussionBox_;
    juce::StringArray percussionIds_;
    juce::String percussionListFor_; // the drummer and style percussionIds_ was listed for
    void rebuildPercussionPicker(); // its styles by family, the percussionist's starred

    juce::ComboBox kitBox_;
    TipLabel kitBoxLabel_, bridgeBoxLabel_;
    juce::Image logo_; // the header pictogram (an alpha mask)
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<Attachment> powerAttach_, percAttach_, timingAttach_;
    // In-editor tooltips. Replaces juce::TooltipWindow, which never
    // shows inside Reaper's plugin embed (see HoverTip.h for why).
    HoverTip hoverTip_;

    juce::Rectangle<int> structureArea_; // where the parts list is drawn
    juce::Rectangle<int> logoArea_, titleArea_; // header: logo + title
    juce::Rectangle<int> headerArea_; // the band of the header, edge to edge (tests)
    int lastPlayingPart_{ -1 }; // for cheap repaint-on-change
    int playingRep_{ -1 }; // the repeat of the playing part (0-based), -1 when none
    int layoutDotRows_{ 1 }; // the rows of dots the folded Parts bar was laid out for
    // What a folded section shows in its title bar (empty rectangles while it is open), and the
    // text last drawn there, so the timer repaints it only when it changed.
    juce::Rectangle<int> globalSummaryArea_, partsSummaryArea_;
    juce::String drawnGlobalSummary_, drawnPartsSummary_;
    /** The initials of the parts, one per part, in the current language. */
    juce::StringArray partInitials() const;
    /** The parts as the folded Parts bar marks them: letter, repeats, and where the playback is. */
    std::vector<dp::ui::PartMark> partMarks() const;

public:
    juce::Rectangle<int> globalSummaryAreaForTest() const { return globalSummaryArea_; }
    juce::Rectangle<int> partsSummaryAreaForTest() const { return partsSummaryArea_; }
    /** @return the band the header (logo, title, buttons) stands on, edge to edge (tests). */
    juce::Rectangle<int> headerAreaForTest() const { return headerArea_; }
    std::vector<dp::ui::PartMark> partMarksForTest() const { return partMarks(); }

private:
    /**
     * The room a folded section's summary has in its title bar: centred on the bar (so the three
     * summaries share one centre, whatever their titles), as wide as the bar less twice the room the
     * section's own title needs.
     * @param bar the section's title bar.
     * @param titleWidth the width its title and what sits beside it take, from the bar's left edge.
     * @return the room.
     */
    juce::Rectangle<int> summaryZone (juce::Rectangle<int> bar, int titleWidth) const;
    /** The style, drummer and kit as the pickers show them, for the folded Global card. */
    juce::String globalSummaryText() const;
    /** Redraw the folded sections' summaries if what they say has changed; keep their descriptions for screen readers. */
    void refreshSummaries();
    int songPadsTicks_{ 15 }; // timer ticks since the mixer last read the song's pads (15 = read now)

    juce::OwnedArray<class PartRow> partRows_;
    juce::TextButton addPartBtn_;
    juce::TextButton newLinkBtn_;  // ▾ beside Add part: how new parts link
    dp::ui::IconTextButton wizardBtn_{
        dp::ui::IconTextButton::sparkleIcon()
    }; // Song wizard...: a whole song from a shape
    void openSongWizard();         // the Song wizard, in its own window
    dp::ui::IconTextButton barLabBtn_{
        dp::ui::IconTextButton::notesIcon()
    }; // Bar Lab: the song's bars, note by note, in its own window
    std::unique_ptr<dp::ui::BarLabWindow> barLabWin_;
    void openBarLab();
    /** @return a pad's name on a layer's kit (its label, else the piece's name). */
    juce::String layerPadLabel (dp::plug::LayerId id, dp::Piece p) const;
    juce::Label undoNote_;         // what Undo takes back
    juce::TextButton undoPartsBtn_; // Undo the last part edit
    juce::TextButton undoListBtn_;  // ▾ beside Undo: the last edits, to go back further
    void showUndoList();            // the last part edits, newest first
    void applyAddPartTip();         // Add part's tooltip, with the project's link choice
    void showNewLinkMenu();         // the three link choices, the current one ticked
    void refreshUndoBar();          // the note and its button, shown while there is an edit to undo
    void rebuildPartRowsLater (std::size_t selectAfter); // after a row's own control changed
    std::unique_ptr<juce::FileChooser> chooser_;
    void rebuildPartRows(); // recreate rows after a structure edit
    void rebuildStylePicker (const juce::String& selectId = {}); // repopulate style menu
    void rebuildPersonaPicker (const juce::String& selectId = {}); // repopulate drummer menu
    void openDrummerEditor (DrummerEditorPanel::Mode mode); // launch New/Edit dialog
    void openDrummerFromMidi(); // pick .mid(s) -> analyse -> editor

    // --- Kit editor (PluginEditorKit.cpp). Off, the pads play and the screen is as
    // before; on, a click on a pad opens its menu and a toolbar shows. ---
    static constexpr int kKitToolbarH = 36;
    static constexpr int kMixerBarH = 30; // a row of the pads' bar: what the title bar has no room for
    /**
     * Lay the pads' title bar out, right to left, and what does not fit there (and the mixer's
     * controls) on rows of the pads' bar under it, left to right.
     * @param area the pads' band (its title bar on top).
     * @param apply false: only count the bar's rows (the band's height comes first).
     * @return the bar's rows.
     */
    int layoutPadsBars (juce::Rectangle<int> area, bool apply);
    /** @return the pads' title and its "modified" pill, with the gap after them. */
    int padsTitleWidth();
    int padsBarRows_ = 0; // the pads' bar rows (layoutPadsBars), under the title bar
    bool kitEditMode_{ false };
    juce::ToggleButton editKitToggle_;
    juce::ToggleButton showPercToggle_; // Show percussion: the slots' pads after the drum pads
    juce::TextButton kitSaveAsBtn_, kitSaveBtn_, kitRevertBtn_, kitDeleteBtn_, kitListBtn_, kitChokeBtn_, kitImportBtn_,
        kitLibraryBtn_, prefsBtn_, aboutBtn_;
    std::unique_ptr<juce::FileChooser> kitChooser_;
    juce::Label kitWarnLabel_;
    // The mixer takes the place of the pads: a card per pad (route, level, pan). Pads / Mixer picks one.
    bool mixerMode_{ false };
    juce::TextButton padsModeBtn_, mixerModeBtn_, mixerResetBtn_, mixerOutputsBtn_;
    juce::ToggleButton internalSoundToggle_; // all of the internal sound, on or off
    juce::Label midiOnlyLabel_; // shown instead of that switch on a kit with no voice
    dp::ui::MixerPanel mixer_{ processor_ };
    // The two layers of Global controls: the drums' header (their widgets are the editor's own) and
    // the percussion's whole column (LayerPanels.h).
    dp::ui::LayerHeader drumsHeader_{ processor_, DrumPersonaProcessor::LayerId::Drums };
    dp::ui::PercussionPanel percPanel_{ processor_ };
    /** Fold or open a Global column; folding the last open one folds Global controls. */
    void foldColumn (bool drums);
    /** A click anywhere in a column (its Mute, Solo, link and fold aside) makes its layer the edited one. */
    struct LayerClicks : juce::MouseListener
    {
        std::function<void (const juce::MouseEvent&)> onDown;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (onDown) onDown (e);
        }
    };
    LayerClicks drumsClicks_, percClicks_;
    // The Pads card shows the edited layer's pads (with two layers): Drums | Perc in its header.
    juce::TextButton padsDrumsBtn_, padsPercBtn_;
    juce::TextButton dockDrumsBtn_, dockPercBtn_; // the same choice, beside the part name: the tabs edit that layer
    juce::Rectangle<int> drumsColumnArea_; // the drums' column frame (with two layers), canvas coordinates
    /**
     * Make a layer the edited one: the pads, the mixer, the kit tools and the sound editor show it.
     * @param id the layer.
     */
    void activateLayer (DrumPersonaProcessor::LayerId id);
    void buildMixerControls();
    void setMixerMode (bool on);
    juce::TextButton rhythmBtn_; // opens the rhythm visualizer, right of the "Pads (kit)" title
    std::unique_ptr<dp::ui::RhythmWindow> rhythmWin_;
    std::unique_ptr<dp::ui::SoundWindow> soundWin_; // the sound editor (SE-17), one window for any pad
    std::unique_ptr<dp::ui::KitLibraryWindow> kitLibWin_; // "Kit library...": created on first open, kept
    std::unique_ptr<dp::ui::OutputsWindow> outputsWin_;   // "Outputs...", from the Mixer view
    // The dialogs it opened (launchAsync: they own themselves): closed with the editor, as their
    // panels hold the processor by reference.
    juce::Array<juce::Component::SafePointer<juce::DialogWindow>> dialogs_;
    dp::KitDef kitView_; // the kit in effect, as the pads draw it
    unsigned kitViewRevision_{ 0 };
    juce::String starredKitFor_;      // the drummer whose suggested kit the kit picker stars
    juce::StringArray kitsToInstall_; // the catalogue ids of the kit picker's suggested kits not installed
    juce::String starredDrummersFor_; // the style whose suggested drummers the drummer picker stars
    void rebuildKitPicker(); // the kit list (a saved or deleted kit changes it)

public:
    /**
     * Import a SoundFont file as user kits, load the first one and say what came of it
     * (the kit toolbar's Import .sf2... calls it once a file is chosen).
     * @param file the .sf2 file.
     */
    void importSoundFontFile (const juce::File& file);
    /** Opens the file chooser of Import .sf2... (the toolbar button and the kit picker's entry); a test replaces it. */
    std::function<void()> openSoundFontChooser;
    /** The kit picker's item id of "Import .sf2...", after the kits. */
    static constexpr int kKitImportItem = 100000;
    /** The kit picker's item id of "Install new kits...", after "Import .sf2...". */
    static constexpr int kKitLibraryItem = 100001;
    /** The kit picker's item ids of the suggested kits not installed: this, plus their index. */
    static constexpr int kKitSuggestItem = 100010;
    /**
     * Opens the "Kit library..." window (the toolbar button and the kit picker's entries).
     * @param check a catalogue kit's id to check in it, ready to install (a suggested kit); none when empty.
     */
    void openKitLibrary (const juce::String& check = {});
    /** @return the kit library's window, or nullptr before it was opened once (tests). */
    dp::ui::KitLibraryWindow* kitLibraryWindow() { return kitLibWin_.get(); }
    /** Opens the "Outputs..." window (the Mixer view's button). */
    void openOutputs();
    /** @return the outputs window, or nullptr before it was opened once (tests). */
    dp::ui::OutputsWindow* outputsWindow() { return outputsWin_.get(); }
    /**
     * The kit picker's tip: what the picker is, then, for a kit from the catalogue, its author,
     * licence and source page.
     * @param kit the loaded kit.
     * @return the tip.
     */
    static juce::String kitTooltip (const dp::KitDef& kit);
    /** Makes the kit library's network; a test replaces it with a fake. */
    std::function<std::shared_ptr<dp::HttpClient>()> makeHttpClient;
    /** The Mixer's "Reset all..." menu items. */
    enum ResetAllItem : int
    {
        kResetAllSettings = 1,
        kResetAllSettingsAndSounds = 2,
    };
    /**
     * What a pick in the Mixer's "Reset all..." menu does: asks first, then resets every pad.
     * @param item kResetAllSettings or kResetAllSettingsAndSounds.
     */
    void resetAllPadsPicked (int item);
    /** Asks before resetting every pad and answers true to go on; a test replaces it. */
    std::function<void (bool sounds, std::function<void (bool)>)> confirmResetAllPads;

private:
    juce::Rectangle<int> padGridArea() const; // the pads themselves (below header and toolbar)
    /** @return how many pads the grid, the mixer and the pad list show: the drum pieces, then the percussion slots with Show percussion. */
    int shownPads() const { return processor_.showPercussion_ ? dp::kNumPieces : dp::kNumDrumPieces; }
    /** Show or hide the percussion slots' pads (Show percussion); the project keeps it. */
    void setShowPercussion (bool on);
    void buildKitControls();
    void layoutKitControls();
    void paintPads (juce::Graphics&);
    void refreshKitView(); // re-read the kit in effect and redraw
    void refreshKitControls(); // button states, the "modified" mark
    void showPadMenu (dp::Piece, juce::Rectangle<int> screenArea);
    void kitEdited (const std::vector<dp::Piece>& reset); // after any retouch
    void chooseKit (int selectedId); // the kit picker's change, asking first when needed
    void askKitName (const std::function<void (const juce::String&)>& onName);
    void openNoteDialog (dp::Piece);
    /** The kit's choke groups window; with a pad, a new group starts with it. */
    void openChokeGroups (std::optional<dp::Piece> startWith);
    void openKitList();
    void openRhythm(); // the rhythm visualizer window (created once, shown again after a close)
    void openSound (dp::Piece piece); // the sound editor window, on this pad
    void openPrefs();
    void openAbout();
    juce::String padLabelOf (dp::Piece) const;
    bool transportLocked_{ false }; // the lock state last applied
    bool transportLockApplied_{ false }; // false = apply again (rows were rebuilt)
    bool initDone_{ false }; // gate resized()-writes until restore done

    // Pad grid: per-piece flash level (0..1), decayed each timer tick. The audio
    // thread sets hit bits; the Timer reads them and bumps the matching pad.
    std::array<float, dp::kNumPieces> padFlash_{};
    juce::Rectangle<int> padArea_; // where the pad grid is drawn

    // Scroll: all content lives on an inner canvas inside this Viewport, so when
    // the window is shorter than the content the user scrolls vertically.
    struct Canvas : juce::Component
    {
        DrumPersonaEditor& ed;
        explicit Canvas (DrumPersonaEditor& e) : ed (e) {}
        void paint (juce::Graphics& g) override { ed.paintContent (g); }
        void resized() override { ed.layoutContent (getWidth()); }
        void mouseDown (const juce::MouseEvent& e) override { ed.padClicked (e.getPosition()); }
    };
    juce::Viewport viewport_;
    Canvas canvas_{ *this };

    // The Part panel (2-column layout, zone 2): a native TabbedComponent holding
    // the Pocket and Fill docks (both per-part). It owns tab rendering (the
    // active tab is obvious via the LookAndFeel) and shows/hides content itself.
    PocketDock pocketDock_{ processor_ };
    HabitsDock habitsDock_{ processor_ };
    FillDock fillDock_{ processor_ };
    PartSetupDock partSetupDock_{ processor_ };
    dp::ui::FramedTabs rightTabs_{ juce::TabbedButtonBar::TabsAtTop };
    std::size_t selectedPart_{ 0 };
    juce::Rectangle<int> rightHeaderArea_; // painted: part label
    void selectPart (std::size_t i); // row clicked -> panel follows

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumPersonaEditor)
};
