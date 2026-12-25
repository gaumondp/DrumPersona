// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginEditor.h"
#include "PartRow.h"
#include "SongWizardPanel.h"
#include "RhythmPanel.h"
#include "BarLab.h"
#include "SoundEditor.h"
#include "KitLibraryWindow.h"
#include "OutputsWindow.h"
#include "Localisation.h"
#include "Readout.h"
#include <DrumPersonaArt.h>

namespace
{
// A picker label is "DisplayName — desc"; a title wants just the name.
juce::String nameBefore (const juce::String& label)
{
    const auto dash = label.indexOf (juce::String::fromUTF8 (" \xE2\x80\x94 "));
    return dash > 0 ? label.substring (0, dash).trim() : label;
}

}

void DrumPersonaEditor::buildGlobalControls()
{
    auto setupDial = [this] (juce::Slider& s, TipLabel& lab, const juce::String& name) {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 20); // tooltip: applyMainTips()
        // The wheel scrolls the window, not the dial (ValueSlider; Cmd/Ctrl + wheel sets it).
        canvas_.addAndMakeVisible (s);
        lab.setText (name, juce::dontSendNotification);
        lab.setJustificationType (juce::Justification::centred);
        lab.tipFrom (s); // hovering the caption explains the dial
        canvas_.addAndMakeVisible (lab);
    };
    setupDial (powerSlider_, powerLabel_, TRANS ("Power"));
    setupDial (percSlider_, percLabel_, TRANS ("Percussion"));
    setupDial (timingSlider_, timingLabel_, TRANS ("Timing"));

    powerAttach_ = std::make_unique<Attachment> (processor_.apvts, "power", powerSlider_);
    percAttach_ = std::make_unique<Attachment> (processor_.apvts, "percussion", percSlider_);
    timingAttach_ = std::make_unique<Attachment> (processor_.apvts, "timing", timingSlider_);

    // Accents: how busy and ornamented every drummer plays (its accent doses),
    // 0..200%, 100% = each drummer as authored. Saved with the project; a part
    // can override it in its Habits tab. Not automatable (composition setting).
    setupDial (simplifySlider_, simplifyLabel_, TRANS ("Simplify"));
    simplifySlider_.setComponentID ("drums.simplify");
    simplifySlider_.setDoubleClickReturnValue (true, 0.0);
    simplifyAttach_ = std::make_unique<Attachment> (processor_.apvts, "simplify", simplifySlider_);
    setupDial (accentsSlider_, accentsLabel_, TRANS ("Accents"));
    accentsSlider_.setRange (0.0, 2.0, 0.01);
    dp::ui::hundredsReadout (accentsSlider_, "%");
    accentsSlider_.setDoubleClickReturnValue (true, 1.0);
    accentsSlider_.setValue (processor_.accents_.load(), juce::dontSendNotification);
    accentsSlider_.updateText();
    accentsSlider_.onValueChange = [this] {
        processor_.setAccents ((float) accentsSlider_.getValue());
        habitsDock_.setPart (selectedPart_); // a part that inherits shows the new value
    };

    // Style / drummer pickers (the whole embedded library). Changing one
    // reconfigures the compose worker live.
    // The pickers SHOW a human label grouped into REAL sub-menus (hover a
    // family/category to expand its list, native PopupMenu behaviour: it stays
    // open until a pick or a click outside). The selected VALUE is the asset id;
    // styleIds_/personaIds_ map the chosen item id back to the id.
    rebuildStylePicker();
    rebuildPersonaPicker();
    styleBox_.onChange = [this] {
        const int i = styleBox_.getSelectedId() - 1;
        if (i >= 0 && i < styleIds_.size()) processor_.setStyle (styleIds_[i]);
    };
    personaBox_.onChange = [this] {
        const int i = personaBox_.getSelectedId() - 1;
        if (i >= 0 && i < personaIds_.size()) processor_.setPersona (personaIds_[i]);
        applyDrummerTip();
    };
    canvas_.addAndMakeVisible (styleBox_);
    canvas_.addAndMakeVisible (personaBox_);
    // Rename and the custom drummers live in one menu beside the picker.
    drummerMenuBtn_.onClick = [this] {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        dp::theme::showMenu (drummerMenu(), drummerMenuBtn_,
                             juce::PopupMenu::Options().withTargetComponent (&drummerMenuBtn_), [self] (int r) {
                                 if (self != nullptr) self->chooseDrummerMenuItem (r);
                             });
    };
    canvas_.addAndMakeVisible (drummerMenuBtn_);
    styleBoxLabel_.setText (TRANS ("Style"), juce::dontSendNotification);
    personaBoxLabel_.setText (TRANS ("Drummer"), juce::dontSendNotification);
    styleBoxLabel_.setFont (dp::theme::font (12.0f));
    personaBoxLabel_.setFont (dp::theme::font (12.0f));
    styleBoxLabel_.tipFrom (styleBox_);
    personaBoxLabel_.tipFrom (personaBox_);
    canvas_.addAndMakeVisible (styleBoxLabel_);
    canvas_.addAndMakeVisible (personaBoxLabel_);

    // The song's mood: the drummer's way of playing the whole song (a part may choose its own).
    moodBox_.setComponentID ("mood.song");
    moodBox_.onChange = [this] {
        const int k = moodBox_.getSelectedId() - 2;
        processor_.setSongMood (k >= 0 && k < moodIds_.size() ? moodIds_[k] : juce::String());
        moodShown_ = processor_.songMood();
        partSetupDock_.setPart (selectedPart_); // its "as the song" follows
    };
    canvas_.addAndMakeVisible (moodBox_);
    moodBoxLabel_.setText (TRANS ("Mood"), juce::dontSendNotification);
    moodBoxLabel_.setFont (dp::theme::font (12.0f));
    moodBoxLabel_.tipFrom (moodBox_);
    canvas_.addAndMakeVisible (moodBoxLabel_);
    rebuildMoodPicker();

    // The percussion style: a percussionist's rhythm, chosen apart from the drum style.
    percussionBox_.setComponentID ("percussion.style");
    percussionBox_.onChange = [this] {
        const int i = percussionBox_.getSelectedId() - 1;
        if (i >= 0 && i < percussionIds_.size()) processor_.setPercussionStyle (percussionIds_[i]);
        percussionListFor_ = {}; // re-list: the chosen one shows
    };
    canvas_.addChildComponent (percussionBox_);
    percussionBoxLabel_.setText (TRANS ("Percussion style"), juce::dontSendNotification);
    percussionBoxLabel_.setFont (dp::theme::font (12.0f));
    rebuildPercussionPicker(); // its tooltip first: the caption shows the box's
    percussionBoxLabel_.tipFrom (percussionBox_);
    canvas_.addChildComponent (percussionBoxLabel_);

    // The two layers: the drums' header over their pickers, the percussion's column beside them.
    canvas_.addAndMakeVisible (drumsHeader_);
    canvas_.addAndMakeVisible (percPanel_);
    percPanel_.setAccent (dp::theme::toColour (theme_.percussionAccentRgba())); // again on a theme change
    drumsHeader_.tintButtons (dp::theme::toColour (theme_.accentRgba()));
    drumsHeader_.onFold = [this] {
        foldColumn (true);
    };
    percPanel_.header().onFold = [this] {
        foldColumn (false);
    };
    drumsHeader_.onAdd = [this] { // no drums (the Soundless drummer): open them, choose one
        if (! processor_.drumsOpen_) foldColumn (true);
        personaBox_.showPopup();
    };
    // A click in a column makes its layer the edited one; its Mute, Solo, link and fold do not.
    using LayerId = DrumPersonaProcessor::LayerId;
    // A header's buttons (M, S, the link, the fold) act on their own; anything else in it is the column.
    const auto headerButton = [] (const juce::Component& header, juce::Component* c) {
        return header.isParentOf (c) && dynamic_cast<juce::Button*> (c) != nullptr;
    };
    drumsClicks_.onDown = [this, headerButton] (const juce::MouseEvent& e) {
        // Anywhere in the drums' column (its frame, its labels, its empty space, its controls).
        const auto at = e.getEventRelativeTo (&canvas_).getPosition();
        const bool inColumn = drumsColumnArea_.contains (at) || drumsHeader_.getBounds().contains (at);
        if (inColumn && ! percPanel_.isParentOf (e.originalComponent)
            && ! headerButton (drumsHeader_, e.originalComponent))
            activateLayer (LayerId::Drums);
    };
    percClicks_.onDown = [this, headerButton] (const juce::MouseEvent& e) {
        if (! headerButton (percPanel_.header(), e.originalComponent)) activateLayer (LayerId::Percussion);
    };
    canvas_.addMouseListener (&drumsClicks_, true);
    percPanel_.addMouseListener (&percClicks_, true);
    for (auto* b : { &padsDrumsBtn_, &padsPercBtn_ })
    {
        b->setRadioGroupId (0x1a7e5);
        b->setClickingTogglesState (true);
        canvas_.addChildComponent (*b);
    }
    padsDrumsBtn_.setButtonText (TRANS ("Drums"));
    padsPercBtn_.setButtonText (TRANS ("Perc"));
    padsDrumsBtn_.setComponentID ("pads.drums");
    padsPercBtn_.setComponentID ("pads.perc");
    padsDrumsBtn_.setToggleState (true, juce::dontSendNotification);
    padsDrumsBtn_.onClick = [this] {
        if (padsDrumsBtn_.getToggleState()) activateLayer (LayerId::Drums); // not the one the radio group turns off
    };
    padsPercBtn_.onClick = [this] {
        if (padsPercBtn_.getToggleState()) activateLayer (LayerId::Percussion); // not the one the radio group turns off
    };
    for (auto* b : { &dockDrumsBtn_, &dockPercBtn_ })
    {
        b->setRadioGroupId (0x1a7e6);
        b->setClickingTogglesState (true);
        canvas_.addChildComponent (*b);
    }
    dockDrumsBtn_.setButtonText (TRANS ("Drums"));
    dockPercBtn_.setButtonText (TRANS ("Perc"));
    dockDrumsBtn_.setComponentID ("dock.drums");
    dockPercBtn_.setComponentID ("dock.perc");
    dockDrumsBtn_.setToggleState (true, juce::dontSendNotification);
    dockDrumsBtn_.onClick = [this] {
        if (dockDrumsBtn_.getToggleState()) activateLayer (LayerId::Drums); // not the one the radio group turns off
    };
    dockPercBtn_.onClick = [this] {
        if (dockPercBtn_.getToggleState()) activateLayer (LayerId::Percussion); // not the one the radio group turns off
    };
    percPanel_.header().onAdd = [this] {
        if (! processor_.percOpen_) foldColumn (false);
        if (auto* box = dynamic_cast<juce::ComboBox*> (percPanel_.findChildWithID ("perc.persona"))) box->showPopup();
    };
}

void DrumPersonaEditor::activateLayer (DrumPersonaProcessor::LayerId id)
{
    using LayerId = DrumPersonaProcessor::LayerId;
    if (id == LayerId::Percussion && ! processor_.hasLayer (LayerId::Percussion)) id = LayerId::Drums;
    (id == LayerId::Drums ? padsDrumsBtn_ : padsPercBtn_).setToggleState (true, juce::dontSendNotification);
    (id == LayerId::Drums ? dockDrumsBtn_ : dockPercBtn_).setToggleState (true, juce::dontSendNotification);
    percPanel_.active = id == LayerId::Percussion;
    percPanel_.repaint();
    if (id == processor_.editedLayer()) return;
    processor_.setEditedLayer (id);
    // The tabs show that layer's settings of the selected part.
    pocketDock_.setPart (selectedPart_);
    habitsDock_.setPart (selectedPart_);
    fillDock_.setPart (selectedPart_);
    partSetupDock_.setPart (selectedPart_);
    refreshKitView(); // its pads, its kit's sounds and mix
    if (mixerMode_) mixer_.load();
    layoutContent (canvas_.getWidth());
    canvas_.repaint();
}

