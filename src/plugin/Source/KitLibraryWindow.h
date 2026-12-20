// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The "Kit Library" window: the catalogue's kits by section (drum kits, percussion,
// installed), a box on each one that can be installed, named with its name and size; Check for
// new kits / Install selected / Close; the licences to accept before any download, and what came
// of it (a sentence per failure, Report a problem). Opening it reads only what is on disk;
// the network is used on the two buttons only.

#include "KitLibrary.h"
#include "Localisation.h"
#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>
#include <set>

namespace dp::ui
{

class KitLibraryPanel : public juce::Component, private juce::Timer
{
public:
    /**
     * @param proc the processor (imports the files).
     * @param http the network.
     * @param onInstalled called after an install that made kits (the editor rebuilds its kit list).
     */
    KitLibraryPanel (DrumPersonaProcessor& proc, std::shared_ptr<HttpClient> http, std::function<void()> onInstalled)
        : library_ (std::move (http), proc), onInstalled_ (std::move (onInstalled))
    {
        intro_.setText (
            TRANS ("Free drum kits from the DrumPersona catalogue on GitHub. Nothing is downloaded until you "
                   "click Check for new kits or Install selected."),
            juce::dontSendNotification);
        intro_.setFont (dp::theme::font (12.0f));
        intro_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (intro_);

        view_.setViewedComponent (&rowsHolder_, false);
        view_.setScrollBarsShown (true, false);
        addAndMakeVisible (view_);

        addAndMakeVisible (progressBar_);
        progressBar_.setVisible (false);

        status_.setMultiLine (true);
        status_.setReadOnly (true); // selectable, so a message can be copied into an issue
        status_.setScrollbarsShown (true);
        status_.setCaretVisible (false);
        status_.setTitle (TRANS ("Status"));
        addAndMakeVisible (status_);

        const std::pair<juce::TextButton*, const char*> buttons[] = {
            { &checkBtn_, "kitlib.check" },
            { &installBtn_, "kitlib.install" },
            { &closeBtn_, "kitlib.close" },
            { &reportBtn_, "kitlib.report" },
        };
        for (auto [b, id] : buttons)
        {
            b->setComponentID (id);
            addAndMakeVisible (b);
        }
        checkBtn_.setButtonText (TRANS ("Check for new kits"));
        checkBtn_.setTooltip (
            TRANS ("Read the kit list on GitHub, to see the kits added since this version of DrumPersona"));
        installBtn_.setButtonText (TRANS ("Install selected"));
        closeBtn_.setButtonText (TRANS ("Close"));
        closeBtn_.setTooltip (TRANS ("Close the window; a download in progress stops"));
        reportBtn_.setButtonText (TRANS ("Report a problem"));
        reportBtn_.setTooltip (
            TRANS ("Open a new issue on GitHub, filled in with the kit and what went wrong (nothing personal)"));
        pageLink_.setButtonText (TRANS ("Catalogue page"));
        pageLink_.setURL (juce::URL ("https://github.com/gaumondp/drumpersona-kits"));
        pageLink_.setTooltip (TRANS ("Download a kit by hand, then use Import .sf2"));
        addAndMakeVisible (pageLink_);

        checkBtn_.onClick = [this] {
            library_.checkOnline ([this] { jobDone (false); });
            updateControls();
        };
        installBtn_.onClick = [this] {
            installChecked();
        };
        closeBtn_.onClick = [this] {
            library_.cancel();
            if (onClose) onClose();
        };
        reportBtn_.onClick = [this] {
            // shortcut: the first failure is reported; a menu per failure if several fail together often.
            for (const auto& o : library_.outcomes())
                if (! o.ok() && o.download.error != DownloadError::Cancelled)
                {
                    if (openUrl) openUrl (KitLibrary::reportUrl (o));
                    return;
                }
        };

        openUrl = [] (const juce::String& u) {
            juce::URL (u).launchInDefaultBrowser();
        };
        confirmLicences = [this] (const std::vector<dp::CatalogKit>& kits, const std::function<void (bool)>& answer) {
            askLicences (kits, answer);
        };
        confirmUninstall = [this] (int count, const std::function<void (bool)>& answer) {
            dp::theme::showAlert (
                juce::MessageBoxOptions()
                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                    .withTitle (TRANS ("Uninstall kits"))
                    .withMessage (dp::plug::fillIn (
                        TRANS ("Uninstall %1 kit(s)? Their kits, sounds and SoundFont files go to the "
                               "trash of your user folder. A project that uses one plays the "
                               "default kit instead."),
                        { juce::String (count) }))
                    .withButton (TRANS ("Uninstall"))
                    .withButton (TRANS ("Cancel"))
                    .withAssociatedComponent (this),
                [answer] (int r) { answer (r == 1); });
        };
        warnMixed = [this] (const juce::String& text) {
            dp::theme::showAlert (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle (TRANS ("Install or uninstall?"))
                                      .withMessage (text)
                                      .withButton (TRANS ("OK"))
                                      .withAssociatedComponent (this),
                                  [] (int) {});
        };
        rebuildRows();
        setSize (720, 520);
    }

