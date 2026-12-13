// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The "?" dialog: who made DrumPersona, its licences, what it is built with, where the kits
// come from, and a link to the manual. Opened as Prefs is (a DialogWindow).

#include "KitPanels.h"
#include "Localisation.h"
#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace dp::ui
{

/** The manual, on the public repository (HEAD: its default branch, whatever it is named). */
inline constexpr const char* kManualUrl = "https://github.com/gaumondp/drumpersona/blob/HEAD/docs/MANUAL.md";
/** The kit catalogue. */
inline constexpr const char* kKitsRepoUrl = "https://github.com/gaumondp/drumpersona-kits";

class AboutPanel : public juce::Component
{
public:
    AboutPanel()
    {
#if DP_HAS_BUILD_STAMP_HEADER
        const juce::String stamp{ DP_BUILD_STAMP };
#else
        const juce::String stamp{ "build-unknown" };
#endif
        title_.setText (juce::String ("DrumPersona ") + JucePlugin_VersionString, juce::dontSendNotification);
        title_.setFont (dp::theme::font (18.0f, juce::Font::bold));
        addAndMakeVisible (title_);
        stamp_.setText (stamp, juce::dontSendNotification); // which binary this is, under its name
        stamp_.setFont (dp::theme::font (11.0f));
        addAndMakeVisible (stamp_);

        text_.setMultiLine (true);
        text_.setCaretVisible (false);
        text_.setScrollbarsShown (true);
        text_.setTitle (TRANS ("About DrumPersona"));
        // The authors first, the name in bold: TextEditor::setFont applies to the text added
        // next, so the line is written in three runs (juce_TextEditor.h, setFont).
        const auto developed = TRANS ("Developed by %1 and AI agents.");
        const auto at = developed.indexOf ("%1");
        const auto plain = dp::theme::font (13.0f), bold = dp::theme::font (13.0f, juce::Font::bold);
        text_.setFont (plain);
        text_.insertTextAtCaret (developed.substring (0, at));
        text_.setFont (bold);
        text_.insertTextAtCaret ("Patrick Gaumond");
        text_.setFont (plain);
        text_.insertTextAtCaret (
            developed.substring (at + 2) + "\n\n"
            + TRANS ("Licence: the source code is Apache-2.0 OR MIT. The plug-in, which contains JUCE, is "
                     "distributed under the AGPLv3. Free and open source, never sold.")
            + "\n\n" + TRANS ("Built with C++ and JUCE. SoundFont kits play through TinySoundFont (MIT).") + "\n\n"
            + TRANS ("The kits belong to their authors, each under its own licence."));
        text_.setReadOnly (true); // selectable, so it can be copied into a bug report
        text_.moveCaretToTop (false);
        addAndMakeVisible (text_);

        manual_.setButtonText (TRANS ("Manual (GitHub)"));
        manual_.setURL (juce::URL (kManualUrl));
        manual_.setComponentID ("about.manual");
        addAndMakeVisible (manual_);
        kits_.setButtonText (TRANS ("Kit catalogue (GitHub)"));
        kits_.setURL (juce::URL (kKitsRepoUrl));
        kits_.setComponentID ("about.kits");
        addAndMakeVisible (kits_);

        close_.setButtonText (TRANS ("Close"));
        close_.onClick = [this] {
            closeDialog (*this);
        };
        addAndMakeVisible (close_);
        setSize (460, 360);
    }

    /** @return the text shown (tests). */
    juce::String text() const { return text_.getText(); }
    /** @return the build stamp line (tests). */
    juce::String stampLine() const { return stamp_.getText(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        title_.setBounds (r.removeFromTop (28));
        stamp_.setBounds (r.removeFromTop (18));
        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (28);
        close_.setBounds (bottom.removeFromRight (90));
        r.removeFromBottom (8);
        kits_.setBounds (r.removeFromBottom (22));
        manual_.setBounds (r.removeFromBottom (22));
        r.removeFromBottom (8);
        text_.setBounds (r);
    }

private:
    juce::Label title_, stamp_;
    juce::TextEditor text_;
    juce::HyperlinkButton manual_, kits_;
    juce::TextButton close_;
};

} // namespace dp::ui