void DrumPersonaEditor::foldColumn (bool drums)
{
    bool& open = drums ? processor_.drumsOpen_ : processor_.percOpen_;
    const bool other = drums ? processor_.percOpen_ : processor_.drumsOpen_;
    if (open && ! other)
    {
        // The last open column: Global controls fold (and it opens again with them).
        processor_.sectionsOpen_[0] = false;
        globalFold_.setOpen (false);
    }
    else
        open = ! open;
    processor_.markProjectChanged();
    layoutContent (canvas_.getWidth());
    canvas_.repaint();
}

void DrumPersonaEditor::rebuildPercussionPicker()
{
    percussionListFor_ = processor_.drums().loadedPersona + "|" + processor_.drums().loadedPercussionStyle;
    const bool shown = processor_.percussionistPlays();
    percussionBox_.setVisible (shown);
    percussionBoxLabel_.setVisible (shown);
    percussionBox_.setTooltip (TRANS ("The percussionist's rhythm, chosen apart from the drum style it plays along "
                                      "with; the starred ones suit this percussionist"));
    if (! shown) return;
    // One list, by family (a family holds one or two styles: no sub-menu), each entry "Style —
    // Family". The styles that suit this percussionist carry a star: a hint, never a choice made.
    const auto who = processor_.drums().loadedPersona, current = processor_.effectivePercussionStyle();
    percussionIds_.clear();
    percussionBox_.clear (juce::dontSendNotification);
    for (const auto& [family, ids] : DrumPersonaProcessor::percussionStyleGroups())
        for (const auto& id : ids)
        {
            percussionIds_.add (id);
            const auto label = DrumPersonaProcessor::percussionStyleLabel (id);
            percussionBox_.addItem (DrumPersonaProcessor::percussionistsOf (id).contains (who)
                                        ? juce::String::fromUTF8 ("\xE2\x98\x85 ") + label
                                        : label,
                                    percussionIds_.size());
            if (id == current) percussionBox_.setSelectedId (percussionIds_.size(), juce::dontSendNotification);
        }
}

void DrumPersonaEditor::rebuildMoodPicker()
{
    moodListFor_ = processor_.drums().loadedPersona;
    moodShown_ = processor_.songMood();
    moodIds_.clear();
    moodBox_.clear (juce::dontSendNotification);
    moodBox_.addItem (TRANS ("Normal"), 1);
    int selected = 1;
    for (const auto& m : processor_.songMoodChoices())
    {
        moodIds_.add (m.id);
        moodBox_.addItem (m.label, moodIds_.size() + 1);
        if (m.id == moodShown_) selected = moodIds_.size() + 1;
    }
    moodBox_.setSelectedId (selected, juce::dontSendNotification);
    moodBox_.setEnabled (! moodIds_.isEmpty());
    moodBox_.setTooltip (moodIds_.isEmpty()
                             ? TRANS ("This drummer has no other mood")
                             : TRANS ("The drummer's way of playing the whole song: Normal, or one of its moods. "
                                      "A part may choose its own (Part setup tab)"));
}

void DrumPersonaEditor::buildKitThemePickers()
{
    // Kit / bridge pickers (MIDI mapping). Changing them is thread-safe (the
    // processor publishes an RtSnapshot the audio thread reads wait-free).
    // Kit picker shows "DisplayName — kind, N pads"; the id stays the value.
    rebuildKitPicker();
    // The MIDI map, MIDI import/export and the analysis file: one menu, whose
    // button names the map in use. The map stays live while the host plays.
    bridgeIds_ = DrumPersonaProcessor::bridgeIds();
    midiMenuBtn_.onClick = [this] {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        dp::theme::showMenu (midiMenu(), midiMenuBtn_, juce::PopupMenu::Options().withTargetComponent (&midiMenuBtn_),
                             [self] (int r) {
                                 if (self != nullptr) self->chooseMidiMenuItem (r);
                             });
    };
    refreshMidiMenuButton();
    kitBox_.setComponentID ("kit.picker");
    kitBox_.onChange = [this] {
        chooseKit (kitBox_.getSelectedId());
    }; // asks first if the kit has changes
    canvas_.addAndMakeVisible (kitBox_);
    canvas_.addAndMakeVisible (midiMenuBtn_);
    kitBoxLabel_.setText (TRANS ("Kit"), juce::dontSendNotification);
    bridgeBoxLabel_.setText (TRANS ("MIDI and reports"), juce::dontSendNotification);
    kitBoxLabel_.setFont (dp::theme::font (12.0f));
    bridgeBoxLabel_.setFont (dp::theme::font (12.0f));
    kitBoxLabel_.tipFrom (kitBox_);
    bridgeBoxLabel_.tipFrom (midiMenuBtn_);
    canvas_.addAndMakeVisible (kitBoxLabel_);
    canvas_.addAndMakeVisible (bridgeBoxLabel_);
}

void DrumPersonaEditor::buildHeaderControls()
{
    // The pictogram (white on alpha), painted in the theme's text colour.
    logo_ = juce::ImageCache::getFromMemory (DrumPersonaArt::logo_mark_png, DrumPersonaArt::logo_mark_pngSize);
    // An empty library leaves the style picker empty: say why there.
    styleBox_.setTextWhenNothingSelected (TRANS ("No library loaded"));
}

void DrumPersonaEditor::buildPartAndBarControls()
{
    addPartBtn_.setComponentID ("parts.add");
    addPartBtn_.setButtonText (TRANS ("+ Add part"));
    addPartBtn_.onClick = [this] {
        processor_.addPart (dp::SectionKind::Verse);
        rebuildPartRows();
    };
    canvas_.addAndMakeVisible (addPartBtn_);
    // A whole song at once, from a shape: on the line of the Bar Lab, below the two buttons about parts.
    wizardBtn_.setComponentID ("parts.wizard");
    wizardBtn_.setButtonText (TRANS ("Song wizard") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
    wizardBtn_.setTooltip (TRANS ("Build the whole song from a shape: its parts, its style and its drummer"));
    wizardBtn_.onClick = [this] {
        openSongWizard();
    };
    canvas_.addAndMakeVisible (wizardBtn_);
    // The Bar Lab: each bar of the song, note by note, in a window of its own.
    barLabBtn_.setComponentID ("parts.barLab");
    barLabBtn_.setButtonText (TRANS ("Bar Lab"));
    barLabBtn_.setTooltip (TRANS ("Each bar of the song, note by note, as it plays"));
    barLabBtn_.onClick = [this] {
        openBarLab();
    };
    canvas_.addAndMakeVisible (barLabBtn_);
    // How new parts link: a menu beside Add part, so the choice sits where it acts.
    newLinkBtn_.setComponentID ("parts.newLink");
    newLinkBtn_.onClick = [this] {
        showNewLinkMenu();
    };
    canvas_.addAndMakeVisible (newLinkBtn_);
    applyAddPartTip();
    // Undo the last part edit: a note saying what it was, and the button.
    undoNote_.setComponentID ("parts.undoNote");
    undoNote_.setFont (dp::theme::font (11.0f));
    canvas_.addChildComponent (undoNote_);
    undoPartsBtn_.setComponentID ("parts.undo");
    undoPartsBtn_.setButtonText (TRANS ("Undo"));
    undoPartsBtn_.setTooltip (TRANS ("Take back the last part edit"));
    undoPartsBtn_.onClick = [this] {
        processor_.undoParts();
        rebuildPartRows();
    };
    canvas_.addChildComponent (undoPartsBtn_);
    undoListBtn_.setComponentID ("parts.undoList");
    undoListBtn_.setButtonText (juce::String::fromUTF8 ("\xE2\x96\xBE"));
    undoListBtn_.setTooltip (TRANS ("The last part edits: go back further"));
    undoListBtn_.onClick = [this] {
        showUndoList();
    };
    canvas_.addChildComponent (undoListBtn_);
}

void DrumPersonaEditor::importMidiDialog()
{
    chooser_ = std::make_unique<juce::FileChooser> (TRANS ("Import a drum MIDI clip"), juce::File{}, "*.mid;*.midi");
    chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                           [this] (const juce::FileChooser& fc) {
                               const auto f = fc.getResult();
                               if (f == juce::File{}) return;
                               juce::NativeMessageBox::showMessageBoxAsync (
                                   juce::AlertWindow::InfoIcon, TRANS ("MIDI import"), importMidi (f), this);
                           });
}

void DrumPersonaEditor::exportMidiDialog (DrumPersonaProcessor::MidiLayers which)
{
    chooser_ = std::make_unique<juce::FileChooser> (TRANS ("Export the song to MIDI"), juce::File{}, "*.mid");
    chooser_->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                               | juce::FileBrowserComponent::warnAboutOverwriting,
                           [this, which] (const juce::FileChooser& fc) {
                               const auto f = fc.getResult();
                               if (f == juce::File{}) return;
                               const auto msg = processor_.exportMidiFile (f, 120.0, which);
                               juce::NativeMessageBox::showMessageBoxAsync (juce::AlertWindow::InfoIcon,
                                                                            TRANS ("MIDI export"), msg, this);
                           });
}

void DrumPersonaEditor::exportAnalysisDialog()
{
    chooser_ = std::make_unique<juce::FileChooser> (TRANS ("Export analysis (JSON)"), juce::File{}, "*.json");
    chooser_->launchAsync (
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fc) {
            const auto f = fc.getResult();
            if (f == juce::File{}) return;
            const bool ok = f.replaceWithText (processor_.describeSongJson());
            juce::NativeMessageBox::showMessageBoxAsync (
                juce::AlertWindow::InfoIcon, TRANS ("Analysis (JSON)"),
                ok ? TRANS ("Wrote %1.").replace ("%1", f.getFileName()) : TRANS ("Could not write the file."), this);
        });
}

juce::PopupMenu DrumPersonaEditor::drummerMenu() const
{
    const auto dots = juce::String::fromUTF8 ("\xE2\x80\xA6");
    const bool stopped = ! transportLocked_; // a new drummer reloads the song: not while the host plays
    juce::PopupMenu m;
    m.addItem (kDrummerRename, TRANS ("Rename") + dots);
    m.addSeparator();
    m.addItem (kDrummerNew, TRANS ("New custom drummer") + dots, stopped);
    m.addItem (kDrummerEdit, TRANS ("Edit custom drummer") + dots, stopped);
    m.addItem (kDrummerFromMidi, TRANS ("New drummer from MIDI") + dots, stopped);
    return m;
}

void DrumPersonaEditor::chooseDrummerMenuItem (int itemId)
{
    if (itemId == kDrummerRename)
        openRenameDrummer();
    else if (transportLocked_)
        return;
    else if (itemId == kDrummerNew)
        openDrummerEditor (DrummerEditorPanel::Mode::Create);
    else if (itemId == kDrummerEdit)
        openDrummerEditor (DrummerEditorPanel::Mode::Edit);
    else if (itemId == kDrummerFromMidi)
        openDrummerFromMidi();
}

