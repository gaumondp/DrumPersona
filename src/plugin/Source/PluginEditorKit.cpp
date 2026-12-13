// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "PluginEditor.h"

#include "KitPanels.h"
#include "RhythmPanel.h"
#include "BarLab.h"
#include "SoundEditor.h"
#include "KitLibraryWindow.h"
#include "OutputsWindow.h"
#include "AboutPanel.h"
#include "dp_model/kit_edit.hpp"

// The kit editor's side of the editor: the "Edit kit" switch, the toolbar, the
// pads drawn with their state, the pad menu, the save / revert / delete
// actions and the dialogs. Off, the pads play and nothing here shows.

namespace
{
/**
 * A piece as the user reads it, in the UI language (never the XML identifier).
 * @param p the piece.
 * @return its translated name.
 */
juce::String pieceName (dp::Piece p)
{
    using P = dp::Piece;
    switch (p)
    {
        case P::Kick:          return TRANS ("Kick");
        case P::Kick2:         return TRANS ("Kick 2");
        case P::Snare:         return TRANS ("Snare");
        case P::SnareRimshot:  return TRANS ("Snare rimshot");
        case P::SideStick:     return TRANS ("Side stick");
        case P::ClosedHat:     return TRANS ("Closed hi-hat");
        case P::PedalHat:      return TRANS ("Pedal hi-hat");
        case P::OpenHat:       return TRANS ("Open hi-hat");
        case P::HighTom:       return TRANS ("High tom");
        case P::HighMidTom:    return TRANS ("High-mid tom");
        case P::LowMidTom:     return TRANS ("Low-mid tom");
        case P::LowTom:        return TRANS ("Low tom");
        case P::FloorTom:      return TRANS ("Floor tom");
        case P::LowFloorTom:   return TRANS ("Low floor tom");
        case P::Ride:          return TRANS ("Ride");
        case P::RideBell:      return TRANS ("Ride bell");
        case P::Crash1:        return TRANS ("Crash 1");
        case P::Crash2:        return TRANS ("Crash 2");
        case P::China:         return TRANS ("China");
        case P::Splash:        return TRANS ("Splash");
        case P::Cowbell:       return TRANS ("Cowbell");
        case P::Tambourine:    return TRANS ("Tambourine");
        case P::Triangle:      return TRANS ("Triangle");
        case P::CongaHigh:     return TRANS ("High conga");
        case P::CongaLow:      return TRANS ("Low conga");
        case P::Bongo:         return TRANS ("Bongo");
        case P::Timbale:       return TRANS ("Timbale");
        case P::Maracas:       return TRANS ("Maracas");
        case P::Cabasa:        return TRANS ("Cabasa");
        case P::Claves:        return TRANS ("Claves");
        case P::Guiro:         return TRANS ("Guiro");
        case P::Agogo:         return TRANS ("Agogo");
        case P::WoodBlock:     return TRANS ("Wood block");
        case P::HandClap:      return TRANS ("Hand clap");
        case P::Sticks:        return TRANS ("Sticks");
        case P::Snare2:        return TRANS ("Snare 2");
        case P::HalfOpenHat:   return TRANS ("Half-open hi-hat");
        case P::Ride2:         return TRANS ("Ride 2");
        case P::Rototom1:      return TRANS ("Rototom 1");
        case P::Rototom2:      return TRANS ("Rototom 2");
        case P::Rototom3:      return TRANS ("Rototom 3");
        case P::Rototom4:      return TRANS ("Rototom 4");
        case P::BrushSweep:    return TRANS ("Brush sweep");
        // The percussion slots: named by their drum or percussion and their sound, below.
        case P::HandDrum1Bass:
        case P::HandDrum1Open:
        case P::HandDrum1Slap:
        case P::HandDrum1Mute:
        case P::HandDrum2Bass:
        case P::HandDrum2Open:
        case P::HandDrum2Slap:
        case P::HandDrum2Mute:
        case P::HandDrum3Bass:
        case P::HandDrum3Open:
        case P::HandDrum3Slap:
        case P::HandDrum3Mute:
        case P::HandDrum4Bass:
        case P::HandDrum4Open:
        case P::HandDrum4Slap:
        case P::HandDrum4Mute:
        case P::Perc1Main:
        case P::Perc1Alt:
        case P::Perc2Main:
        case P::Perc2Alt:
        case P::Perc3Main:
        case P::Perc3Alt:
        case P::Perc4Main:
        case P::Perc4Alt:
        case P::Perc5Main:
        case P::Perc5Alt:
        case P::Perc6Main:
        case P::Perc6Alt:
        case P::Perc7Main:
        case P::Perc7Alt:
        case P::Perc8Main:
        case P::Perc8Alt:      break;
    }
    if (const auto drum = dp::handDrumOf (p))
    {
        static const char* const sounds[] = { NEEDS_TRANS ("bass"), NEEDS_TRANS ("open"), NEEDS_TRANS ("slap"),
                                              NEEDS_TRANS ("mute") };
        return TRANS ("Hand drum %1: %2")
            .replace ("%1", juce::String (drum->first))
            .replace ("%2", TRANS (sounds[(int) drum->second]));
    }
    if (const auto perc = dp::percOf (p))
        return TRANS ("Percussion %1: %2")
            .replace ("%1", juce::String (perc->first))
            .replace ("%2", perc->second == dp::PercSound::Main ? TRANS ("main") : TRANS ("alternate"));
    return {};
}

/** Width of a button that fits its text. */
int fitWidth (const juce::Button& b)
{ return juce::roundToInt (juce::GlyphArrangement::getStringWidth (dp::theme::font (13.0f), b.getButtonText())) + 26; }
} // namespace

juce::Rectangle<int> DrumPersonaEditor::padGridArea() const
{
    auto a = padArea_;
    a.removeFromTop (kSectionTitleH); // the "Pads (...)" title bar
    if (kitEditMode_) a.removeFromTop (kKitToolbarH);
    a.removeFromTop (padsBarRows_ * kMixerBarH); // the pads' bar
    return a;
}

juce::String DrumPersonaEditor::padLabelOf (dp::Piece p) const
{
    if (const auto* pad = dp::findKitPiece (kitView_, p); pad != nullptr && ! pad->label.empty())
        return juce::String (pad->label);
    return pieceName (p);
}