    ~KitLibraryPanel() override { stopTimer(); }

    /** @return the logic (tests read it). */
    KitLibrary& library() { return library_; }
    /**
     * @param id a catalogue kit's id.
     * @return its box, or nullptr.
     */
    juce::ToggleButton* toggleFor (const std::string& id)
    {
        for (auto& r : rows_)
            if (r->kit.id == id) return &r->toggle;
        return nullptr;
    }
    /** Opens an address in the browser; a test replaces it. */
    std::function<void (const juce::String&)> openUrl;
    /** Shows the licences of the kits about to be installed and answers true to go on; a test replaces it. */
    std::function<void (const std::vector<dp::CatalogKit>&, std::function<void (bool)>)> confirmLicences;
    /** Asks before uninstalling `count` kits and answers true to go on; a test replaces it. */
    std::function<void (int, std::function<void (bool)>)> confirmUninstall;
    /** Warns that kits to install and installed kits are both checked; a test replaces it. */
    std::function<void (const juce::String&)> warnMixed;
    /** @return the status shown under the list. */
    juce::String statusText() const { return status_.getText(); }
    /** The bar of an install that made kits, once everything is written to the disk: dark green. */
    static inline const juce::Colour kDoneColour{ 0xff15652f };
    /** The bar while an install runs: pale green. */
    static inline const juce::Colour kBusyColour{ 0xff9ad6ae };
    /** The height of the bar. */
    static constexpr int kBarHeight = 36;
    /** Close: the window hides (set by the window). */
    std::function<void()> onClose;