juce::PopupMenu DrumPersonaEditor::midiMenu() const
{
    const bool stopped = ! transportLocked_;
    juce::PopupMenu maps;
    for (int i = 0; i < bridgeIds_.size(); ++i)
        maps.addItem (kMidiMapBase + i, DrumPersonaProcessor::bridgeLabel (bridgeIds_[i]), true,
                      bridgeIds_[i] == processor_.drums().loadedBridge);
    juce::PopupMenu m;
    m.addSubMenu (TRANS ("MIDI map"), maps);
    m.addSeparator();
    m.addItem (kMidiImport, TRANS ("Import from MIDI..."), stopped);
    m.addItem (kMidiExport, TRANS ("Export .mid..."), stopped);
    if (processor_.hasLayer (DrumPersonaProcessor::LayerId::Percussion)) // the .mid above holds both layers
    {
        m.addItem (kMidiExportDrums, TRANS ("Export .mid, drums only..."), stopped);
        m.addItem (kMidiExportPerc, TRANS ("Export .mid, percussion only..."), stopped);
    }
    m.addSeparator();
    m.addItem (kMidiAnalysis, TRANS ("Export analysis (JSON)..."), stopped);
    return m;
}

void DrumPersonaEditor::chooseMidiMenuItem (int itemId)
{
    if (const int i = itemId - kMidiMapBase; i >= 0 && i < bridgeIds_.size())
    {
        activateLayer (DrumPersonaProcessor::LayerId::Drums); // the drums' MIDI map
        processor_.setBridge (bridgeIds_[i]); // live, also while the host plays
        refreshMidiMenuButton();
        return;
    }
    if (transportLocked_) return;
    if (itemId == kMidiImport)
        importMidiDialog();
    else if (itemId == kMidiExport)
        exportMidiDialog();
    else if (itemId == kMidiExportDrums)
        exportMidiDialog (DrumPersonaProcessor::MidiLayers::Drums);
    else if (itemId == kMidiExportPerc)
        exportMidiDialog (DrumPersonaProcessor::MidiLayers::Percussion);
    else if (itemId == kMidiAnalysis)
        exportAnalysisDialog();
}

void DrumPersonaEditor::refreshMidiMenuButton()
{
    // The button names the map in use, like a picker; the menu holds the rest.
    midiMenuBtn_.setButtonText (DrumPersonaProcessor::bridgeLabel (processor_.drums().loadedBridge)
                                + juce::String::fromUTF8 ("  \xE2\x96\xBE"));
}

DrumPersonaEditor::DrumPersonaEditor (DrumPersonaProcessor& p)
    : juce::AudioProcessorEditor (&p), processor_ (p), theme_ (p.currentTheme()), lnf_ (theme_)
{
    setLookAndFeel (&lnf_); // themed palette for every child widget
    juce::ignoreUnused (languageInstalled_); // installed by the member initialiser, before the docks
    hoverTip_.attachTo (*this); // in-editor tooltips for every setTooltip() below
    // All content lives on canvas_ inside viewport_, so a window shorter than
    // the content scrolls vertically instead of clipping the pads.
    viewport_.setViewedComponent (&canvas_, false);
    viewport_.setScrollBarsShown (true, false); // vertical only
    juce::AudioProcessorEditor::addAndMakeVisible (viewport_);
    // The Part panel (zone 2): a native TabbedComponent, child of the canvas so it
    // scrolls with the parts band. addTab shows/hides the docks itself; we keep
    // ownership (deleteWhenNotNeeded = false). The active tab is drawn by the
    // LookAndFeel, so no hand-painted highlight.
    const auto tabBg = dp::theme::toColour (theme_.panelBgRgba());
    rightTabs_.setTabBarDepth (26);
    rightTabs_.addTab (TRANS ("Part setup"), tabBg, &partSetupDock_, false);
    rightTabs_.addTab (TRANS ("Pocket"), tabBg, &pocketDock_, false);
    rightTabs_.addTab (TRANS ("Habits"), tabBg, &habitsDock_, false);
    rightTabs_.addTab (TRANS ("Fill"), tabBg, &fillDock_, false);
    canvas_.addAndMakeVisible (rightTabs_);
    buildGlobalControls();
    buildKitThemePickers();
    applyMainTips();
    buildHeaderControls();
    buildPartAndBarControls();
    buildKitControls();
    buildSectionFolds();

    setResizable (true, true);
    setResizeLimits (640, 480, 1400, 1100);
    // Default big enough to show the full layout without clipping; a saved
    // project size overrides it. Reaper's VST3 wrapper resizes us to its
    // own remembered size shortly AFTER construction, which would otherwise
    // clobber the saved size -- so we re-apply the saved size asynchronously
    // (after that wrapper pass) and ignore resized()-writes until then.
    const int w = processor_.editorW_ > 0 ? processor_.editorW_ : 1100; // part rows + the Part panel side by side
    const int h = processor_.editorH_ > 0 ? processor_.editorH_ : 1000;
    initDone_ = false;
    setSize (w, h);
    rebuildPartRows();
    if (processor_.editorW_ > 0 && processor_.editorH_ > 0)
    {
        const int sw = processor_.editorW_, sh = processor_.editorH_;
        juce::Component::SafePointer<DrumPersonaEditor> self{ this };
        juce::MessageManager::callAsync ([self, sw, sh] {
            if (self != nullptr)
            {
                self->setSize (sw, sh);
                self->initDone_ = true;
            }
        });
    }
    else
    {
        initDone_ = true;
    }
    startTimerHz (15); // poll currentBar_ to move the playing-part highlight
    hoverTip_.extraTip = [this] (juce::Component* c) {
        if (isTransportLocked (c)) return TRANS ("Stop playback to change this");
        if (isPartLocked (c)) return TRANS ("This part is locked: unlock it to change this");
        return juce::String();
    };
    processor_.callbacksEditor_ = this; // the callbacks below are this editor's
    processor_.onStructureRestored = [this] {
        refreshStructure();
    };
    processor_.onSizeRestored = [this] {
        setSize (processor_.editorW_, processor_.editorH_);
    };
    processor_.onPrefsRestored = [this] {
        applyPrefsLook();
    };
    processor_.onViewRestored = [this] {
        setMixerMode (processor_.mixerView_);
        setShowPercussion (processor_.showPercussion_);
        globalFold_.setOpen (processor_.sectionsOpen_[0]);
        partsFold_.setOpen (processor_.sectionsOpen_[1]);
        padsFold_.setOpen (processor_.sectionsOpen_[2]);
        layoutContent (canvas_.getWidth());
        canvas_.repaint();
    };
    if (processor_.mixerView_) setMixerMode (true); // the project was saved on the mixer
    // The widgets above were built before any look-and-feel change could reach them: a slider's
    // value box, for one, takes its colours when it is made. Let every widget read the theme.
    sendLookAndFeelChange();
    tintSongTools();
}

void DrumPersonaEditor::buildSectionFolds()
{
    std::size_t i = 0;
    globalFold_.setName (TRANS ("Global controls"));
    partsFold_.setName (TRANS ("Parts"));
    padsFold_.setName (TRANS ("Pads"));
    for (auto* fold : { &globalFold_, &partsFold_, &padsFold_ })
    {
        fold->setOpen (processor_.sectionsOpen_[i]);
        fold->onToggle = [this, i] (bool open) {
            processor_.sectionsOpen_[i] = open; // the project keeps it
            processor_.markProjectChanged();
            layoutContent (canvas_.getWidth());
            canvas_.repaint();
        };
        canvas_.addAndMakeVisible (fold->bar);
        fold->bar.toBack(); // behind the controls that share its row (the pads' buttons)
        canvas_.addAndMakeVisible (fold->chevron);
        ++i;
    }
}

juce::AudioProcessorEditor* DrumPersonaProcessor::createEditor() { return new DrumPersonaEditor (*this); }

DrumPersonaEditor::~DrumPersonaEditor()
{
    rhythmWin_.reset();
    barLabWin_.reset();
    soundWin_.reset();
    kitLibWin_.reset(); // stops a download in progress
    outputsWin_.reset();
    for (auto& d : dialogs_) delete d.getComponent(); // still open: closed with the editor
    if (processor_.callbacksEditor_ == this) // a newer editor took them: they are its own
    {
        processor_.callbacksEditor_ = nullptr;
        processor_.onStructureRestored = nullptr;
        processor_.onSizeRestored = nullptr;
        processor_.onViewRestored = nullptr;
        processor_.onPrefsRestored = nullptr;
    }
    setLookAndFeel (nullptr); // detach before the LookAndFeel member is destroyed
}

/**
 * Set (or re-translate, after a language change) the tooltips of the global
 * dials and pickers; their caption labels borrow them (TipLabel).
 */
void DrumPersonaEditor::applyMainTips()
{
    powerSlider_.setTooltip (
        TRANS ("Power: overall intensity. Scales velocity and the engine's reduction. Host-automatable."));
    percSlider_.setTooltip (TRANS (
        "Percussion: how much hand/Latin percussion joins the drums, from 0 (none) to 100 (all of it). Host-automatable."));
    timingSlider_.setTooltip (TRANS ("Global timing: push every hit ahead of the beat (rushed) or behind it "
                                     "(laid back), up to 20 ms. Centre is neutral. Host-automatable."));
    simplifySlider_.setTooltip (
        TRANS ("Simplify: the higher, the simpler the playing, down to the essentials at the top (kick, snare, the "
               "hi-hat on the beats). It only takes notes away: how hard the drummer hits stays with Power"));
    accentsSlider_.setTooltip (
        TRANS ("Accents: how busy and ornamented the drummer plays (crashes, open hats, kick pushes, "
               "tom runs). 100% = the drummer as authored. A part can override it (Habits tab)."));
    drumsHeader_.applyTips();
    percPanel_.applyTips();
    applyStyleTip();
    applyDrummerTip();
    drummerMenuBtn_.setButtonText (TRANS ("Drummer") + juce::String::fromUTF8 ("  \xE2\x96\xBE"));
    drummerMenuBtn_.setTooltip (TRANS ("Rename the selected drummer on this computer only, or make a drummer of your "
                                       "own (new, edit, from MIDI files)"));
    kitBox_.setTooltip (TRANS ("The drum kit: which pieces exist and their General MIDI notes"));
    midiMenuBtn_.setTooltip (TRANS ("MIDI and reports: the MIDI map (how the notes reach your drum sampler), MIDI "
                                    "import and export, and the analysis file"));
}

void DrumPersonaEditor::applyPrefsLook()
{
    dp::i18n::applyLanguage (processor_.langCode_);
    rebuildUiText();
    applyTheme();
}