void DrumPersonaEditor::applyKitTexts()
{
    // The kit controls' words, in the current language (built once, re-run on a language change).
    editKitToggle_.setButtonText (TRANS ("Edit kit"));
    editKitToggle_.setTooltip (TRANS ("Turn on to change the kit: add or remove pads, mute or redirect them, "
                                      "change their MIDI notes. Available while the host is stopped."));
    kitSaveAsBtn_.setButtonText (TRANS ("Save as new kit..."));
    kitSaveAsBtn_.setTooltip (TRANS ("Keep the kit as it is now as a new kit of your own"));
    kitSaveBtn_.setButtonText (TRANS ("Save"));
    kitSaveBtn_.setTooltip (
        TRANS ("Save the changes over this kit of yours (a kit that came with DrumPersona is never overwritten)"));
    kitRevertBtn_.setButtonText (TRANS ("Revert to kit"));
    kitRevertBtn_.setTooltip (TRANS ("Drop the changes and go back to the kit as it was loaded"));
    kitDeleteBtn_.setButtonText (TRANS ("Delete this kit"));
    kitDeleteBtn_.setTooltip (TRANS ("Move this kit of yours to the trash"));
    kitListBtn_.setButtonText (TRANS ("List..."));
    kitListBtn_.setTooltip (TRANS ("The pads as a list you can use with the keyboard"));
    kitChokeBtn_.setButtonText (TRANS ("Choke groups") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
    kitChokeBtn_.setTooltip (TRANS ("Pads that cut each other's sound, as a closed hi-hat stops the open one or a "
                                    "palm damps a drum"));
    kitImportBtn_.setButtonText (TRANS ("Import .sf2 / .sfz") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
    kitImportBtn_.setTooltip (TRANS (
        "Make kits of your own from a SoundFont 2 file (.sf2) or an SFZ kit (an .sfz beside its samples): they play their samples"));
    kitLibraryBtn_.setButtonText (TRANS ("Kit Library") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
    kitLibraryBtn_.setTooltip (TRANS ("Free drum kits to download from the DrumPersona catalogue"));
    padsModeBtn_.setButtonText (TRANS ("Pads"));
    padsModeBtn_.setTooltip (TRANS ("Show the pads: click one to hear it"));
    mixerModeBtn_.setButtonText (TRANS ("Mixer"));
    mixerModeBtn_.setTooltip (TRANS ("Show the mixer: for each pad, internal sound or MIDI, level and pan"));
    internalSoundToggle_.setButtonText (TRANS ("Internal sound"));
    internalSoundToggle_.setTooltip (TRANS ("Turn the whole internal sound on or off. The MIDI is sent either way."));
    showPercToggle_.setButtonText (TRANS ("Show percussion"));
    showPercToggle_.setTooltip (
        TRANS ("Add the percussion slots' pads (hand drums 1-4, percussions 1-8) after the drum pads. "
               "They play whether shown or not."));
    midiOnlyLabel_.setText (TRANS ("MIDI only kit: no internal sound"), juce::dontSendNotification);
    mixer_.applyTexts();
    rhythmBtn_.setButtonText (TRANS ("Rhythm visualizer"));
    rhythmBtn_.setTooltip (TRANS ("The hits of the bar as polygons, one per pad, in a window of their own"));
    if (rhythmWin_ != nullptr) rhythmWin_->setName (TRANS ("Rhythm visualizer"));
    if (soundWin_ != nullptr) soundWin_->panel().applyTexts();
    prefsBtn_.setButtonText (TRANS ("Prefs..."));
    prefsBtn_.setTooltip (TRANS ("Language, theme and note names, kept for all projects or for this one"));
}

void DrumPersonaEditor::buildKitControls()
{
    applyKitTexts();
    editKitToggle_.getProperties().set ("dpSwitch", true); // a mode that changes the screen: an on/off switch
    editKitToggle_.setComponentID ("kit.edit");
    editKitToggle_.onClick = [this] {
        const bool on = editKitToggle_.getToggleState();
        if (on && mixerMode_) setMixerMode (false); // editing the kit happens on the pads: go there
        setKitEditMode (on);
    };
    canvas_.addAndMakeVisible (editKitToggle_);

    showPercToggle_.getProperties().set ("dpSwitch", true);
    showPercToggle_.setComponentID ("pads.showPercussion");
    showPercToggle_.setToggleState (processor_.showPercussion_, juce::dontSendNotification);
    showPercToggle_.onClick = [this] {
        setShowPercussion (showPercToggle_.getToggleState());
    };
    canvas_.addAndMakeVisible (showPercToggle_);
    mixer_.setShownCards (shownPads());

    kitSaveAsBtn_.onClick = [this] {
        askKitName ([this] (const juce::String& name) {
            const auto result = processor_.saveKitAsNew (name);
            if (result == DrumPersonaProcessor::KitSaveResult::Ok)
            {
                refreshKitView();
                return;
            }
            const auto message = result == DrumPersonaProcessor::KitSaveResult::NoName
                ? TRANS ("A kit needs a name.")
                : TRANS ("The kit could not be saved.");
            dp::theme::showAlert (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle (TRANS ("Kit"))
                                      .withMessage (message)
                                      .withButton (TRANS ("OK"))
                                      .withAssociatedComponent (this),
                                  nullptr);
        });
    };
    kitSaveBtn_.onClick = [this] {
        if (processor_.saveKit() == DrumPersonaProcessor::KitSaveResult::Ok) refreshKitView();
    };
    kitRevertBtn_.onClick = [this] {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        dp::theme::showAlert (juce::MessageBoxOptions()
                                  .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                  .withTitle (TRANS ("Revert to kit"))
                                  .withMessage (TRANS ("Drop the changes made to this kit?"))
                                  .withButton (TRANS ("Drop changes"))
                                  .withButton (TRANS ("Cancel"))
                                  .withAssociatedComponent (this),
                              [self] (int r) {
                                  if (self == nullptr || r != 1) return;
                                  self->processor_.revertKit();
                                  self->refreshKitView();
                              });
    };
    kitDeleteBtn_.onClick = [this] {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        dp::theme::showAlert (juce::MessageBoxOptions()
                                  .withIconType (juce::MessageBoxIconType::WarningIcon)
                                  .withTitle (TRANS ("Delete this kit"))
                                  .withMessage (TRANS ("Move this kit to the trash?"))
                                  .withButton (TRANS ("Delete"))
                                  .withButton (TRANS ("Cancel"))
                                  .withAssociatedComponent (this),
                              [self] (int r) {
                                  if (self == nullptr || r != 1) return;
                                  self->processor_.deleteUserKit (self->processor_.edited().loadedKit);
                                  self->refreshKitView();
                              });
    };
    kitListBtn_.onClick = [this] {
        openKitList();
    };
    kitChokeBtn_.setComponentID ("kit.chokeGroups");
    kitChokeBtn_.onClick = [this] {
        openChokeGroups (std::nullopt);
    };
    kitImportBtn_.setComponentID ("kit.importSf2");
    openSoundFontChooser = [this] {
        kitChooser_ = std::make_unique<juce::FileChooser> (TRANS ("Import a SoundFont or an SFZ kit"), juce::File(),
                                                           "*.sf2;*.sfz");
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        kitChooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [self] (const juce::FileChooser& c) {
                                      if (self != nullptr && c.getResult() != juce::File())
                                          self->importSoundFontFile (c.getResult());
                                  });
    };
    kitImportBtn_.onClick = [this] {
        if (openSoundFontChooser) openSoundFontChooser();
    };
    kitLibraryBtn_.setComponentID ("kit.library");
    kitLibraryBtn_.onClick = [this] {
        openKitLibrary();
    };
    makeHttpClient = [] {
        return std::make_shared<dp::JuceHttpClient>();
    };

    buildMixerControls();
    kitWarnLabel_.setFont (dp::theme::font (11.0f));
    kitWarnLabel_.setColour (juce::Label::textColourId, juce::Colour (0xfffcd34d));
    kitWarnLabel_.setMinimumHorizontalScale (0.8f);

    rhythmBtn_.setComponentID ("pads.rhythm");
    rhythmBtn_.onClick = [this] {
        openRhythm();
    };
    canvas_.addAndMakeVisible (rhythmBtn_);

    prefsBtn_.onClick = [this] {
        openPrefs();
    };
    canvas_.addAndMakeVisible (prefsBtn_);
    aboutBtn_.setButtonText ("?");
    aboutBtn_.setTooltip (TRANS ("About DrumPersona, and its manual"));
    aboutBtn_.setTitle (TRANS ("About DrumPersona")); // what a screen reader says for "?"
    aboutBtn_.setComponentID ("about.open");
    aboutBtn_.onClick = [this] {
        openAbout();
    };
    canvas_.addAndMakeVisible (aboutBtn_);

    for (auto* b : { &kitSaveAsBtn_, &kitSaveBtn_, &kitRevertBtn_, &kitDeleteBtn_, &kitListBtn_, &kitChokeBtn_,
                     &kitImportBtn_, &kitLibraryBtn_ })
        canvas_.addChildComponent (b);
    canvas_.addChildComponent (kitWarnLabel_);
    refreshKitView();
}

void DrumPersonaEditor::buildMixerControls()
{
    for (auto* b : { &padsModeBtn_, &mixerModeBtn_ })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (7001);
        canvas_.addAndMakeVisible (b);
    }
    padsModeBtn_.setComponentID ("mode.pads");
    mixerModeBtn_.setComponentID ("mode.mixer");
    padsModeBtn_.setToggleState (true, juce::dontSendNotification);
    padsModeBtn_.onClick = [this] {
        if (padsModeBtn_.getToggleState()) setMixerMode (false); // not the one the radio group turns off
    };
    mixerModeBtn_.onClick = [this] {
        if (mixerModeBtn_.getToggleState()) setMixerMode (true); // not the one the radio group turns off
    };

    internalSoundToggle_.getProperties().set ("dpSwitch", true);
    internalSoundToggle_.setToggleState (processor_.internalSound(), juce::dontSendNotification);
    internalSoundToggle_.onClick = [this] {
        processor_.setInternalSound (internalSoundToggle_.getToggleState());
    };
    internalSoundToggle_.setComponentID ("mixer.internalSound");
    midiOnlyLabel_.setComponentID ("mixer.midiOnly");
    midiOnlyLabel_.setFont (dp::theme::font (12.0f));
    midiOnlyLabel_.setJustificationType (juce::Justification::centredRight);
    canvas_.addChildComponent (internalSoundToggle_);
    canvas_.addChildComponent (midiOnlyLabel_);
    canvas_.addChildComponent (mixer_);
    mixer_.onOpenSound = [this] (dp::Piece p) {
        openSound (p);
    };

    // Reset every pad at once, the two levels of each pad's own Sound menu.
    mixerResetBtn_.setButtonText (TRANS ("Reset all") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
    mixerResetBtn_.setTooltip (TRANS ("Put every pad of the kit back as it starts"));
    mixerResetBtn_.setComponentID ("mixer.resetAll");
    mixerResetBtn_.onClick = [this] {
        juce::PopupMenu m;
        m.addItem (kResetAllSettings, TRANS ("Reset all pad settings") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        m.addItem (kResetAllSettingsAndSounds,
                   TRANS ("Reset all pad settings and sounds") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        dp::theme::showMenu (m, mixerResetBtn_, juce::PopupMenu::Options().withTargetComponent (&mixerResetBtn_),
                             [self] (int item) {
                                 if (self != nullptr) self->resetAllPadsPicked (item);
                             });
    };
    confirmResetAllPads = [this] (bool sounds, const std::function<void (bool)>& answer) {
        const auto what = sounds
            ? TRANS ("Every pad of the kit goes back to its settings and its sound as the kit gives them.")
            : TRANS ("Every pad of the kit goes back to its settings as it starts; the sounds stay.");
        dp::theme::showAlert (
            juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::WarningIcon)
                .withTitle (TRANS ("Reset all pads"))
                .withMessage (what + "\n\n" + TRANS ("To reset one pad only, use the Sound menu of its card."))
                .withButton (TRANS ("Reset"))
                .withButton (TRANS ("Cancel"))
                .withAssociatedComponent (this),
            [answer] (int r) { answer (r == 1); });
    };
    canvas_.addChildComponent (mixerResetBtn_);
    mixerOutputsBtn_.setButtonText (TRANS ("Outputs") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
    mixerOutputsBtn_.setTooltip (
        TRANS ("Where the pads play among the plug-in's 16 outputs, and each output's effects"));
    mixerOutputsBtn_.setComponentID ("mixer.outputs");
    mixerOutputsBtn_.onClick = [this] {
        openOutputs();
    };
    canvas_.addChildComponent (mixerOutputsBtn_);
}

void DrumPersonaEditor::resetAllPadsPicked (int item)
{
    if (item != kResetAllSettings && item != kResetAllSettingsAndSounds) return;
    const bool sounds = item == kResetAllSettingsAndSounds;
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    confirmResetAllPads (sounds, [self, sounds] (bool yes) {
        if (self == nullptr || ! yes) return;
        self->processor_.resetAllPads (sounds);
        self->refreshKitView();
        self->mixer_.load();
    });
}

void DrumPersonaEditor::setMixerMode (bool on)
{
    if (on) setKitEditMode (false); // editing pads and mixing them are two screens
    mixerMode_ = on;
    processor_.mixerView_ = on; // the project keeps the view
    padsModeBtn_.setToggleState (! on, juce::dontSendNotification);
    mixerModeBtn_.setToggleState (on, juce::dontSendNotification);
    editKitToggle_.setToggleState (false, juce::dontSendNotification); // the mixer is not the pads in edit
    internalSoundToggle_.setToggleState (processor_.internalSound(), juce::dontSendNotification);
    mixer_.setVisible (on && padsFold_.isOpen());
    if (on)
    {
        mixer_.load();
        mixer_.setSongPads (processor_.songPads());
        songPadsTicks_ = 0;
    }
    refreshKitControls();
    layoutContent (canvas_.getWidth());
    canvas_.repaint();
}

int DrumPersonaEditor::padsTitleWidth()
{
    const auto titleFont = dp::theme::font (kSectionTitlePx, juce::Font::bold);
    int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (titleFont, padsTitle())) + 16;
    if (processor_.kitModified())
        w += juce::roundToInt (juce::GlyphArrangement::getStringWidth (dp::theme::font (11.0f), TRANS ("modified")))
            + 26;
    return w;
}

int DrumPersonaEditor::layoutPadsBars (juce::Rectangle<int> area, bool apply)
{
    // A group keeps its controls side by side (Pads|Mixer, Drums|Perc); widths fixed by their text.
    struct Item
    {
        juce::Component* c;
        int w;
    };
    using Group = std::vector<Item>;
    const bool padsOpen = padsFold_.isOpen();
    const bool two = processor_.hasLayer (DrumPersonaProcessor::LayerId::Percussion) && padsOpen;
    const auto width = [] (const Group& g) {
        int w = 0;
        for (const auto& i : g) w += i.w;
        return w;
    };
    // The title bar, right to left: Edit kit, Pads|Mixer, Show percussion, Drums|Perc.
    std::vector<Group> right = { { { &editKitToggle_, fitWidth (editKitToggle_) + 40 } },
                                 { { &padsModeBtn_, 78 }, { &mixerModeBtn_, 78 } },
                                 { { &showPercToggle_, fitWidth (showPercToggle_) + 30 } } };
    if (two) right.push_back ({ { &padsDrumsBtn_, 66 }, { &padsPercBtn_, 60 } });
    auto top = area.withHeight (kSectionTitleH);
    top.removeFromRight (32); // the fold's chevron
    const int leftEnd = top.getX() + padsTitleWidth() + fitWidth (rhythmBtn_) + 10; // the title and Rhythm
    std::vector<Group> bar;
    bool full = false;
    for (const auto& g : right)
    {
        full = full || (padsOpen && top.getRight() - width (g) < leftEnd);
        if (full)
        {
            bar.insert (bar.begin(), g); // the bar reads left to right as the title bar would
            continue;
        }
        auto slot = top.removeFromRight (width (g));
        if (apply)
            for (const auto& i : g) i.c->setBounds (slot.removeFromLeft (i.w).reduced (0, 1));
        top.removeFromRight (10);
    }
    // The mixer's controls follow on the bar.
    if (mixerMode_ && padsOpen)
    {
        if (kitView_.hasSound())
            bar.push_back ({ { &internalSoundToggle_, fitWidth (internalSoundToggle_) + 40 } });
        else
            bar.push_back ({ { &midiOnlyLabel_, 280 } });
        bar.push_back ({ { &mixerOutputsBtn_, fitWidth (mixerOutputsBtn_) } });
        bar.push_back ({ { &mixerResetBtn_, fitWidth (mixerResetBtn_) } });
    }
    if (bar.empty()) return 0;
    // Left to right, a new row when a group does not fit.
    int rows = 1, x = area.getX();
    const int y0 = area.getY() + kSectionTitleH;
    for (const auto& g : bar)
    {
        const int w = width (g);
        if (x > area.getX() && x + w > area.getRight())
        {
            ++rows;
            x = area.getX();
        }
        if (apply)
        {
            auto slot = juce::Rectangle<int> (x, y0 + (rows - 1) * kMixerBarH, w, kMixerBarH).reduced (0, 3);
            for (const auto& i : g) i.c->setBounds (slot.removeFromLeft (i.w));
        }
        x += w + 10;
    }
    return rows;
}

void DrumPersonaEditor::layoutKitControls()
{
    auto hdr = padArea_;
    auto top = hdr.removeFromTop (kSectionTitleH);
    hdr.removeFromTop (padsBarRows_ * kMixerBarH); // the pads' bar (layoutPadsBars)
    const bool hasSound = kitView_.hasSound();
    const bool padsOpen = padsFold_.isOpen(); // folded: the pads' controls hide with them
    const bool two = processor_.hasLayer (DrumPersonaProcessor::LayerId::Percussion) && padsOpen;
    padsDrumsBtn_.setVisible (two);
    padsPercBtn_.setVisible (two);
    internalSoundToggle_.setVisible (padsOpen && mixerMode_ && hasSound);
    midiOnlyLabel_.setVisible (padsOpen && mixerMode_ && ! hasSound);
    mixerResetBtn_.setVisible (padsOpen && mixerMode_);
    mixerOutputsBtn_.setVisible (padsOpen && mixerMode_);
    layoutPadsBars (padArea_, true);
    mixer_.setBounds (padGridArea());
    // Right of the title, and of its "modified" pill when that shows.
    const int x = top.getX() + padsTitleWidth();
    rhythmBtn_.setBounds (top.withLeft (x).withWidth (fitWidth (rhythmBtn_)).reduced (0, 1));
    if (! padsOpen)
    {
        // Folded, the Rhythm visualizer is all the card offers: in the same middle as the other summaries.
        const auto bar = padArea_.withHeight (kSectionTitleH);
        const auto room = summaryZone (bar, x - bar.getX() - 8);
        const int w = juce::jmin (fitWidth (rhythmBtn_), room.getWidth());
        rhythmBtn_.setBounds (room.withSizeKeepingCentre (w, room.getHeight()).reduced (0, 1));
    }
    if (! kitEditMode_) return;
    auto bar = hdr.removeFromTop (kKitToolbarH).withTrimmedTop (4).withTrimmedBottom (4);
    for (auto* b : { &kitSaveAsBtn_, &kitSaveBtn_, &kitRevertBtn_, &kitDeleteBtn_, &kitListBtn_, &kitChokeBtn_,
                     &kitImportBtn_, &kitLibraryBtn_ })
    {
        b->setBounds (bar.removeFromLeft (fitWidth (*b)));
        bar.removeFromLeft (6);
    }
    kitWarnLabel_.setBounds (bar);
}

void DrumPersonaEditor::setShowPercussion (bool on)
{
    processor_.showPercussion_ = on; // the project keeps the view; the slots play either way
    showPercToggle_.setToggleState (on, juce::dontSendNotification);
    mixer_.setShownCards (shownPads());
    layoutContent (canvas_.getWidth()); // the pad band grows or shrinks by the slots' rows
    canvas_.repaint();
}

void DrumPersonaEditor::setKitEditMode (bool on)
{
    if (on && processor_.playing_.load (std::memory_order_relaxed)) on = false; // not while the host plays
    kitEditMode_ = on;
    editKitToggle_.setToggleState (on, juce::dontSendNotification);
    for (auto* b : { &kitSaveAsBtn_, &kitSaveBtn_, &kitRevertBtn_, &kitDeleteBtn_, &kitListBtn_, &kitChokeBtn_,
                     &kitImportBtn_, &kitLibraryBtn_ })
        b->setVisible (on && padsFold_.isOpen());
    if (! on) kitWarnLabel_.setText ({}, juce::dontSendNotification);
    if (! on) kitWarnLabel_.setTooltip ({});
    kitWarnLabel_.setVisible (on && padsFold_.isOpen());
    refreshKitControls();
    layoutContent (canvas_.getWidth());
    canvas_.repaint();
}

void DrumPersonaEditor::refreshKitControls()
{
    const bool modified = processor_.kitModified();
    const bool user = processor_.loadedKitIsUser();
    kitSaveBtn_.setEnabled (user && modified);
    kitRevertBtn_.setEnabled (modified);
    kitDeleteBtn_.setEnabled (user);
    layoutKitControls(); // the "modified" pill moves the visualizer button
}

void DrumPersonaEditor::rebuildKitPicker()
{
    kitBox_.clear (juce::dontSendNotification);
    // The kit the drummer suggests carries a star, so a user sees which kit suits the drummer.
    starredKitFor_ = processor_.drums().loadedPersona;
    const auto suggested = DrumPersonaProcessor::suggestedKitOf (starredKitFor_);
    // First, the kits that suit the drummer: those installed, then those to install from the
    // catalogue (each opens the Kit Library with it checked); else the kit its file names.
    auto groups = DrumPersonaProcessor::kitGroups();
    juce::StringArray forDrummer;
    kitsToInstall_.clear();
    juce::StringArray toInstallNames;
    for (const auto& s : DrumPersonaProcessor::kitSuggestionsFor (starredKitFor_))
        if (s.installed)
            forDrummer.add (s.id);
        else
        {
            kitsToInstall_.add (s.id);
            toInstallNames.add (s.name);
        }
    const bool fallback = forDrummer.isEmpty() && suggested.isNotEmpty(); // the kit its file names, last
    if (fallback && kitsToInstall_.isEmpty()) forDrummer.add (suggested);
    const auto forTitle = TRANS ("Suggested kits"); // the drummer's: its starred kits, then the catalogue's
    if (starredKitFor_.isNotEmpty() && (! forDrummer.isEmpty() || ! kitsToInstall_.isEmpty()))
        groups.insert (groups.begin(), { forTitle, forDrummer });
    fillGroupedPicker (
        kitBox_, kitIds_, groups, processor_.drums().loadedKit,
        [suggested] (const juce::String& id) {
            const auto label = DrumPersonaProcessor::kitLabel (id);
            return id == suggested ? label + juce::String::fromUTF8 (" \xE2\x98\x85") : label;
        },
        [this, forTitle, toInstallNames, fallback, suggested] (const juce::String& section, juce::PopupMenu& sub) {
            if (section != forTitle) return;
            for (int i = 0; i < toInstallNames.size(); ++i)
                sub.addItem (kKitSuggestItem + i,
                             toInstallNames[i] + juce::String::fromUTF8 (" \xE2\x80\x94 ") + TRANS ("not installed")
                                 + juce::String::fromUTF8 ("\xE2\x80\xA6"));
            // None installed suits it: the kit its file names comes after those to install.
            if (fallback && ! toInstallNames.isEmpty() && kitIds_.contains (suggested))
                sub.addItem (kitIds_.indexOf (suggested) + 1,
                             DrumPersonaProcessor::kitLabel (suggested) + juce::String::fromUTF8 (" \xE2\x98\x85"));
        });
    // Where a user looking for more kits looks first: last, apart. The catalogue, then a file
    // of their own.
    kitBox_.getRootMenu()->addSeparator();
    kitBox_.getRootMenu()->addItem (
        kKitLibraryItem, TRANS ("Install ready-to-go kits from GitHub") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
    kitBox_.getRootMenu()->addItem (
        kKitImportItem, TRANS ("Import .sf2 or .sfz from your disk") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
}

void DrumPersonaEditor::importSoundFontFile (const juce::File& file)
{
    const bool sfz = file.hasFileExtension ("sfz");
    const auto result = sfz ? processor_.importSfz (file) : processor_.importSoundFont (file);
    if (result.kitIds.isEmpty())
    {
        kitWarnLabel_.setText (TRANS (result.error), juce::dontSendNotification);
        return;
    }
    processor_.setKit (result.kitIds[0]); // the first kit of the file, at once
    refreshKitView();
    // Where the kit list files them: what they hold, as dp::groupKits does (the first kit tells).
    const auto group =
        TRANS (processor_.effectiveKit().kind == dp::KitKind::PercussionOnly ? dp::kPercussionSamplesKitGroup
                                                                             : dp::kDrumSamplesKitGroup);
    auto text = result.kitIds.size() == 1
        ? dp::plug::fillIn (TRANS ("%1 made from %2, under %3 in the kit list."),
                            { result.kitNames[0], file.getFileName(), group })
        : dp::plug::fillIn (TRANS ("%1 kits made from %2, under %3 in the kit list: %4"),
                            { juce::String (result.kitIds.size()), file.getFileName(), group,
                              result.kitNames.joinIntoString (", ") });
    // What the file asks that is not played: said, as its tooltip holds the whole list.
    if (! result.warnings.isEmpty())
        text += " "
            + dp::plug::fillIn (TRANS ("%1 things in the file are not played (hover for the list)."),
                                { juce::String (result.warnings.size()) });
    kitWarnLabel_.setText (text, juce::dontSendNotification);
    kitWarnLabel_.setTooltip (result.warnings.joinIntoString ("\n"));
}

void DrumPersonaEditor::refreshKitView()
{
    kitView_ = processor_.effectiveKit();
    kitViewRevision_ = processor_.kitRevision();
    kitBox_.setTooltip (kitTooltip (processor_.baseKit()));
    mixer_.setKit (kitView_, [this] (dp::Piece p) { return padLabelOf (p); });
    rebuildKitPicker();
    refreshKitControls();
    padsTitleKit_ = {}; // the title names the loaded kit
    canvas_.repaint (padArea_);
}

void DrumPersonaEditor::kitEdited (const std::vector<dp::Piece>& reset)
{
    refreshKitView();
    if (reset.empty())
        kitWarnLabel_.setText ({}, juce::dontSendNotification);
    else
    {
        juce::StringArray names;
        for (auto p : reset) names.add (pieceName (p));
        kitWarnLabel_.setText (TRANS ("Back to automatic:") + " " + names.joinIntoString (", "),
                               juce::dontSendNotification);
    }
}

void DrumPersonaEditor::chooseKit (int selectedId)
{
    activateLayer (DrumPersonaProcessor::LayerId::Drums); // the drums' kit picker: their kit
    const bool toInstall = selectedId >= kKitSuggestItem && selectedId < kKitSuggestItem + kitsToInstall_.size();
    if (selectedId == kKitImportItem || selectedId == kKitLibraryItem || toInstall)
    {
        // Not a kit: the picker goes back to the loaded kit, and the import (or the library) opens.
        kitBox_.setSelectedId (kitIds_.indexOf (processor_.drums().loadedKit) + 1, juce::dontSendNotification);
        if (toInstall)
            openKitLibrary (kitsToInstall_[selectedId - kKitSuggestItem]); // that kit checked, ready to install
        else if (selectedId == kKitLibraryItem)
            openKitLibrary();
        else if (openSoundFontChooser)
            openSoundFontChooser();
        return;
    }
    const int i = selectedId - 1;
    if (i < 0 || i >= kitIds_.size()) return;
    const auto newId = kitIds_[i];
    if (newId == processor_.drums().loadedKit) return;
    if (! processor_.kitModified())
    {
        processor_.setKit (newId);
        refreshKitView();
        return;
    }
    // The kit has changes that would be lost: the picker goes back to the current
    // kit and nothing changes until the user has answered.
    kitBox_.setSelectedId (kitIds_.indexOf (processor_.drums().loadedKit) + 1, juce::dontSendNotification);
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    dp::theme::showAlert (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle (TRANS ("Change kit?"))
            .withMessage (TRANS ("This kit has changes that are not saved. Changing the kit drops them."))
            .withButton (TRANS ("Save as new kit..."))
            .withButton (TRANS ("Drop changes"))
            .withButton (TRANS ("Cancel"))
            .withAssociatedComponent (this),
        [self, newId] (int r) {
            if (self == nullptr) return;
            if (r == 2) // drop the changes, switch
            {
                self->processor_.setKit (newId);
                self->refreshKitView();
            }
            else if (r == 1) // keep them as a kit first, then switch
            {
                self->askKitName ([self, newId] (const juce::String& name) {
                    if (self == nullptr) return;
                    if (self->processor_.saveKitAsNew (name) == DrumPersonaProcessor::KitSaveResult::Ok)
                    {
                        self->processor_.setKit (newId);
                        self->refreshKitView();
                    }
                });
            }
        });
}

void DrumPersonaEditor::askKitName (const std::function<void (const juce::String&)>& onName)
{
    auto* w = new dp::theme::ThemedAlertWindow (TRANS ("Save as new kit"), TRANS ("Name of the new kit:"),
                                                juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", juce::String (processor_.baseKit().displayName) + " " + TRANS ("(edited)"), {});
    w->addButton (TRANS ("Save"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([self, w, onName] (int r) {
                            if (r == 1 && self != nullptr) onName (w->getTextEditorContents ("name"));
                        }),
                        true);
}

void DrumPersonaEditor::showPadMenu (dp::Piece piece, juce::Rectangle<int> screenArea)
{
    if (processor_.playing_.load (std::memory_order_relaxed)) return; // the kit can not change while playing
    enum : int
    {
        kAdd = 1,
        kRemove,
        kMute,
        kNote,
        kChokeNew,
        kChokeDialog,
        kChokeBase = 50, // + the group's index (fewer than dp::kMaxKitChokeGroups)
        kRedirectBase = 100
    };
    static_assert (kChokeBase + (int) dp::kMaxKitChokeGroups <= kRedirectBase, "the choke items fit");
    const auto state = dp::padState (kitView_, piece);
    const auto active = dp::kitActivePieces (kitView_);

    juce::PopupMenu menu, redirect;
    menu.addItem (kAdd, TRANS ("Add to kit"), state != dp::PadState::Active);
    menu.addItem (kRemove, TRANS ("Remove from kit"), state != dp::PadState::Auto);
    menu.addItem (kMute, TRANS ("Mute"), state != dp::PadState::Muted);

    // Redirect targets: the pads that play, the same family first (a 2nd kick
    // to the kick, a tom to another tom), then the rest.
    const auto target = dp::padRedirectTarget (kitView_, piece);
    const auto family = dp::familyOf (piece);
    const auto inFamily = [&] (dp::Piece p) {
        return std::find (family.begin(), family.end(), p) != family.end();
    };
    bool any = false, hasFamily = false;
    for (auto p : family)
        if (p != piece && active.count (p)) hasFamily = true;
    if (hasFamily)
    {
        redirect.addSectionHeader (TRANS ("Same family"));
        for (auto p : family)
            if (p != piece && active.count (p))
            {
                redirect.addItem (kRedirectBase + (int) p, padLabelOf (p), true, target == p);
                any = true;
            }
        redirect.addSeparator();
    }
    redirect.addSectionHeader (TRANS ("Other pads"));
    for (int i = 0; i < dp::kNumPieces; ++i)
    {
        const auto p = (dp::Piece) i;
        if (p == piece || ! active.count (p) || inFamily (p)) continue;
        redirect.addItem (kRedirectBase + i, padLabelOf (p), true, target == p);
        any = true;
    }
    menu.addSubMenu (TRANS ("Redirect to..."), redirect, any);
    menu.addItem (kNote, TRANS ("Change note..."), state == dp::PadState::Active);

    // The choke groups: each one ticked when this pad is in it (picking one puts it in or takes it out).
    juce::PopupMenu choke;
    const auto& groups = kitView_.chokeGroups;
    const auto mine = dp::chokeGroupsOf (kitView_, piece);
    for (std::size_t g = 0; g < groups.size(); ++g)
    {
        juce::StringArray names;
        for (const auto p : groups[g].pieces) names.add (padLabelOf (p));
        choke.addItem (kChokeBase + (int) g,
                       dp::plug::fillIn (TRANS ("Group %1"), { juce::String ((int) g + 1) }) + ": "
                           + names.joinIntoString (", "),
                       true, std::find (mine.begin(), mine.end(), g) != mine.end());
    }
    if (! groups.empty()) choke.addSeparator();
    choke.addItem (kChokeNew, TRANS ("New group with this pad"), groups.size() < dp::kMaxKitChokeGroups);
    choke.addItem (kChokeDialog, TRANS ("Choke groups") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
    menu.addSubMenu (TRANS ("Choke group"), choke, state == dp::PadState::Active);

    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    dp::theme::showMenu (
        menu, *this, juce::PopupMenu::Options().withTargetScreenArea (screenArea), [self, piece, mine] (int r) {
            if (self == nullptr || r == 0) return;
            if (r == kNote)
            {
                self->openNoteDialog (piece);
                return;
            }
            if (r == kChokeNew || r == kChokeDialog)
            {
                self->openChokeGroups (r == kChokeNew ? std::optional<dp::Piece> (piece) : std::nullopt);
                return;
            }
            if (r >= kChokeBase && r < kRedirectBase)
            {
                const auto g = (std::size_t) (r - kChokeBase);
                const bool in = std::find (mine.begin(), mine.end(), g) != mine.end();
                if (self->processor_.editKit ([&] (dp::KitDef& k) { dp::setChokeMember (k, g, piece, ! in); }))
                    self->kitEdited ({});
                return;
            }
            std::vector<dp::Piece> reset;
            bool ok = true;
            const bool done = self->processor_.editKit ([&] (dp::KitDef& k) {
                if (r == kAdd)
                    dp::activatePad (k, piece);
                else if (r == kRemove)
                    reset = dp::removePad (k, piece);
                else if (r == kMute)
                    reset = dp::mutePad (k, piece);
                else if (r >= kRedirectBase)
                    ok = dp::redirectPad (k, piece, (dp::Piece) (r - kRedirectBase), reset);
            });
            if (done && ok) self->kitEdited (reset);
        });
}

void DrumPersonaEditor::openNoteDialog (dp::Piece piece)
{
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    auto panel = std::make_unique<dp::ui::NotePickerPanel> (processor_, piece, [self] {
        if (self != nullptr) self->kitEdited ({});
    });
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new dp::theme::ThemedDialogContent (std::move (panel), processor_.currentTheme()));
    o.dialogTitle = TRANS ("Change the note");
    o.dialogBackgroundColour = dp::theme::toColour (processor_.currentTheme().panelBgRgba());
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    dialogs_.add (o.launchAsync());
}

void DrumPersonaEditor::openChokeGroups (std::optional<dp::Piece> startWith)
{
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    auto panel = std::make_unique<dp::ui::ChokeGroupsPanel> (
        processor_, [self] (dp::Piece p) { return self != nullptr ? self->padLabelOf (p) : juce::String(); },
        [self] {
            if (self != nullptr) self->kitEdited ({});
        });
    if (startWith) panel->addGroupWith (*startWith);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new dp::theme::ThemedDialogContent (std::move (panel), processor_.currentTheme()));
    o.dialogTitle = TRANS ("Choke groups");
    o.dialogBackgroundColour = dp::theme::toColour (processor_.currentTheme().panelBgRgba());
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    dialogs_.add (o.launchAsync());
}

void DrumPersonaEditor::openRhythm()
{
    if (rhythmWin_ == nullptr)
    {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        rhythmWin_ = std::make_unique<dp::ui::RhythmWindow> (
            processor_, [self] (dp::Piece p) { return self != nullptr ? self->padLabelOf (p) : juce::String(); });
    }
    rhythmWin_->setVisible (true);
    rhythmWin_->toFront (true);
}

juce::String DrumPersonaEditor::layerPadLabel (dp::plug::LayerId id, dp::Piece p) const
{
    if (const auto kit = processor_.layer (id).kit_.load())
        if (const auto* pad = dp::findKitPiece (*kit, p); pad != nullptr && ! pad->label.empty())
            return juce::String (pad->label);
    return pieceName (p);
}

void DrumPersonaEditor::openBarLab()
{
    if (barLabWin_ == nullptr)
    {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        barLabWin_ =
            std::make_unique<dp::ui::BarLabWindow> (processor_, lnf_, [self] (dp::plug::LayerId id, dp::Piece p) {
                return self != nullptr ? self->layerPadLabel (id, p) : juce::String();
            });
    }
    barLabWin_->setVisible (true);
    barLabWin_->toFront (true);
}

void DrumPersonaEditor::openSound (dp::Piece piece)
{
    if (soundWin_ == nullptr)
    {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        soundWin_ = std::make_unique<dp::ui::SoundWindow> (
            processor_, lnf_, [self] (dp::Piece p) { return self != nullptr ? self->padLabelOf (p) : juce::String(); });
        soundWin_->panel().onListenChanged = [self] {
            if (self != nullptr) self->mixer_.load(); // the cards show the same Solo and Mute
        };
    }
    soundWin_->panel().setPad (piece);
    soundWin_->setVisible (true);
    soundWin_->toFront (true);
}

dp::ui::SoundEditorPanel* DrumPersonaEditor::soundPanel()
{ return soundWin_ != nullptr ? &soundWin_->panel() : nullptr; }

juce::String DrumPersonaEditor::kitTooltip (const dp::KitDef& kit)
{
    auto tip = TRANS ("The drum kit: which pieces exist and their General MIDI notes");
    tip << "\n" << TRANS ("A star marks the kit the drummer suggests.");
    const auto& o = kit.origin;
    if (! o.catalogId.empty())
        tip << "\n"
            << dp::plug::fillIn (
                   TRANS ("From the kit catalogue: by %1, licence %2, %3"),
                   { juce::String::fromUTF8 (o.author.c_str()), juce::String (o.licence), juce::String (o.source) });
    return tip;
}

void DrumPersonaEditor::openOutputs()
{
    if (outputsWin_ == nullptr)
    {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        outputsWin_ = std::make_unique<dp::ui::OutputsWindow> (
            processor_, getLookAndFeel(), [self] (DrumPersonaProcessor::LayerId layer, dp::Piece p) {
                if (self == nullptr) return juce::String();
                const auto kit = self->processor_.effectiveKit (self->processor_.layer (layer));
                if (const auto* pad = dp::findKitPiece (kit, p); pad != nullptr && ! pad->label.empty())
                    return juce::String (pad->label);
                return pieceName (p);
            });
        outputsWin_->panel().onChanged = [self] {
            if (self != nullptr) self->mixer_.load(); // the cards' Out and Room
        };
    }
    outputsWin_->panel().rebuild();
    outputsWin_->setVisible (true);
    outputsWin_->toFront (true);
}

void DrumPersonaEditor::openKitLibrary (const juce::String& check)
{
    if (kitLibWin_ == nullptr)
    {
        juce::Component::SafePointer<DrumPersonaEditor> self (this);
        kitLibWin_ =
            std::make_unique<dp::ui::KitLibraryWindow> (processor_, getLookAndFeel(), makeHttpClient(), [self] {
                if (self != nullptr) self->rebuildKitPicker(); // the new kits, under Drum or Percussion samples
            });
    }
    kitLibWin_->setVisible (true);
    kitLibWin_->toFront (true);
    if (check.isNotEmpty())
        if (auto* box = kitLibWin_->panel().toggleFor (check.toStdString()); box != nullptr && box->isEnabled())
        {
            box->setToggleState (true, juce::sendNotificationSync); // as a click does: Install is ready
            box->grabKeyboardFocus();
        }
}

void DrumPersonaEditor::openKitList()
{
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    auto panel = std::make_unique<dp::ui::KitListPanel> (processor_, [self] (dp::Piece p, juce::Rectangle<int> area) {
        if (self != nullptr) self->showPadMenu (p, area);
    });
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new dp::theme::ThemedDialogContent (std::move (panel), processor_.currentTheme()));
    o.dialogTitle = TRANS ("Kit pads");
    o.dialogBackgroundColour = dp::theme::toColour (processor_.currentTheme().panelBgRgba());
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    dialogs_.add (o.launchAsync());
}

void DrumPersonaEditor::openPrefs()
{
    juce::Component::SafePointer<DrumPersonaEditor> self (this);
    auto panel = std::make_unique<dp::ui::PrefsPanel> (processor_, [self] {
        if (self != nullptr) self->applyPrefsLook(); // the theme and language may have changed
    });
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new dp::theme::ThemedDialogContent (std::move (panel), processor_.currentTheme()));
    o.dialogTitle = TRANS ("Preferences");
    o.dialogBackgroundColour = dp::theme::toColour (processor_.currentTheme().panelBgRgba());
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    dialogs_.add (o.launchAsync());
}

void DrumPersonaEditor::openAbout()
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (
        new dp::theme::ThemedDialogContent (std::make_unique<dp::ui::AboutPanel>(), processor_.currentTheme()));
    o.dialogTitle = TRANS ("About DrumPersona");
    o.dialogBackgroundColour = dp::theme::toColour (processor_.currentTheme().panelBgRgba());
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    dialogs_.add (o.launchAsync());
}

void DrumPersonaEditor::paintPads (juce::Graphics& g)
{
    auto hdr = padArea_;
    const auto title = hdr.removeFromTop (kSectionTitleH);
    g.setColour (dp::theme::toColour (theme_.textRgba()));
    g.setFont (dp::theme::font (kSectionTitlePx, juce::Font::bold));
    g.drawText (padsTitle(), title, juce::Justification::centredLeft);

    // "modified": the kit in effect differs from the kit as loaded.
    if (processor_.kitModified())
    {
        const auto titleW = juce::roundToInt (
            juce::GlyphArrangement::getStringWidth (dp::theme::font (kSectionTitlePx, juce::Font::bold), padsTitle()));
        const auto text = TRANS ("modified");
        const int pw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (dp::theme::font (11.0f), text)) + 16;
        const juce::Rectangle<float> pill ((float) title.getX() + (float) titleW + 10.0f,
                                           (float) title.getCentreY() - 9.0f, (float) pw, 18.0f);
        g.setColour (dp::theme::toColour (theme_.accentRgba()));
        g.drawRoundedRectangle (pill, 9.0f, 1.0f);
        g.setFont (dp::theme::font (11.0f));
        g.drawText (text, pill, juce::Justification::centred);
    }

    if (mixerMode_ || ! padsFold_.isOpen()) return; // the mixer's cards are components of their own; folded, no grid

    const auto grid = padGridArea();
    const int cols = 6;
    const int rows = (shownPads() + cols - 1) / cols;
    const int gap = 4;
    const int cw = (grid.getWidth() - gap * (cols - 1)) / cols;
    const int ch = juce::jmin (64, (grid.getHeight() - gap * (rows - 1)) / rows);
    const auto activePieces = dp::kitActivePieces (kitView_);
    const auto textCol = dp::theme::toColour (theme_.textRgba());
    const auto dimCol = dp::theme::toColour (theme_.widgetActiveRgba());
    const auto accent = dp::theme::toColour (theme_.accentRgba());

    for (int i = 0; i < shownPads(); ++i)
    {
        const auto piece = (dp::Piece) i;
        const int cx = i % cols, cy = i / cols;
        const juce::Rectangle<int> cell (grid.getX() + cx * (cw + gap), grid.getY() + cy * (ch + gap), cw, ch);
        const auto cellF = cell.toFloat();
        const auto* pad = dp::findKitPiece (kitView_, piece);
        const auto state = dp::padState (kitView_, piece);

        juce::String text = padLabelOf (piece);
        if (pad != nullptr)
        {
            const auto padFill =
                dp::theme::toColour (theme_.padColorRgba())
                    .interpolatedWith (dp::theme::toColour (theme_.padColorOnRgba()), padFlash_[(std::size_t) i]);
            if (theme_.style == "Metal")
                dp::theme::paintBrushed (g, cellF, padFill, 4.0f, dp::theme::kBrushAngle,
                                         juce::Point<float> (0.0f, 0.0f));
            else
            {
                g.setColour (padFill);
                g.fillRoundedRectangle (cellF, 4.0f);
            }
            g.setColour (textCol);
            if (! pad->label.empty()) text += "\n" + pieceName (piece); // the label, then its own name
        }
        else
        {
            // Pale disabled placeholder with a border (pad not played).
            g.setColour (dp::theme::toColour (theme_.panelBgRgba()));
            g.fillRoundedRectangle (cellF, 4.0f);
            g.setColour (dimCol);
            g.drawRoundedRectangle (cellF.reduced (0.5f), 4.0f, 1.0f);
        }

        juce::String badge;
        if (kitEditMode_)
        {
            const float dash[] = { 4.0f, 3.0f };
            if (state == dp::PadState::Muted)
            {
                g.saveState();
                juce::Path clip;
                clip.addRoundedRectangle (cellF, 4.0f);
                g.reduceClipRegion (clip);
                g.setColour (dimCol.withAlpha (0.35f));
                // Hatching every 9 px, from one cell height left of the cell to its right edge.
                const float x0 = cellF.getX() - cellF.getHeight();
                const int lines = (int) std::ceil ((cellF.getRight() - x0) / 9.0f);
                for (int k = 0; k < lines; ++k)
                {
                    const float x = x0 + 9.0f * (float) k;
                    g.drawLine (x, cellF.getBottom(), x + cellF.getHeight(), cellF.getY(), 1.0f);
                }
                g.restoreState();
                badge = TRANS ("muted");
            }
            else if (state == dp::PadState::Redirect)
            {
                g.setColour (accent);
                g.drawDashedLine ({ cellF.getX(), cellF.getY(), cellF.getRight(), cellF.getY() }, dash, 2, 1.5f);
                g.drawDashedLine ({ cellF.getX(), cellF.getBottom(), cellF.getRight(), cellF.getBottom() }, dash, 2,
                                  1.5f);
                g.drawDashedLine ({ cellF.getX(), cellF.getY(), cellF.getX(), cellF.getBottom() }, dash, 2, 1.5f);
                g.drawDashedLine ({ cellF.getRight(), cellF.getY(), cellF.getRight(), cellF.getBottom() }, dash, 2,
                                  1.5f);
                badge =
                    juce::String::fromUTF8 ("\xE2\x86\x92 ") + padLabelOf (*dp::padRedirectTarget (kitView_, piece));
            }
            else if (state == dp::PadState::Auto && dp::findKitPiece (processor_.baseKit(), piece) != nullptr)
            {
                // Taken out of the kit by the user: say which pad stands in.
                if (const auto stand = dp::substitutePiece (piece, activePieces))
                    badge =
                        juce::String::fromUTF8 ("\xE2\x86\x92 ") + padLabelOf (*stand) + " (" + TRANS ("auto") + ")";
            }
            else if (pad != nullptr && pad->gmNote != dp::gmNote (piece))
                badge = processor_.noteNameOnly (pad->gmNote) + " (" + juce::String ((int) pad->gmNote) + ")";

            // The "..." that says a click opens the menu.
            g.setColour (pad != nullptr ? textCol.withAlpha (0.8f) : dimCol);
            for (int d = 0; d < 3; ++d)
                g.fillEllipse ((float) cell.getRight() - 6.0f - 5.0f * (float) (2 - d), (float) cell.getY() + 6.0f,
                               2.6f, 2.6f);
        }

        g.setColour (pad != nullptr ? textCol : dimCol);
        g.setFont (10.0f);
        auto textArea = cell.reduced (3);
        if (badge.isNotEmpty()) textArea.removeFromBottom (14);
        g.drawFittedText (text, textArea, juce::Justification::centred, 3);
        if (badge.isNotEmpty())
        {
            const auto b = cell.reduced (4).removeFromBottom (13).toFloat();
            g.setColour (dp::theme::toColour (theme_.windowBgRgba()));
            g.fillRoundedRectangle (b, 3.0f);
            g.setColour (state == dp::PadState::Redirect ? accent : textCol);
            g.setFont (9.0f);
            g.drawFittedText (badge, b.toNearestInt().reduced (2, 0), juce::Justification::centred, 1);
        }
    }
}