    /** Stop the job in progress (the window closes). */
    void cancelJob() { library_.cancel(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        intro_.setBounds (r.removeFromTop (34));
        r.removeFromTop (4);
        auto buttons = r.removeFromBottom (28);
        r.removeFromBottom (8);
        status_.setBounds (r.removeFromBottom (90));
        r.removeFromBottom (6);
        progressBar_.setBounds (r.removeFromBottom (kBarHeight));
        r.removeFromBottom (6);
        view_.setBounds (r);
        layoutRows();
        for (auto* b : { &checkBtn_, &installBtn_ })
        {
            b->setBounds (buttons.removeFromLeft (b->getBestWidthForHeight (28) + 20));
            buttons.removeFromLeft (6);
        }
        for (auto* b : { &closeBtn_, &reportBtn_ }) // Close at the far right
        {
            b->setBounds (buttons.removeFromRight (b->getBestWidthForHeight (28) + 20));
            buttons.removeFromRight (6);
        }
        pageLink_.setBounds (buttons);
    }

private:
    /** One kit: its box, named with the kit's name and size. */
    struct RowView : juce::Component
    {
        dp::CatalogKit kit;
        bool installed{ false }; // in the Installed section: its box uninstalls
        juce::ToggleButton toggle;
        RowView() { addAndMakeVisible (toggle); }
        void resized() override { toggle.setBounds (getLocalBounds()); }
    };

    static constexpr int kRowH = 24, kHeaderH = 24;

    static juce::String stateWord (dp::KitInstallState s, bool withdrawn)
    {
        if (withdrawn) return TRANS ("Withdrawn from the catalogue");
        switch (s)
        {
            case dp::KitInstallState::NotInstalled: return TRANS ("Not installed");
            case dp::KitInstallState::Installed:    return TRANS ("Installed");
            case dp::KitInstallState::NewVersion:   return TRANS ("New version");
            case dp::KitInstallState::MapUpdated:   return TRANS ("Map updated");
        }
        return {};
    }

    static juce::String sizeText (std::uint64_t bytes)
    {
        // Whole megabytes; at least 1 so a small file never reads "0 MB".
        return juce::String (juce::jmax<std::int64_t> (1, (std::int64_t) std::llround ((double) bytes / 1.0e6)))
            + " MB";
    }

    void rebuildRows()
    {
        std::set<std::string> checked;
        for (auto& r : rows_)
            if (r->toggle.getToggleState()) checked.insert (r->kit.id);
        rows_.clear();
        headers_.clear();
        items_.clear();
        // Three sections, a bold title each: the drum kits and the percussion that can be
        // installed, then what is already installed (its box greyed).
        const auto rows = library_.rows();
        const auto installed = [] (const KitLibrary::Row& r) {
            return r.state == dp::KitInstallState::Installed || r.kit.withdrawn;
        };
        const std::pair<const char*, std::function<bool (const KitLibrary::Row&)>> sections[] = {
            { NEEDS_TRANS ("Available drum kits"),
              [&] (const KitLibrary::Row& r) { return ! installed (r) && ! r.kit.percussion; } },
            { NEEDS_TRANS ("Available percussion"),
              [&] (const KitLibrary::Row& r) { return ! installed (r) && r.kit.percussion; } },
            { NEEDS_TRANS ("Installed"), installed },
        };
        for (const auto& [title, in] : sections)
        {
            if (std::none_of (rows.begin(), rows.end(), in)) continue;
            auto h = std::make_unique<juce::Label>();
            h->setText (TRANS (title), juce::dontSendNotification);
            h->setFont (dp::theme::font (13.0f, juce::Font::bold));
            rowsHolder_.addAndMakeVisible (*h);
            items_.push_back (h.get());
            headers_.push_back (std::move (h));
            for (const auto& row : rows)
            {
                if (! in (row)) continue;
                auto v = std::make_unique<RowView>();
                v->kit = row.kit;
                auto text = juce::String::fromUTF8 (row.kit.name.c_str()) + juce::String::fromUTF8 (" \xC2\xB7 ")
                    + sizeText (row.kit.size);
                if (row.state == dp::KitInstallState::NewVersion)
                    text << juce::String::fromUTF8 (" \xC2\xB7 ") << TRANS ("New version");
                else if (row.state == dp::KitInstallState::MapUpdated) // nothing to download: new pads
                    text << juce::String::fromUTF8 (" \xC2\xB7 ") << TRANS ("Map updated");
                v->toggle.setButtonText (text);
                v->toggle.setComponentID ("kitlib.kit." + juce::String (row.kit.id));
                const bool installable = ! installed (row);
                // An installed kit's box is checked to uninstall it; a kit only listed because it was
                // withdrawn, and not installed, has nothing to do.
                const bool usable = installable || row.state != dp::KitInstallState::NotInstalled;
                v->installed = ! installable;
                v->toggle.setEnabled (usable);
                v->toggle.setToggleState (usable && checked.count (row.kit.id) > 0, juce::dontSendNotification);
                v->toggle.onClick = [this] {
                    updateControls();
                };
                v->toggle.setDescription (
                    stateWord (row.state, row.kit.withdrawn)); // a screen reader says it with the box
                rowsHolder_.addAndMakeVisible (*v);
                items_.push_back (v.get());
                rows_.push_back (std::move (v));
            }
        }
        layoutRows();
        updateControls();
    }

    void layoutRows()
    {
        const int w = view_.getWidth() - view_.getScrollBarThickness();
        int y = 0;
        for (auto* c : items_)
        {
            const bool header = dynamic_cast<juce::Label*> (c) != nullptr;
            if (header && y > 0) y += 8; // air before a section
            c->setBounds (0, y, juce::jmax (100, w), header ? kHeaderH : kRowH);
            y += header ? kHeaderH : kRowH;
        }
        rowsHolder_.setSize (juce::jmax (100, w), y);
    }

    std::vector<dp::CatalogKit> checkedKits (bool installed) const
    {
        std::vector<dp::CatalogKit> out;
        for (const auto& r : rows_)
            if (r->installed == installed && r->toggle.isEnabled() && r->toggle.getToggleState())
                out.push_back (r->kit);
        return out;
    }

    void updateControls()
    {
        const bool busy = library_.busy();
        checkBtn_.setEnabled (! busy);
        const bool toInstall = ! checkedKits (false).empty(), toRemove = ! checkedKits (true).empty();
        // One button: it installs, or uninstalls when only installed kits are checked.
        installBtn_.setButtonText (toRemove && ! toInstall ? TRANS ("Uninstall selected") : TRANS ("Install selected"));
        installBtn_.setEnabled (! busy && (toInstall || toRemove));
        resized();
        bool failed = false;
        for (const auto& o : library_.outcomes())
            failed = failed || (! o.ok() && o.download.error != DownloadError::Cancelled);
        reportBtn_.setEnabled (! busy && failed);
        if (busy && finished_) finished_ = false; // a new job: the bar is pale again
        if (busy) progressBar_.setColour (juce::ProgressBar::foregroundColourId, kBusyColour);
        progressBar_.setVisible (busy || finished_);
        if (busy)
            startTimerHz (10);
        else
            stopTimer();
    }

    void installChecked()
    {
        const auto remove = checkedKits (true);
        const auto kits = checkedKits (false);
        if (! remove.empty() && ! kits.empty())
        {
            library_.setStatus (TRANS ("Kits to install and installed kits are both checked: install and uninstall one "
                                       "after the other. Uncheck one group, then click again."));
            showStatus();
            if (warnMixed) warnMixed (library_.statusText()); // a sentence under the list is easy to miss
            return;
        }
        juce::Component::SafePointer<KitLibraryPanel> self (this);
        if (! remove.empty())
        {
            if (! confirmUninstall) return;
            confirmUninstall ((int) remove.size(), [self, remove] (bool yes) {
                if (self == nullptr || ! yes) return;
                self->library_.uninstallAsync (remove, [self] { self->uninstallDone(); });
                self->updateControls(); // the pale bar shows at once, before the first kit goes
            });
            return;
        }
        if (kits.empty() || ! confirmLicences) return;
        confirmLicences (kits, [self, kits] (bool yes) {
            if (self == nullptr || ! yes) return;
            // The pale bar paints first: install() reads the installed kits on this thread before
            // it hands the downloads to the worker, and that must not freeze a bar-less window.
            self->progress_ = -1.0; // JUCE's "busy" bar
            self->installBtn_.setEnabled (false);
            self->checkBtn_.setEnabled (false);
            self->progressBar_.setColour (juce::ProgressBar::foregroundColourId, kBusyColour);
            self->progressBar_.setVisible (true);
            self->status_.setText (TRANS ("Preparing the install..."), false);
            juce::MessageManager::callAsync ([self, kits] {
                if (self == nullptr) return;
                self->library_.install (kits, [self] {
                    if (self != nullptr) self->jobDone (true);
                });
                self->updateControls();
            });
        });
    }

    /** Each licence of the checked kits once, with its collection and the author's page. */
    void askLicences (const std::vector<dp::CatalogKit>& kits, const std::function<void (bool)>& answer)
    {
        auto* w = new dp::theme::ThemedAlertWindow (
            TRANS ("Licences"),
            TRANS ("These kits are free under their authors' licences. Installing them means "
                   "you accept these licences:"),
            juce::MessageBoxIconType::NoIcon, this);
        std::map<std::string, std::vector<const dp::CatalogKit*>> byLicence;
        for (const auto& k : kits) byLicence[k.licence].push_back (&k);
        licenceLinks_.clear();
        for (const auto& [licence, list] : byLicence)
        {
            std::set<std::string> collections;
            for (const auto* k : list)
            {
                if (! collections.insert (k->collectionId).second) continue;
                w->addTextBlock (juce::String (licence) + juce::String::fromUTF8 (" \xE2\x80\x94 ")
                                 + juce::String::fromUTF8 (k->collectionName.c_str()) + ", "
                                 + juce::String::fromUTF8 (k->author.c_str()));
                auto link = std::make_unique<juce::HyperlinkButton> (juce::String (k->source),
                                                                     juce::URL (juce::String (k->source)));
                link->setSize (420, 22);
                w->addCustomComponent (link.get());
                licenceLinks_.push_back (std::move (link));
            }
        }
        w->addButton (TRANS ("Install"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([answer] (int r) { answer (r == 1); }), true);
    }

    void jobDone (bool installed)
    {
        bool made = false;
        for (const auto& o : library_.outcomes()) made = made || o.ok();
        // Kits made: the bar stays, full and green, until the next job (the status says the rest).
        finished_ = installed && made;
        if (finished_)
        {
            progress_ = 1.0;
            progressBar_.setColour (juce::ProgressBar::foregroundColourId, kDoneColour);
        }
        progressBar_.setVisible (library_.busy() || finished_);
        rebuildRows();
        showStatus();
        if (installed && made && onInstalled_) onInstalled_();
    }

    /** The uninstall is over: the bar is full and dark green, the rows and the kit picker follow. */
    void uninstallDone()
    {
        finished_ = true;
        progress_ = 1.0;
        progressBar_.setColour (juce::ProgressBar::foregroundColourId, kDoneColour);
        progressBar_.setVisible (true);
        stopTimer();
        rebuildRows();
        showStatus();
        if (onInstalled_) onInstalled_(); // the kit picker lists them no more
    }

    bool finished_ = false; // the last install made kits: its full bar shows

    void showStatus() { status_.setText (library_.statusText(), false); }

    void timerCallback() override
    {
        progress_ = library_.fraction();
        const auto name = library_.currentName();
        status_.setText (library_.uninstalling() ? dp::plug::fillIn (TRANS ("Uninstalling %1..."), { name })
                             : name.isNotEmpty() ? dp::plug::fillIn (TRANS ("Downloading %1..."), { name })
                                                 : TRANS ("Reading the kit list on GitHub..."),
                         false);
        if (! library_.busy()) updateControls();
    }

    KitLibrary library_;
    std::function<void()> onInstalled_;
    juce::Label intro_;
    juce::Viewport view_;
    juce::Component rowsHolder_;
    std::vector<std::unique_ptr<RowView>> rows_;
    std::vector<std::unique_ptr<juce::Label>> headers_; // the section titles
    std::vector<juce::Component*> items_;               // headers and rows, in display order
    double progress_ = 0.0;
    juce::ProgressBar progressBar_{ progress_ };
    juce::TextEditor status_;
    juce::TextButton checkBtn_, installBtn_, closeBtn_, reportBtn_;
    juce::HyperlinkButton pageLink_;
    std::vector<std::unique_ptr<juce::HyperlinkButton>> licenceLinks_;
};

/** The window, over the plug-in's, as the sound editor's. */
class KitLibraryWindow : public juce::DocumentWindow
{
public:
    /**
     * @param proc the processor.
     * @param lookAndFeel the editor's (the theme).
     * @param http the network.
     * @param onInstalled called after an install that made kits.
     */
    KitLibraryWindow (DrumPersonaProcessor& proc, juce::LookAndFeel& lookAndFeel, std::shared_ptr<HttpClient> http,
                      std::function<void()> onInstalled)
        : juce::DocumentWindow (TRANS ("Kit Library"), dp::theme::toColour (proc.currentTheme().panelBgRgba()),
                                closeButton, true)
    {
        setLookAndFeel (&lookAndFeel);
        setUsingNativeTitleBar (true);
        setAlwaysOnTop (true);
        panel_ = new KitLibraryPanel (proc, std::move (http), std::move (onInstalled));
        panel_->onClose = [this] {
            closeButtonPressed();
        };
        setContentOwned (panel_, true);
        setResizable (true, true);
        setResizeLimits (520, 380, 2400, 2000);
        centreWithSize (getWidth(), getHeight());
    }

    ~KitLibraryWindow() override { setLookAndFeel (nullptr); }

    /** Closing stops the downloads in progress. */
    void closeButtonPressed() override
    {
        panel_->cancelJob();
        setVisible (false);
    }

    /** @return the panel inside. */
    KitLibraryPanel& panel() { return *panel_; }

private:
    KitLibraryPanel* panel_;
};

} // namespace dp::ui