void DrumPersonaEditor::rebuildUiText()
{
    applyMainTips();
    // Re-resolve the always-visible TRANS() strings after the language changed.
    rightTabs_.clearTabs();
    const auto tabBg = dp::theme::toColour (theme_.panelBgRgba());
    rightTabs_.addTab (TRANS ("Part setup"), tabBg, &partSetupDock_, false);
    rightTabs_.addTab (TRANS ("Pocket"), tabBg, &pocketDock_, false);
    rightTabs_.addTab (TRANS ("Habits"), tabBg, &habitsDock_, false);
    rightTabs_.addTab (TRANS ("Fill"), tabBg, &fillDock_, false);
    rightTabs_.setCurrentTabIndex (0);
    powerLabel_.setText (TRANS ("Power"), juce::dontSendNotification);
    percLabel_.setText (TRANS ("Percussion"), juce::dontSendNotification);
    timingLabel_.setText (TRANS ("Timing"), juce::dontSendNotification);
    accentsLabel_.setText (TRANS ("Accents"), juce::dontSendNotification);
    simplifyLabel_.setText (TRANS ("Simplify"), juce::dontSendNotification);
    styleBoxLabel_.setText (TRANS ("Style"), juce::dontSendNotification);
    styleBox_.setTextWhenNothingSelected (TRANS ("No library loaded"));
    personaBoxLabel_.setText (TRANS ("Drummer"), juce::dontSendNotification);
    moodBoxLabel_.setText (TRANS ("Mood"), juce::dontSendNotification);
    rebuildMoodPicker(); // "Normal", the shipped mood names and the tip, in the new language
    percussionBoxLabel_.setText (TRANS ("Percussion style"), juce::dontSendNotification);
    rebuildPercussionPicker();
    kitBoxLabel_.setText (TRANS ("Kit"), juce::dontSendNotification);
    bridgeBoxLabel_.setText (TRANS ("MIDI and reports"), juce::dontSendNotification);
    addPartBtn_.setButtonText (TRANS ("+ Add part"));
    applyAddPartTip();
    undoPartsBtn_.setButtonText (TRANS ("Undo"));
    undoPartsBtn_.setTooltip (TRANS ("Take back the last part edit"));
    globalFold_.setName (TRANS ("Global controls"));
    partsFold_.setName (TRANS ("Parts"));
    padsFold_.setName (TRANS ("Pads"));
    rebuildStylePicker(); // re-translate the style family sub-menu titles
    rebuildPersonaPicker(); // re-translate the drummer sub-menu titles
    // Each dock re-resolves its own TRANS strings in place.
    partSetupDock_.rebuildUiText();
    pocketDock_.rebuildUiText();
    habitsDock_.rebuildUiText();
    fillDock_.rebuildUiText();
    rebuildPartRows(); // the rows' kinds, link labels and tooltips
    applyDrummerTip();
    applyKitTexts(); // Edit kit, the kit toolbar, Prefs
    refreshKitView(); // the pad names and the "Pads (kit)" title
    resized();
    repaint();
    canvas_.repaint();
}

void DrumPersonaEditor::applyTheme()
{
    theme_ = processor_.currentTheme();
    lnf_.apply (theme_); // remap JUCE colour ids
    sendLookAndFeelChange(); // let every child pick up the new ids
    // The tab background colours were set at addTab time; refresh them, and
    // re-tint the per-dock group titles, so the whole Part panel follows the
    // theme (Dark, Light, Graphite ...).
    const auto tabBg = dp::theme::toColour (theme_.panelBgRgba());
    for (int i = 0; i < rightTabs_.getNumTabs(); ++i) rightTabs_.setTabBackgroundColour (i, tabBg);
    partSetupDock_.refreshTheme();
    pocketDock_.refreshTheme();
    habitsDock_.refreshTheme();
    fillDock_.refreshTheme();
    percPanel_.setAccent (dp::theme::toColour (theme_.percussionAccentRgba()));
    drumsHeader_.tintButtons (dp::theme::toColour (theme_.accentRgba()));
    tintSongTools();
    rebuildPartRows(); // the rows set their text colours when built
    repaint(); // our own painted surfaces (titles, pads, rows)
    canvas_.repaint(); // the scrollable content is on the canvas
}

void DrumPersonaEditor::tintSongTools()
{
    for (auto* b : { &barLabBtn_, &wizardBtn_ })
    {
        b->setColour (juce::TextButton::buttonColourId, dp::theme::toColour (theme_.accentRgba()));
        b->setColour (juce::TextButton::textColourOffId, juce::Colours::black);
    }
}

void DrumPersonaEditor::rebuildPartRows()
{
    partRows_.clear();
    for (std::size_t i = 0; i < processor_.structure_.size(); ++i)
    {
        auto* row = new PartRow (processor_, i);
        row->onDelete = [this] (std::size_t idx) {
            processor_.removePart (idx);
            // The row asking is still on the stack: rebuild once it has returned.
            rebuildPartRowsLater (std::min (idx, processor_.structure_.empty() ? 0 : processor_.structure_.size() - 1));
        };
        row->onMove = [this] (std::size_t idx, int dir) {
            processor_.movePart (idx, dir);
            rebuildPartRows();
        };
        row->onSelectPart = [this] (std::size_t idx) {
            selectPart (idx);
        };
        row->onPercussion = [this] (std::size_t) {
            activateLayer (DrumPersonaProcessor::LayerId::Percussion);
        };
        row->onLockChanged = [this] (std::size_t idx) {
            selectPart (idx); // the tabs show what the lock greys
        };
        // A kind or a link changes the groups other rows show: rebuild them all, once the row's
        // own box has finished its change (never tear a control down while it calls back).
        row->onKindChanged = [this] (std::size_t idx) {
            rebuildPartRowsLater (idx);
        };
        row->onLinkChanged = [this] (std::size_t idx) {
            rebuildPartRowsLater (idx);
        };
        canvas_.addAndMakeVisible (row);
        partRows_.add (row);
    }
    lastPlayingPart_ = -1;
    transportLockApplied_ = false; // new rows: lock them too
    refreshTransportLock();
    // Keep the Part panel pointed at a valid part after a structure change.
    if (selectedPart_ >= processor_.structure_.size())
        selectedPart_ = processor_.structure_.empty() ? 0 : processor_.structure_.size() - 1;
    partSetupDock_.setPart (selectedPart_);
    pocketDock_.setPart (selectedPart_);
    habitsDock_.setPart (selectedPart_);
    fillDock_.setPart (selectedPart_);
    for (int r = 0; r < partRows_.size(); ++r) partRows_[r]->setSelected ((std::size_t) r == selectedPart_);
    refreshPartLock();
    refreshUndoBar();
    applyAddPartTip(); // a loaded project brings its own link choice
    resized();
}

void DrumPersonaEditor::rebuildPartRowsLater (std::size_t selectAfter)
{
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    juce::MessageManager::callAsync ([self, selectAfter] {
        if (self == nullptr) return;
        self->rebuildPartRows();
        self->selectPart (selectAfter); // the tabs show the part's new values
    });
}

void DrumPersonaEditor::refreshUndoBar()
{
    const auto history = processor_.partsUndoHistory();
    undoNote_.setText (history.empty() ? juce::String()
                                       : DrumPersonaProcessor::timeLabel (history.back().when)
                               + juce::String::fromUTF8 (" \xE2\x80\x94 ") + history.back().text,
                       juce::dontSendNotification);
    const bool show = ! history.empty() && partsFold_.isOpen();
    undoNote_.setVisible (show);
    undoPartsBtn_.setVisible (show);
    undoListBtn_.setVisible (show && history.size() > 1);
}

void DrumPersonaEditor::showUndoList()
{
    // Newest first; going back to before one takes it back with every edit after it.
    const auto history = processor_.partsUndoHistory();
    juce::PopupMenu m;
    m.addSectionHeader (TRANS ("Go back to before:"));
    for (std::size_t k = history.size(); k-- > 0;)
        m.addItem ((int) k + 1,
                   DrumPersonaProcessor::timeLabel (history[k].when) + juce::String::fromUTF8 (" \xE2\x80\x94 ")
                       + history[k].text);
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    dp::theme::showMenu (m, undoListBtn_, juce::PopupMenu::Options().withTargetComponent (&undoListBtn_),
                         [self] (int r) {
                             if (self == nullptr || r <= 0) return;
                             self->processor_.undoPartsTo ((std::size_t) (r - 1));
                             self->rebuildPartRows();
                         });
}

void DrumPersonaEditor::applyAddPartTip()
{
    newLinkBtn_.setButtonText (TRANS ("New part options") + juce::String::fromUTF8 (" \xE2\x96\xBE"));
    using L = DrumPersonaProcessor::NewPartLink;
    const auto mode = processor_.newPartLink();
    const juce::String how = mode == L::SameNotes ? TRANS ("New parts: linked, same settings and notes")
        : mode == L::Independent                  ? TRANS ("New parts: independent")
                                                  : TRANS ("New parts: linked, same settings");
    addPartBtn_.setTooltip (TRANS ("Add a Verse part at the end") + "\n" + how);
    newLinkBtn_.setTooltip (TRANS ("How a new part links to the earlier parts of its kind") + "\n" + how);
}

void DrumPersonaEditor::showNewLinkMenu()
{
    using L = DrumPersonaProcessor::NewPartLink;
    juce::PopupMenu m;
    const auto now = processor_.newPartLink();
    m.addItem (1, TRANS ("New parts: linked, same settings"), true, now == L::SameSettings);
    m.addItem (2, TRANS ("New parts: linked, same settings and notes"), true, now == L::SameNotes);
    m.addItem (3, TRANS ("New parts: independent"), true, now == L::Independent);
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    dp::theme::showMenu (m, newLinkBtn_, juce::PopupMenu::Options().withTargetComponent (&newLinkBtn_), [self] (int r) {
        if (self == nullptr || r <= 0) return;
        self->processor_.setNewPartLink ((L) (r - 1));
        self->applyAddPartTip();
    });
}

juce::String DrumPersonaEditor::padsTitle()
{
    // The kit's display name, never its private id; cached per kit (paint-hot).
    if (processor_.edited().loadedKit != padsTitleKit_)
    {
        padsTitleKit_ = processor_.edited().loadedKit;
        padsTitle_ = TRANS ("Pads") + "  (" + nameBefore (DrumPersonaProcessor::kitLabel (padsTitleKit_)) + ")";
    }
    return padsTitle_;
}

juce::String DrumPersonaEditor::importMidi (const juce::File& midiFile)
{
    const auto msg = processor_.importMidiFile (midiFile);
    rebuildStylePicker(); // the freshly imported style appears in its family, by label
    return msg;
}

void DrumPersonaEditor::rebuildStylePicker (const juce::String& selectId)
{
    // Repopulate the style sub-menus (start-up, after a MIDI import, on a language change).
    fillGroupedPicker (styleBox_, styleIds_, DrumPersonaProcessor::styleGroups(),
                       selectId.isNotEmpty() ? selectId : processor_.loadedStyle, &DrumPersonaProcessor::styleLabel);
}

void DrumPersonaEditor::rebuildPersonaPicker (const juce::String& selectId)
{
    // Repopulate the drummer sub-menus (start-up, after a user drummer is saved, on a language change).
    // The drummers the style suggests carry a leading star: a hint, never a choice made for the user.
    starredDrummersFor_ = processor_.loadedStyle;
    const auto suggested = DrumPersonaProcessor::suggestedPersonasOf (starredDrummersFor_);
    fillGroupedPicker (personaBox_, personaIds_, DrumPersonaProcessor::personaGroups(),
                       selectId.isNotEmpty() ? selectId : processor_.drums().loadedPersona,
                       [suggested] (const juce::String& id) {
                           const auto label = DrumPersonaProcessor::personaLabel (id);
                           return suggested.contains (id) ? juce::String::fromUTF8 ("\xE2\x98\x85 ") + label : label;
                       });
    partSetupDock_.rebuildDrummerList(); // the per-part override lists the same drummers
}

void DrumPersonaEditor::applyStyleTip()
{
    auto tip = TRANS ("The global style: the grooves every part plays unless it overrides it");
    juce::StringArray names;
    for (const auto& id : DrumPersonaProcessor::suggestedPersonasOf (processor_.loadedStyle))
        names.add (DrumPersonaProcessor::personaName (id));
    if (! names.isEmpty()) tip << "\n" << TRANS ("Suggested drummers: %1").replace ("%1", names.joinIntoString (", "));
    styleBox_.setTooltip (tip);
}

void DrumPersonaEditor::applyDrummerTip()
{
    auto tip = TRANS ("The global drummer: how every part is played unless it overrides it");
    if (const auto own = DrumPersonaProcessor::originalPersonaName (processor_.drums().loadedPersona); own.isNotEmpty())
        tip << "\n" << TRANS ("Renamed on this computer; shipped as %1.").replace ("%1", own);
    // The kits that suit it, as the kit picker's first group lists them: those installed, those to
    // install (said so), then, when none installed suits it, the kit its file names.
    juce::StringArray kits;
    bool anyInstalled = false;
    for (const auto& s : DrumPersonaProcessor::kitSuggestionsFor (processor_.drums().loadedPersona))
    {
        kits.add (s.installed ? s.name : dp::plug::fillIn (TRANS ("%1 (not installed)"), { s.name }));
        anyInstalled = anyInstalled || s.installed;
    }
    if (const auto kit = DrumPersonaProcessor::suggestedKitOf (processor_.drums().loadedPersona);
        kit.isNotEmpty() && ! anyInstalled)
        kits.add (DrumPersonaProcessor::kitName (kit));
    if (kits.size() == 1)
        tip << "\n" << TRANS ("Suggested kit: %1").replace ("%1", kits[0]);
    else if (! kits.isEmpty())
        tip << "\n" << TRANS ("Suggested kits: %1").replace ("%1", kits.joinIntoString (", "));
    personaBox_.setTooltip (tip);
}

DrumPersonaProcessor::RenameResult DrumPersonaEditor::applyDrummerName (const juce::String& id,
                                                                        const juce::String& name)
{
    const auto r = DrumPersonaProcessor::renamePersona (id, name);
    rebuildPersonaPicker(); // the new name, in its new alphabetical place
    applyDrummerTip();
    return r;
}

void DrumPersonaEditor::openRenameDrummer()
{
    const auto id = processor_.drums().loadedPersona;
    if (id.isEmpty()) return;
    const auto own = DrumPersonaProcessor::originalPersonaName (id);
    auto* w = new dp::theme::ThemedAlertWindow (
        TRANS ("Rename the drummer"),
        TRANS ("A new name, shown on this computer only. Leave it empty to restore the shipped name.")
            + (own.isNotEmpty() ? "\n" + TRANS ("Shipped as %1.").replace ("%1", own) : juce::String()),
        juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", DrumPersonaProcessor::personaName (id), {});
    w->addButton (TRANS ("Rename"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    w->enterModalState (
        true, juce::ModalCallbackFunction::create ([self, w, id] (int choice) {
            if (choice != 1 || self == nullptr) return;
            const auto wanted = w->getTextEditorContents ("name");
            const auto r = self->applyDrummerName (id, wanted);
            if (r == DrumPersonaProcessor::RenameResult::Taken)
                juce::NativeMessageBox::showMessageBoxAsync (
                    juce::MessageBoxIconType::WarningIcon, TRANS ("Rename the drummer"),
                    TRANS ("Another drummer is already called %1.").replace ("%1", wanted.trim()), self.getComponent());
            else if (r == DrumPersonaProcessor::RenameResult::Failed)
                juce::NativeMessageBox::showMessageBoxAsync (
                    juce::MessageBoxIconType::WarningIcon, TRANS ("Rename the drummer"),
                    TRANS ("The name could not be saved. A custom drummer needs a name."), self.getComponent());
        }),
        true);
}

void DrumPersonaEditor::openDrummerFromMidi()
{
    chooser_ = std::make_unique<juce::FileChooser> (TRANS ("Pick one or more drum MIDI files of the same drummer"),
                                                    juce::File{}, "*.mid;*.midi");
    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
        | juce::FileBrowserComponent::canSelectMultipleItems;
    // The SafePointer is made here: MSVC reads `this` in a nested lambda's
    // init-capture as the outer lambda.
    chooser_->launchAsync (
        flags, [this, safeThis = juce::Component::SafePointer<DrumPersonaEditor> (this)] (const juce::FileChooser& fc) {
            auto files = fc.getResults();
            if (files.isEmpty()) return;
            auto outcome = DrumPersonaProcessor::createPersonaFromMidi (files, TRANS ("New drummer"));
            if (! outcome.ok)
            {
                juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                             TRANS ("Could not read the MIDI"), outcome.message, this);
                return;
            }
            auto panel = std::make_unique<DrummerEditorPanel> (
                processor_, DrummerEditorPanel::Mode::FromMidi,
                [self = safeThis] (const juce::String& newId) {
                    if (self == nullptr) return; // the editor closed with the dialog open
                    if (newId.isNotEmpty()) self->processor_.setPersona (newId);
                    self->rebuildPersonaPicker (newId);
                },
                outcome.persona, outcome.message);
            juce::DialogWindow::LaunchOptions o;
            o.content.setOwned (new dp::theme::ThemedDialogContent (std::move (panel), processor_.currentTheme()));
            o.dialogTitle = TRANS ("New drummer from MIDI");
            o.dialogBackgroundColour = dp::theme::toColour (processor_.currentTheme().panelBgRgba());
            o.escapeKeyTriggersCloseButton = true;
            o.useNativeTitleBar = true;
            o.resizable = false;
            dialogs_.add (o.launchAsync());
        });
}

void DrumPersonaEditor::openSongWizard()
{
    // Its own window, in the theme, modal: nothing changes in the song while it is open.
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    auto panel = std::make_unique<SongWizardPanel> (processor_, [self] (bool created) {
        if (self == nullptr || ! created) return;
        self->rebuildStylePicker();
        self->rebuildPersonaPicker();
        self->rebuildPartRowsLater (0); // the new parts, the first one selected
    });
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new dp::theme::ThemedDialogContent (std::move (panel), processor_.currentTheme()));
    o.dialogTitle = TRANS ("Song wizard");
    o.dialogBackgroundColour = dp::theme::toColour (processor_.currentTheme().panelBgRgba());
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    dialogs_.add (o.launchAsync());
}

void DrumPersonaEditor::openDrummerEditor (DrummerEditorPanel::Mode mode)
{
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    auto panel = std::make_unique<DrummerEditorPanel> (processor_, mode, [self] (const juce::String& newId) {
        if (self == nullptr) return; // the editor closed with the dialog open
        if (newId.isNotEmpty()) self->processor_.setPersona (newId); // load the saved drummer
        self->rebuildPersonaPicker (newId); // refresh (+ select if any)
    });
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new dp::theme::ThemedDialogContent (std::move (panel), processor_.currentTheme()));
    o.dialogTitle =
        mode == DrummerEditorPanel::Mode::Edit ? TRANS ("Edit custom drummer") : TRANS ("New custom drummer");
    o.dialogBackgroundColour = dp::theme::toColour (processor_.currentTheme().panelBgRgba());
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    dialogs_.add (o.launchAsync());
}
std::vector<juce::Component*> DrumPersonaEditor::transportLockedComponents()
{
    // The two menus stay live: their items that wait for the stop are greyed in the menu.
    // The kit picker stays live too: a new kit plays from the next bars (publishKit), and a
    // retouched kit asks first (chooseKit); only Edit kit waits for the stop.
    std::vector<juce::Component*> list{ &styleBox_,     &personaBox_,  &moodBox_,  &addPartBtn_,    &partSetupDock_,
                                        &pocketDock_,   &habitsDock_,  &fillDock_, &editKitToggle_, &newLinkBtn_,
                                        &undoPartsBtn_, &undoListBtn_, &wizardBtn_ };
    for (auto* row : partRows_) list.push_back (row);
    return list;
}

bool DrumPersonaEditor::isTransportLocked (const juce::Component* c) const
{
    if (! transportLocked_ || c == nullptr) return false;
    auto* self = const_cast<DrumPersonaEditor*> (this);
    for (auto* locked : self->transportLockedComponents())
        if (locked == c || locked->isParentOf (c)) return true;
    return false;
}

void DrumPersonaEditor::refreshTransportLock()
{
    const bool playing = processor_.playing_.load (std::memory_order_relaxed);
    if (transportLockApplied_ && playing == transportLocked_) return;
    transportLocked_ = playing;
    transportLockApplied_ = true;
    for (auto* c : transportLockedComponents()) c->setEnabled (! playing);
    refreshPartLock(); // a locked part's tabs stay grey when the host stops
    if (playing && kitEditMode_) setKitEditMode (false); // the pads play again, the editing tools go away
}

void DrumPersonaEditor::timerCallback()
{
    refreshTransportLock();
    drumsHeader_.refresh();
    percPanel_.refresh();
    if (! processor_.hasLayer (DrumPersonaProcessor::LayerId::Percussion)
        && processor_.editedLayer() == DrumPersonaProcessor::LayerId::Percussion)
        activateLayer (DrumPersonaProcessor::LayerId::Drums); // the percussion taken out
    if (padsPercBtn_.isVisible()
        != (processor_.hasLayer (DrumPersonaProcessor::LayerId::Percussion) && padsFold_.isOpen()))
        layoutContent (canvas_.getWidth()); // the pads' Drums | Perc switch shows or hides
    percPanel_.applyTips(); // the linked Power's tip names the values it follows
    // The mixer greys the pads the song never strikes: composing the song is a few ms, so once a second.
    if (++songPadsTicks_ >= 15)
    {
        songPadsTicks_ = 0;
        if (mixerMode_) mixer_.setSongPads (processor_.songPads());
        processor_.noteSongChanges(); // the host learns the project changed (it offers to save)
    }
    // The kit changed under us (a project load, a menu, the list dialog): redraw.
    if (processor_.kitRevision() != kitViewRevision_) refreshKitView();
    // Another drummer (the picker, a style's suggestion, a project load): its kit gets the star.
    if (processor_.drums().loadedPersona != starredKitFor_)
    {
        applyDrummerTip(); // a drummer set by the host or a project: its tip names its kit too
        rebuildKitPicker();
    }
    // Another style (the picker, a project load): the drummers it suggests get the star.
    // A setting changed since the last part edit: Undo would lose it, so the bar goes.
    if (undoPartsBtn_.isVisible() && processor_.partsUndoText().isEmpty()) refreshUndoBar();
    if (processor_.loadedStyle != starredDrummersFor_)
    {
        applyStyleTip();
        rebuildPersonaPicker();
    }
    // Another drummer, or a project with another mood: the mood picker follows.
    if (processor_.drums().loadedPersona != moodListFor_ || processor_.songMood() != moodShown_)
    {
        rebuildMoodPicker();
        partSetupDock_.setPart (selectedPart_);
    }
    // Two strings already known: resolving the style in effect reads the library, not for 15 Hz.
    if (processor_.drums().loadedPersona + "|" + processor_.drums().loadedPercussionStyle != percussionListFor_)
    {
        rebuildPercussionPicker();
        resized(); // the picker shows or hides
    }
    if (const auto notices = processor_.takeLoadNotices(); ! notices.isEmpty())
    {
        juce::StringArray lines;
        for (const auto& n : notices) lines.add (juce::translate (n));
        dp::theme::showAlert (juce::MessageBoxOptions()
                                  .withIconType (juce::MessageBoxIconType::InfoIcon)
                                  .withTitle (TRANS ("Project"))
                                  .withMessage (lines.joinIntoString ("\n\n"))
                                  .withButton (TRANS ("OK"))
                                  .withAssociatedComponent (this),
                              nullptr);
    }
    const std::uint64_t playBar = processor_.currentBar_.load (std::memory_order_relaxed);
    const auto bar = processor_.structure_.partAtNoLoop ((std::uint32_t) playBar);
    const int playing = processor_.playing_.load (std::memory_order_relaxed) && bar ? (int) *bar : -1;
    // The repeat the playback is on, in the part that plays: where the bar is in the part, over its length.
    playingRep_ = -1;
    if (playing >= 0)
        if (const auto* part = processor_.structure_.at ((std::size_t) playing); part != nullptr && part->bars > 0)
            if (const auto start = processor_.structure_.barStartOf ((std::size_t) playing))
                playingRep_ = juce::jlimit (0, (int) part->reps - 1, (int) ((playBar - *start) / part->bars));
    if (playing != lastPlayingPart_)
    {
        lastPlayingPart_ = playing;
        for (int i = 0; i < partRows_.size(); ++i) partRows_[i]->setPlaying (i == playing);
        // During playback the selection follows the sounding part: same path as
        // a click, so the border moves AND the right-panel tabs (Part setup /
        // Pocket / Fill) track what is playing. On stop (playing == -1) the
        // selection stays where it was.
        if (playing >= 0 && (std::size_t) playing != selectedPart_) selectPart ((std::size_t) playing);
    }
    refreshSummaries();

    // Pad flash: pull the audio thread's hit bits, bump matching pads, decay.
    const dp::PieceMask hits = processor_.edited().hitMask_.exchangeClear();
    bool anyChange = false;
    for (int i = 0; i < dp::kNumPieces; ++i)
    {
        float v = padFlash_[(std::size_t) i];
        if (hits.test ((dp::Piece) i))
        {
            v = 1.0f;
            anyChange = true;
        }
        else if (v > 0.0f)
        {
            v = juce::jmax (0.0f, v - 0.18f);
            anyChange = true;
        }
        padFlash_[(std::size_t) i] = v;
    }
    if (! anyChange) return;
    if (mixerMode_)
        mixer_.setFlash (padFlash_); // the cards repaint only their light
    else
        canvas_.repaint (padArea_);
}

void DrumPersonaEditor::paint (juce::Graphics& g)
{
    // The editor itself only clears its background; all real content is painted
    // by the canvas inside the viewport (so it scrolls).
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void DrumPersonaEditor::paintCards (juce::Graphics& g)
{
    // Plain rounded cards, no border: the sections stand apart by their tint alone.
    const std::pair<juce::Rectangle<int>, dp::Rgba> cards[] = { { globalCard_, theme_.globalBgRgba() },
                                                                { partsCard_, theme_.partsBgRgba() },
                                                                { padsCard_, theme_.padsBgRgba() } };
    for (const auto& [r, c] : cards)
        if (! r.isEmpty()) dp::theme::paintSurface (g, r.toFloat(), dp::theme::toColour (c), 8.0f, theme_);
    // The section title bars, in relief.
    if (! globalTitleArea_.isEmpty()) dp::theme::paintTitleBar (g, globalTitleArea_.toFloat(), theme_);
    if (! structureArea_.isEmpty())
        dp::theme::paintTitleBar (g,
                                  structureArea_.withWidth (structureLeftWidth (structureArea_.getWidth()))
                                      .removeFromTop (kSectionTitleH)
                                      .toFloat(),
                                  theme_);
}

void DrumPersonaEditor::applySectionVisibility()
{
    const bool global = globalFold_.isOpen(), parts = partsFold_.isOpen(), pads = padsFold_.isOpen();
    // The two columns' headers and the percussion's column show with Global; the drums' own
    // widgets only while their column is open.
    drumsHeader_.setVisible (global);
    percPanel_.setVisible (global);
    const bool drumsShown = global && processor_.drumsOpen_;
    percussionBox_.setVisible (drumsShown && processor_.percussionistPlays());
    percussionBoxLabel_.setVisible (percussionBox_.isVisible());
    for (juce::Component* c : { (juce::Component*) &styleBoxLabel_,   (juce::Component*) &styleBox_,
                                (juce::Component*) &personaBoxLabel_, (juce::Component*) &personaBox_,
                                (juce::Component*) &drummerMenuBtn_,  (juce::Component*) &moodBoxLabel_,
                                (juce::Component*) &moodBox_,         (juce::Component*) &kitBoxLabel_,
                                (juce::Component*) &kitBox_,          (juce::Component*) &bridgeBoxLabel_,
                                (juce::Component*) &midiMenuBtn_,     (juce::Component*) &powerLabel_,
                                (juce::Component*) &powerSlider_,     (juce::Component*) &percLabel_,
                                (juce::Component*) &percSlider_,      (juce::Component*) &timingLabel_,
                                (juce::Component*) &timingSlider_,    (juce::Component*) &accentsLabel_,
                                (juce::Component*) &accentsSlider_,   (juce::Component*) &simplifyLabel_,
                                (juce::Component*) &simplifySlider_ })
        c->setVisible (drumsShown);
    for (auto* r : partRows_) r->setVisible (parts);
    addPartBtn_.setVisible (parts);
    newLinkBtn_.setVisible (parts);
    wizardBtn_.setVisible (parts);
    barLabBtn_.setVisible (parts);
    refreshUndoBar(); // shown only with the Parts card open
    rightTabs_.setVisible (parts);
    for (juce::Component* c : { (juce::Component*) &showPercToggle_, (juce::Component*) &padsModeBtn_,
                                (juce::Component*) &mixerModeBtn_, (juce::Component*) &editKitToggle_ })
        c->setVisible (pads);
    rhythmBtn_.setVisible (true); // the one control the Pads card keeps while it is folded
    mixer_.setVisible (pads && mixerMode_);
    for (auto* b : { &kitSaveAsBtn_, &kitSaveBtn_, &kitRevertBtn_, &kitDeleteBtn_, &kitListBtn_, &kitChokeBtn_,
                     &kitImportBtn_, &kitLibraryBtn_ })
        b->setVisible (pads && kitEditMode_);
    kitWarnLabel_.setVisible (pads && kitEditMode_);
    // (the mixer's sound toggle, MIDI-only note and reset follow in layoutKitControls)
    for (auto* fold : { &globalFold_, &partsFold_, &padsFold_ })
    {
        fold->setColour (dp::theme::toColour (theme_.textRgba()));
        fold->chevron.setPlate (dp::theme::toColour (theme_.panelBgRgba()), theme_.cardSurfaces());
    }
}

void DrumPersonaEditor::paintContent (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
    // The window is one sheet behind the header and the cards alike, in the cards' tint (no step
    // between the header, the margins and the cards), with the theme's texture if it has one. The
    // sheet has no edges of its own: only the cards are raised.
    dp::theme::paintTexture (g, canvas_.getLocalBounds().toFloat(), dp::theme::toColour (theme_.globalBgRgba()), 0.0f,
                             theme_.surfaces);
    paintCards (g);
    if (! drumsColumnArea_.isEmpty()) // the drums' column, framed like the percussion's (lit: the edited layer)
    {
        const bool active = processor_.editedLayer() == DrumPersonaProcessor::LayerId::Drums;
        const auto accent = dp::theme::toColour (theme_.accentRgba());
        g.setColour (active ? accent : accent.withAlpha (0.45f));
        g.drawRoundedRectangle (drumsColumnArea_.toFloat().reduced (active ? 1.0f : 0.5f), 7.0f, active ? 2.0f : 1.0f);
    }
    // Header: a reserved (empty) logo square + the plugin title, left-aligned.
    {
        g.setColour (dp::theme::toColour (theme_.textRgba()));
        if (logo_.isValid()) // the mask takes the text colour: it follows Dark and Light
            g.drawImage (logo_, logoArea_.toFloat(), juce::RectanglePlacement::centred, true);
        g.setFont (dp::theme::font (40.0f, juce::Font::bold));
        g.drawText ("DrumPersona", titleArea_.reduced (8, 0), juce::Justification::centredLeft);
    }

    // --- Right column header (part label + active-tab underline). The Pocket
    // and Fill docks are the content of a native TabbedComponent laid out in
    // the right column of structureArea_. The old read-only Pocket list is gone
    // (the Pocket dock replaces it). We only paint the part label above the tabs.
    if (! rightHeaderArea_.isEmpty())
    {
        // "3. Chorus" behind a swatch of the part's colour, so the tabs read as
        // the part framed on the left (the row's number, name and colour).
        auto hdr = rightHeaderArea_.reduced (6, 0);
        if (const auto* p = processor_.structure_.at (selectedPart_))
        {
            const auto swatch = hdr.removeFromLeft (6).withSizeKeepingCentre (6, 20).toFloat();
            g.setColour (dp::theme::toColour (theme_.sectionRgba (p->kind)));
            g.fillRoundedRectangle (swatch, 2.0f);
            hdr.removeFromLeft (8);
            juce::String partName = juce::String ((int) selectedPart_ + 1) + ". " + PartRow::kindLabel (p->kind);
            if (p->locked) partName << "  (" << TRANS ("locked") << ")";
            g.setColour (dp::theme::toColour (theme_.textRgba()));
            g.setFont (dp::theme::font (19.0f, juce::Font::bold)); // the part the tabs act on, prominent
            g.drawText (partName, hdr, juce::Justification::centredLeft);
        }
    }

    // "Parts" title over the left column, then the column headers (open only).
    g.setColour (dp::theme::toColour (theme_.textRgba()));
    g.setFont (dp::theme::font (kSectionTitlePx, juce::Font::bold));
    auto hdr = structureArea_.withWidth (structureLeftWidth (structureArea_.getWidth()));
    auto partsTitle = hdr.removeFromTop (kSectionTitleH);
    partsTitle.removeFromLeft (8); // the bar behind it is painted with the cards
    g.drawText (TRANS ("Parts"), partsTitle, juce::Justification::centredLeft);
    // Column headers, from the rows' own layout so they line up.
    if (partsFold_.isOpen())
    {
        const auto cols = PartRow::columns (hdr.removeFromTop (kColumnHeaderH).withHeight (32));
        g.setColour (dp::theme::toColour (theme_.widgetActiveRgba()).brighter (0.4f));
        g.setFont (dp::theme::font (10.0f, juce::Font::bold));
        const auto head = [&] (juce::Rectangle<int> col, const juce::String& text, juce::Justification j) {
            g.drawText (text.toUpperCase(), col.withY (hdr.getY() - kColumnHeaderH).withHeight (kColumnHeaderH), j,
                        false);
        };
        head (cols.kind, TRANS ("Part"), juce::Justification::centredLeft);
        head (cols.bars, TRANS ("Bars"), juce::Justification::centred);
        head (cols.reps, TRANS ("Repeats"), juce::Justification::centred);
        head (cols.link, TRANS ("Link"), juce::Justification::centredLeft);
        head (cols.lock.expanded (14, 0), TRANS ("Lock"), juce::Justification::centred);
        head (cols.order, TRANS ("Order"), juce::Justification::centred);
        if (processor_.hasLayer (DrumPersonaProcessor::LayerId::Percussion))
            head (cols.perc.expanded (8, 0), TRANS ("Perc"), juce::Justification::centred);
    }
    // "Global controls" title, painted like the Parts title so the section titles match.
    g.setColour (dp::theme::toColour (theme_.textRgba()));
    g.setFont (dp::theme::font (kSectionTitlePx, juce::Font::bold));
    if (! globalTitleArea_.isEmpty())
    {
        auto globalTitle = globalTitleArea_;
        globalTitle.removeFromLeft (8);
        g.drawText (TRANS ("Global controls"), globalTitle, juce::Justification::centredLeft);
    }
    // Folded: what the card holds, in its title bar (the Parts and Pads cards do the same).
    if (! globalSummaryArea_.isEmpty())
    {
        g.setFont (dp::theme::font (15.0f));
        g.drawText (globalSummaryText(), globalSummaryArea_, juce::Justification::centred, true);
    }
    if (! partsSummaryArea_.isEmpty())
        dp::ui::paintPartMarks (g, partMarks(), partsSummaryArea_.toFloat(), (float) kSectionTitleH, theme_);

    // --- Pad grid: every Piece in a fixed 6-column grid so a pad keeps
    // its position between kits. Present pads are live and flash when struck;
    // absent pads draw as pale disabled placeholders (so the full template is
    // visible). WCAG 1.4.3 exempts disabled components from contrast. ---
    if (! padArea_.isEmpty()) paintPads (g);
}

void DrumPersonaEditor::resized()
{
    // Remember the size so the host persists it with the project -- but
    // ONLY once init/restore is done, so the wrapper's startup resize can't
    // clobber the saved size with the default.
    if (initDone_)
    {
        processor_.editorW_ = getWidth();
        processor_.editorH_ = getHeight();
    }

    // The viewport fills the window; lay the content out at the visible width.
    // JUCE's documented Viewport pattern (PropertyPanel::updatePropHolderLayout)
    // lays out TWICE: the first pass can make the content tall enough that the
    // vertical scrollbar appears, which shrinks getMaximumVisibleWidth(); a
    // second pass at the new width keeps the right column from being clipped by
    // the scrollbar.
    viewport_.setBounds (getLocalBounds());
    const int w1 = viewport_.getMaximumVisibleWidth();
    layoutContent (w1);
    const int w2 = viewport_.getMaximumVisibleWidth();
    if (w2 != w1) layoutContent (w2);
}

void DrumPersonaEditor::selectPart (std::size_t i)
{
    selectedPart_ = i;
    for (int r = 0; r < partRows_.size(); ++r) partRows_[r]->setSelected ((std::size_t) r == i);
    partSetupDock_.setPart (i);
    pocketDock_.setPart (i);
    habitsDock_.setPart (i);
    fillDock_.setPart (i);
    refreshPartLock();
    canvas_.repaint();
}

void DrumPersonaEditor::refreshPartLock()
{
    const auto* p = processor_.structure_.at (selectedPart_);
    const bool locked = p != nullptr && p->locked;
    for (juce::Component* dock :
         { (juce::Component*) &pocketDock_, (juce::Component*) &habitsDock_, (juce::Component*) &fillDock_ })
        dock->setEnabled (! transportLocked_ && ! locked);
    partSetupDock_.setPartLocked (locked);
}

bool DrumPersonaEditor::isPartLocked (const juce::Component* c) const
{
    const auto* p = processor_.structure_.at (selectedPart_);
    if (p == nullptr || ! p->locked || c == nullptr) return false;
    for (const juce::Component* dock : { (const juce::Component*) &pocketDock_, (const juce::Component*) &habitsDock_,
                                         (const juce::Component*) &fillDock_ })
        if (dock == c || dock->isParentOf (c)) return true;
    return partSetupDock_.greysWhenLocked (c);
}

int DrumPersonaEditor::structureLeftWidth (int structureWidth)
{
    // The part rows take 56%, never less than a row needs while the tabs keep 300 px.
    return juce::jmax (structureWidth * 56 / 100, juce::jmin (PartRow::kMinWidth, structureWidth - 300));
}

void DrumPersonaEditor::layoutContent (int width)
{
    // Lay the stacked bands out on a generous unbounded height (the layout is
    // deterministic, fixed-height bands), then size the canvas to the bottom we
    // actually used. Bounding `full` to the window height would truncate the
    // lower bands (pads, bar editor) on a short window and defeat scrolling.
    auto full = juce::Rectangle<int> (0, 0, width, 100000);
    auto area = full.reduced (20);
    // Header row, two columns: left = (reserved logo square) + plugin title;
    // right (smaller) = build stamp button above the Theme menu.
    {
        auto header = area.removeFromTop (64);
        // The band behind it, across the window and down to the middle of the gap above the cards.
        headerArea_ = juce::Rectangle<int> (0, 0, width, header.getBottom() + 7);
        // Prefs (theme, language, note names, build stamp), right, centred on the title; "?" (About) right of it.
        aboutBtn_.setBounds (header.removeFromRight (32).withSizeKeepingCentre (32, 26));
        header.removeFromRight (6);
        prefsBtn_.setBounds (header.removeFromRight (120).withSizeKeepingCentre (120, 26));
        // The logo keeps its own proportions at the header's height (the picture sets them), then the title.
        const float logoRatio = logo_.isValid() ? (float) logo_.getWidth() / (float) logo_.getHeight() : 1.0f;
        logoArea_ = header.removeFromLeft (juce::roundToInt ((float) header.getHeight() * logoRatio));
        titleArea_ = header;
    }
    area.removeFromTop (14); // the Global card's top edge, below the header
    // Section 1, Global controls: its title bar (the fold), then the pickers and the dials.
    const int globalTop = area.getY();
    globalTitleArea_ = area.removeFromTop (kSectionTitleH);
    const auto placeFold = [] (SectionFold& fold, juce::Rectangle<int> titleRow) {
        fold.bar.setBounds (titleRow);
        fold.chevron.setBounds (titleRow.removeFromRight (28).withSizeKeepingCentre (24, 24));
    };
    placeFold (globalFold_, globalTitleArea_);
    // Folded: the summary sits in the middle of the bar, in a room that clears its own title and
    // mirrors it on the right: the three summaries share one centre, whatever their titles.
    const auto titleWidth = [] (const juce::String& s) {
        return juce::roundToInt (
            juce::GlyphArrangement::getStringWidth (dp::theme::font (kSectionTitlePx, juce::Font::bold), s));
    };
    globalSummaryArea_ = globalFold_.isOpen() ? juce::Rectangle<int>()
                                              : summaryZone (globalTitleArea_, titleWidth (TRANS ("Global controls")));
    drumsColumnArea_ = {}; // set below while the columns show
    if (globalFold_.isOpen())
    {
        area.removeFromTop (2);
        // Two columns, the drums' and the percussion's: one open alone takes the width (a folded one
        // is a strip), both open share it.
        const bool dOpen = processor_.drumsOpen_, pOpen = processor_.percOpen_, both = dOpen && pOpen;
        constexpr int kStrip = 44, kColumnGap = 10;
        const auto band = area;
        juce::Rectangle<int> percCol;
        if (both)
        {
            percCol = area.removeFromRight ((area.getWidth() - kColumnGap) / 2);
            area.removeFromRight (kColumnGap);
        }
        else if (! pOpen)
        {
            percCol = area.removeFromRight (kStrip);
            area.removeFromRight (kColumnGap);
        }
        else
        {
            const auto strip = area.removeFromLeft (kStrip);
            area.removeFromLeft (kColumnGap);
            percCol = area;
            area = strip;
        }
        const int columnsTop = area.getY();
        drumsHeader_.setStrip (! dOpen);
        if (dOpen) drumsHeader_.setBounds (area.removeFromTop (24));
        // The pickers: Style | Drummer [Drummer menu], the song's mood under the drummer, then
        // Kit | MIDI and reports. Half a window wide, one picker a row.
        const auto pickerRow = [&] (TipLabel& lL, juce::Component& l, TipLabel& rL, juce::Component& r,
                                    juce::Component* menu) {
            juce::Rectangle<int> left, right;
            if (both)
            {
                left = area.removeFromTop (44).reduced (4, 0);
                area.removeFromTop (6);
                right = area.removeFromTop (44).reduced (4, 0);
            }
            else
            {
                auto pick = area.removeFromTop (44);
                left = pick.removeFromLeft (pick.getWidth() / 2).reduced (4, 0);
                right = pick.reduced (4, 0);
            }
            lL.setBounds (left.removeFromTop (16));
            l.setBounds (left.removeFromTop (22));
            rL.setBounds (right.removeFromTop (16));
            auto line = right.removeFromTop (22);
            if (menu != nullptr)
            {
                menu->setBounds (line.removeFromRight (96));
                line.removeFromRight (4);
            }
            r.setBounds (line);
            area.removeFromTop (6);
        };
        pickerRow (styleBoxLabel_, styleBox_, personaBoxLabel_, personaBox_, &drummerMenuBtn_);
        {
            // The song's mood, under the drummer it belongs to (the right half); a percussionist's
            // percussion style under the style (the left half).
            auto pick = area.removeFromTop (44);
            // Half a window wide, a drummer has no percussion style: the mood takes the row.
            const bool moodAlone = both && ! processor_.percussionistPlays();
            auto left = pick.removeFromLeft (moodAlone ? 0 : pick.getWidth() / 2).reduced (moodAlone ? 0 : 4, 0);
            percussionBoxLabel_.setBounds (left.removeFromTop (16));
            percussionBox_.setBounds (left.removeFromTop (22));
            auto half = pick.reduced (4, 0);
            moodBoxLabel_.setBounds (half.removeFromTop (16));
            moodBox_.setBounds (
                half.removeFromTop (22).withTrimmedRight (both ? 0 : 100)); // aligned with the drummer box
            area.removeFromTop (6);
        }
        pickerRow (kitBoxLabel_, kitBox_, bridgeBoxLabel_, midiMenuBtn_, nullptr);
        area.removeFromTop (8);
        auto row = area.removeFromTop (160); // dials: fixed band
        const int quarter = row.getWidth() / 5; // five dials
        auto col1 = row.removeFromLeft (quarter);
        auto col2 = row.removeFromLeft (quarter);
        auto col3 = row.removeFromLeft (quarter);
        // A dial's bounds are where the mouse acts: only its circle and value box, centred in
        // the column. LookAndFeel_V4::drawRotarySlider draws the circle in the area over the text
        // box (getSliderLayout), as wide as that area is high; the value box is 90 px wide.
        const auto dialIn = [] (juce::Rectangle<int> col, const juce::Slider& s) {
            const auto b = col.reduced (10);
            const int w = juce::jmax (s.getTextBoxWidth(), b.getHeight() - s.getTextBoxHeight());
            return b.withSizeKeepingCentre (juce::jmin (w, b.getWidth()), b.getHeight());
        };
        powerLabel_.setBounds (col1.removeFromTop (24));
        powerSlider_.setBounds (dialIn (col1, powerSlider_));
        percLabel_.setBounds (col2.removeFromTop (24));
        percSlider_.setBounds (dialIn (col2, percSlider_));
        timingLabel_.setBounds (col3.removeFromTop (24));
        timingSlider_.setBounds (dialIn (col3, timingSlider_));
        auto col4 = row.removeFromLeft (quarter);
        accentsLabel_.setBounds (col4.removeFromTop (24));
        accentsSlider_.setBounds (dialIn (col4, accentsSlider_));
        simplifyLabel_.setBounds (row.removeFromTop (24)); // col5 (remainder)
        simplifySlider_.setBounds (dialIn (row, simplifySlider_));
        // Both columns as tall as the taller; a strip as tall as the open column.
        const int percH = pOpen ? dp::ui::PercussionPanel::preferredHeight (percCol.getWidth()) : 0;
        const int bottom = juce::jmax (dOpen ? area.getY() : columnsTop, columnsTop + percH, columnsTop + 180);
        if (! dOpen) drumsHeader_.setBounds (area.withTop (columnsTop).withBottom (bottom));
        // Framed with two layers only: alone, the drums are Global controls as before.
        drumsColumnArea_ = dOpen && processor_.hasLayer (DrumPersonaProcessor::LayerId::Percussion)
            ? drumsHeader_.getBounds().getUnion (area.withHeight (1)).withBottom (bottom).expanded (4, 2)
            : juce::Rectangle<int>();
        percPanel_.setStrip (! pOpen);
        percPanel_.setBounds (percCol.withTop (columnsTop).withBottom (bottom));
        area = band.withTop (bottom);
    }
    // A card reaches 8 px around its section; 10 px between two cards.
    const auto cardOf = [&full] (int top, int bottom) {
        return juce::Rectangle<int> (12, top - 8, full.getWidth() - 24, bottom - top + 16);
    };
    globalCard_ = cardOf (globalTop, area.getY());
    area.removeFromTop (26);
    // Section 2, Parts: left = compact part rows, right = Part setup | Pocket | Habits | Fill tabs.
    // A minimum height so the right column stays usable even with few parts.
    const int prH = 32; // a single compact structural line per part
    const int headerH = kSectionTitleH + kColumnHeaderH; // the "Parts" title bar + the column headers
    const int rowsNeeded =
        (int) partRows_.size() * prH + 28 + kToolLineH + 2 /*Add part, then the Bar Lab line*/ + kPartsButtonGap;
    const int minRightH = 360; // big name + tab bar + a Fill accordion section open
    layoutDotRows_ = dp::ui::dotRowsNeeded (partMarks());
    const int structH = partsFold_.isOpen() ? headerH + juce::jmax (rowsNeeded, minRightH)
                                            : kSectionTitleH + kFoldedPartsExtraH
            + (dp::ui::dotRowsNeeded (partMarks()) - 1) * juce::roundToInt (dp::ui::kDotDiameter + dp::ui::kRowGap);
    structureArea_ = area.removeFromTop (structH);
    placeFold (partsFold_, structureArea_.withHeight (kSectionTitleH));
    partsCard_ = cardOf (structureArea_.getY(), structureArea_.getBottom());
    partsSummaryArea_ =
        partsFold_.isOpen() ? juce::Rectangle<int>() : summaryZone (structureArea_, titleWidth (TRANS ("Parts")));
    area.removeFromTop (26);
    // Section 3, Pads: a fixed band sized for every pad (shownPads()) in 6 columns (so the
    // layout is deterministic and the canvas height below is exact); folded, its title bar.
    const int padRows = (shownPads() + 5) / 6;
    padsBarRows_ = padsFold_.isOpen() ? layoutPadsBars (area.withHeight (kSectionTitleH), false) : 0;
    const int cellH = mixerMode_ ? dp::ui::PadCard::kCardH : 48; // a mixer card holds four rows of controls
    const int padBandH = ! padsFold_.isOpen()
        ? kSectionTitleH
        : kSectionTitleH + (kitEditMode_ ? kKitToolbarH : 0) + padsBarRows_ * kMixerBarH /*the pads' bar*/
            + (mixerMode_ ? dp::ui::MixerPanel::kStripH : 0) /*the main output strip*/
            + padRows * (cellH + 4);
    padArea_ = area.removeFromTop (padBandH);
    placeFold (padsFold_, padArea_.withHeight (kSectionTitleH));
    padsCard_ = cardOf (padArea_.getY(), padArea_.getBottom());
    layoutKitControls();
    // Part rows on the LEFT, now a single compact line each (structure only);
    // the per-part settings moved to the right-panel tabs. Buttons below them.
    auto rowsCol = structureArea_;
    auto leftHalf = rowsCol.removeFromLeft (structureLeftWidth (rowsCol.getWidth()));
    leftHalf.removeFromTop (headerH); // the "Parts" title bar + column headers (painted)
    for (auto* pr : partRows_) pr->setBounds (leftHalf.removeFromTop (prH));
    {
        auto addRow = leftHalf.removeFromTop (26);
        // The menu's name, at its own width (at most half the row): Add part takes the rest.
        const int optionsW =
            juce::GlyphArrangement::getStringWidthInt (
                getLookAndFeel().getTextButtonFont (newLinkBtn_, addRow.getHeight()), newLinkBtn_.getButtonText())
            + 24;
        newLinkBtn_.setBounds (addRow.removeFromRight (juce::jmin (optionsW, addRow.getWidth() / 3)).reduced (2));
        addPartBtn_.setBounds (addRow.reduced (2));
        // A gap, then the line of the two windows that build the song: Bar Lab, Song wizard, and the Undo
        // controls on the right.
        leftHalf.removeFromTop (kPartsButtonGap);
        auto undoRow = leftHalf.removeFromTop (kToolLineH);
        // The undo controls keep their own height, centred on the taller line.
        undoListBtn_.setBounds (undoRow.removeFromRight (28).withSizeKeepingCentre (24, 22));
        undoPartsBtn_.setBounds (undoRow.removeFromRight (70).withSizeKeepingCentre (66, 22));
        // Each as wide as its icon and words (plus the 2 px margin each side that reduced() takes).
        barLabBtn_.setBounds (
            undoRow.removeFromLeft (juce::jmin (barLabBtn_.preferredWidth() + 4, undoRow.getWidth() / 2)).reduced (2));
        wizardBtn_.setBounds (
            undoRow.removeFromLeft (juce::jmin (wizardBtn_.preferredWidth() + 4, undoRow.getWidth())).reduced (2));
        undoNote_.setBounds (undoRow.reduced (2, 0));
    }

    // Right column of zone 2: the big part name, then the native TabbedComponent
    // (Part setup | Pocket | Fill). Width uses the real visible content width so
    // nothing is clipped by the main viewport's scrollbar.
    auto rightCol = structureArea_;
    rightCol.removeFromLeft (structureLeftWidth (rightCol.getWidth()) + 10);
    rightHeaderArea_ = rightCol.removeFromTop (kSectionTitleH); // big part name band
    if (! partsFold_.isOpen()) rightHeaderArea_ = {}; // folded: no part name to paint
    rightTabs_.setBounds (rightCol);
    {
        // With two layers, Drums | Perc beside the part name: the layer the tabs edit.
        const bool two = processor_.hasLayer (DrumPersonaProcessor::LayerId::Percussion) && partsFold_.isOpen();
        dockDrumsBtn_.setVisible (two);
        dockPercBtn_.setVisible (two);
        auto seg = rightHeaderArea_.withTrimmedRight (40).removeFromRight (126).withSizeKeepingCentre (126, 24);
        dockPercBtn_.setBounds (seg.removeFromRight (60));
        dockDrumsBtn_.setBounds (seg);
    }

    // Size the canvas to the height actually used (bottom of the pad band +
    // margin) -- single source of truth, like PropertyPanel's holder. The
    // Viewport scrolls when this exceeds the window height. Resize when EITHER
    // the width or the height changed: on a horizontal-only window resize `used`
    // is unchanged, but the canvas must still widen to follow the window (else
    // the content stays drawn at the old width and the right column is clipped).
    const int used =
        juce::jmax (padsCard_.getBottom(), juce::jmax (structureArea_.getBottom(), padArea_.getBottom())) + 20;
    applySectionVisibility();
    refreshSummaries();
    if (canvas_.getWidth() != width || canvas_.getHeight() != used) canvas_.setSize (width, used);
}

void DrumPersonaEditor::padClicked (juce::Point<int> pos)
{
    if (! padArea_.contains (pos) || mixerMode_ || ! padsFold_.isOpen()) return;
    const auto grid = padGridArea();
    const int cols = 6;
    const int rows = (shownPads() + cols - 1) / cols;
    const int gap = 4;
    const int cw = (grid.getWidth() - gap * (cols - 1)) / cols;
    const int ch = juce::jmin (64, (grid.getHeight() - gap * (rows - 1)) / rows);
    if (cw <= 0 || ch <= 0) return;
    for (int i = 0; i < shownPads(); ++i)
    {
        const int cx = i % cols, cy = i / cols;
        juce::Rectangle<int> cell (grid.getX() + cx * (cw + gap), grid.getY() + cy * (ch + gap), cw, ch);
        if (! cell.contains (pos)) continue;
        if (kitEditMode_)
        {
            // Editing the kit: a click opens the pad's menu instead of playing it.
            showPadMenu ((dp::Piece) i, canvas_.localAreaToGlobal (cell));
            return;
        }
        // The audition plays what the song would: a redirected pad sounds its
        // target; a muted pad, or one the kit does not play, stays silent.
        auto piece = (dp::Piece) i;
        if (const auto to = dp::padRedirectTarget (kitView_, piece)) piece = *to;
        if (dp::findKitPiece (kitView_, piece) != nullptr)
        {
            processor_.auditionPiece ((int) piece); // UI -> audio: emit the note
            padFlash_[(std::size_t) piece] = 1.0f; // immediate visual flash
            canvas_.repaint (padArea_);
        }
        return;
    }
}

juce::StringArray DrumPersonaEditor::partInitials() const
{
    juce::StringArray labels;
    for (int k = 0; k < dp::kNumSectionKinds; ++k) labels.add (PartRow::kindLabel ((dp::SectionKind) k));
    const auto byKind = dp::ui::sectionInitials (labels);
    juce::StringArray out;
    for (const auto& p : processor_.structure_.parts()) out.add (byKind[(int) p.kind]);
    return out;
}

juce::String DrumPersonaEditor::globalSummaryText() const
{
    auto text = dp::ui::globalSummary (styleBox_.getText(), personaBox_.getText(), kitBox_.getText());
    using LayerId = DrumPersonaProcessor::LayerId;
    if (processor_.hasLayer (LayerId::Percussion)) // one line a layer: the percussion after the drums
    {
        const auto& P = processor_.layer (LayerId::Percussion);
        text << "  |  " << TRANS ("Percussion") << ": " << DrumPersonaProcessor::personaName (P.loadedPersona)
             << juce::String::fromUTF8 (" \xC2\xB7 ") << DrumPersonaProcessor::kitName (P.loadedKit)
             << juce::String::fromUTF8 (" \xC2\xB7 ") << TRANS ("Power") << " "
             << juce::roundToInt (processor_.layerPower (LayerId::Percussion) * 100.0f);
    }
    return text;
}

void DrumPersonaEditor::refreshSummaries()
{
    // The arrangement changed under a folded bar (a project load, a host restore): its height follows.
    if (! partsFold_.isOpen() && dp::ui::dotRowsNeeded (partMarks()) != layoutDotRows_)
    {
        layoutContent (canvas_.getWidth());
        canvas_.repaint();
        return; // layoutContent called refreshSummaries again, with the new room
    }
    const auto initials = partInitials();
    const auto global = globalFold_.isOpen() ? juce::String() : globalSummaryText();
    juce::String parts; // what the bar says, to redraw it only when it changes
    if (! partsFold_.isOpen())
        for (const auto& m : partMarks())
            parts << m.initial << ":" << m.reps << ":" << m.rep << (m.playing ? "*" : "") << "/";
    if (global != drawnGlobalSummary_)
    {
        drawnGlobalSummary_ = global;
        canvas_.repaint (globalSummaryArea_);
        globalFold_.chevron.setDescription (global); // a screen reader has no use for painted text
    }
    if (parts != drawnPartsSummary_)
    {
        drawnPartsSummary_ = std::move (parts);
        canvas_.repaint (partsSummaryArea_);
        partsFold_.chevron.setDescription (partsFold_.isOpen() ? juce::String() : initials.joinIntoString (" "));
    }
}

juce::Rectangle<int> DrumPersonaEditor::summaryZone (juce::Rectangle<int> bar, int titleWidth) const
{
    const int reserve = titleWidth + 16;
    constexpr int chevron = 40;
    auto room = bar.withTrimmedLeft (reserve).withTrimmedRight (reserve);
    if (room.getWidth() < 120) room = bar.withTrimmedLeft (reserve).withTrimmedRight (chevron); // a narrow window
    return room;
}

std::vector<dp::ui::PartMark> DrumPersonaEditor::partMarks() const
{
    const auto initials = partInitials();
    std::vector<dp::ui::PartMark> marks;
    const auto& parts = processor_.structure_.parts();
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const bool playing = (int) i == lastPlayingPart_;
        marks.push_back ({ initials[(int) i], (int) parts[i].reps, playing ? playingRep_ : -1, playing });
    }
    return marks;
}
