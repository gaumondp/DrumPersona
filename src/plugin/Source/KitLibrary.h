// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The kit library's logic, behind the "Kit library..." window: the catalogue (embedded, merged
// with the last online one kept on disk), each kit's state, the online check and the install,
// both on a worker thread, and the sentences that say what went wrong. No network until
// checkOnline or install is called: opening the window reads only what is on disk.

#include "KitDownloader.h"
#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "SampleFiles.h"
#include "dp_model/catalog.hpp"

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace dp::ui
{

class KitLibrary : private juce::Thread
{
public:
    /** A kit as the window lists it. */
    struct Row
    {
        dp::CatalogKit kit;
        dp::KitInstallState state;
    };
    /** What installing one kit gave. */
    struct Outcome
    {
        dp::CatalogKit kit;
        DownloadResult download;
        juce::String importError; // English; set when the file was good but would not import
        juce::StringArray kitIds; // the user kits made
        /** @return true when the kit is installed. */
        bool ok() const { return download.error == DownloadError::None && importError.isEmpty() && ! kitIds.isEmpty(); }
    };

    /**
     * Reads the embedded catalogue and the one last read online, from disk only.
     * @param http the network (a fake in tests).
     * @param proc imports each downloaded file (importSoundFont touches no processor state, so
     *        it runs on the worker thread).
     */
    KitLibrary (std::shared_ptr<HttpClient> http, DrumPersonaProcessor& proc)
        : juce::Thread ("DrumPersona kit library"), http_ (std::move (http)), proc_ (proc)
    { catalog_ = DrumPersonaProcessor::knownCatalog(); }

    /** Stops the worker at once: cancel requested, the GET in progress interrupted. */
    ~KitLibrary() override
    {
        *alive_ = false;
        cancel();
        stopThread (10000);
    }

    /**
     * @return every kit to show, in the catalogue's order: a kit the catalogue withdrew shows only
     *         while installed.
     */
    std::vector<Row> rows() const
    {
        const auto installed = DrumPersonaProcessor::installedCatalogKits();
        std::vector<Row> out;
        for (const auto& k : catalog_.kits)
        {
            const auto state = dp::installStateOf (k, installed);
            if (k.withdrawn && state == dp::KitInstallState::NotInstalled) continue;
            out.push_back ({ k, state });
        }
        return out;
    }

    /** @return true while a check or an install runs. */
    bool busy() const { return busy_; }

    /**
     * Read the online catalogue, then merge it and keep it on disk.
     * @param done called on the message thread at the end.
     * @return false if a job is already running.
     */
    bool checkOnline (std::function<void()> done)
    {
        return start (
            [this] {
                juce::String text;
                onlineResult_ = fetchCatalogText (*http_, text, progress_);
                onlineText_ = text.toStdString();
            },
            [this] { finishCheck(); }, std::move (done));
    }

    /**
     * Download, verify and import each kit, one after the other; a failure does not stop the
     * others.
     * @param kits the kits checked.
     * @param done called on the message thread at the end.
     * @return false if a job is already running.
     */
    bool install (std::vector<dp::CatalogKit> kits, std::function<void()> done)
    {
        if (busy_ || isThreadRunning()) return false;
        // A kit installed from the same file whose map changed: its map is redone here, on the
        // samples already installed (no download; the message thread: it may republish the kit
        // the song plays). The others go to the worker.
        const auto installed = DrumPersonaProcessor::installedCatalogKits();
        mapsUpdated_ = 0;
        queue_.clear();
        for (auto& k : kits)
            if (dp::installStateOf (k, installed) == dp::KitInstallState::MapUpdated)
                mapsUpdated_ += proc_.refreshCatalogKitMap (k) > 0 ? 1 : 0;
            else
                queue_.push_back (std::move (k));
        return start ([this] { runInstall(); }, [this] { finishInstall(); }, std::move (done));
    }

    /** Stop the job in progress (between two blocks, or at once for a blocked GET). */
    void cancel()
    {
        progress_.cancel = true;
        http_->abort();
    }

    /** Share of a kit's slot that the download fills; the rest is verifying and writing it to the disk. */
    static constexpr double kDownloadShare = 0.9;

    /**
     * @param i the kit being installed (0-based).
     * @param n the kits in the job.
     * @param received bytes downloaded of that kit.
     * @param size its total.
     * @return 0 to 1 over the whole job. Reaches 1 only once the last kit is written to the disk
     *         (the job is over), never when its last byte arrives.
     */
    static double jobFraction (int i, int n, double received, double size)
    { return ((double) i + kDownloadShare * juce::jlimit (0.0, 1.0, received / size)) / (double) n; }

    /** @return 0 to 1 over the whole job, for the progress bar. */
    double fraction() const
    {
        const auto n = (int) queue_.size();
        const int i = current_;
        if (uninstalling_) return n == 0 ? 0.0 : juce::jmin ((double) i, (double) n - 0.01) / (double) n;
        if (n == 0 || i < 0 || i >= n) return busy_ ? -1.0 : 0.0; // -1: JUCE's "busy" bar
        const auto size = (double) juce::jmax<std::uint64_t> (1, queue_[(std::size_t) i].size);
        return jobFraction (i, n, (double) progress_.received, size);
    }

    /** @return the name of the kit being downloaded, or empty. */
    juce::String currentName() const
    {
        const int i = current_;
        return busy_ && i >= 0 && i < (int) queue_.size()
            ? juce::String::fromUTF8 (queue_[(std::size_t) i].name.c_str())
            : juce::String();
    }

    /** @return the last install's outcomes (message thread, once done). */
    const std::vector<Outcome>& outcomes() const { return outcomes_; }
    /** @return the sentences of the last job (message thread, once done), translated. */
    const juce::String& statusText() const { return status_; }
    /**
     * Put a sentence in the status (a refusal the window explains).
     * @param text the sentence, translated.
     */
    void setStatus (const juce::String& text) { status_ = text; }

    /**
     * Uninstall installed kits now (message thread, no network): their kits, sounds and files go
     * to the trash (DrumPersonaProcessor::uninstallCatalogKit).
     * @param kits the catalogue kits to uninstall.
     * @return false while a check or an install runs (nothing is done).
     */
    bool uninstall (const std::vector<dp::CatalogKit>& kits)
    {
        if (busy_) return false;
        int removed = 0;
        for (const auto& k : kits) removed += proc_.uninstallCatalogKit (k.id) > 0 ? 1 : 0;
        status_ = removed == 1
            ? TRANS ("1 kit uninstalled. Its kits are in the trash of your user folder.")
            : dp::plug::fillIn (TRANS ("%1 kits uninstalled. Their kits are in the trash of your user folder."),
                                { juce::String (removed) });
        return true;
    }

    /**
     * Uninstall kits one per turn of the message loop, so the window paints its bar and answers
     * between two kits instead of freezing (the kits and the processor's layers are the message
     * thread's: the work stays on it, in small steps).
     * @param kits the catalogue kits to uninstall.
     * @param done called on the message thread at the end.
     * @return false while a check, an install or an uninstall runs (nothing is done).
     */
    bool uninstallAsync (std::vector<dp::CatalogKit> kits, std::function<void()> done)
    {
        if (busy_ || isThreadRunning() || kits.empty()) return false;
        busy_ = true;
        uninstalling_ = true;
        queue_ = std::move (kits);
        current_ = 0;
        removed_ = 0;
        done_ = std::move (done);
        status_.clear();
        juce::MessageManager::callAsync ([this, alive = alive_] {
            if (*alive) uninstallStep();
        });
        return true;
    }

    /** @return true while an uninstall runs. */
    bool uninstalling() const { return uninstalling_; }

    /**
     * What went wrong, then what to do, in one or two plain sentences, translated.
     * @param o the outcome of a kit that did not install.
     * @return the sentences.
     */
    static juce::String failureSentence (const Outcome& o)
    {
        using E = DownloadError;
        const auto report = " " + TRANS ("Please report the problem.");
        switch (o.download.error)
        {
            case E::None: return TRANS (o.importError) + report;
            case E::CannotConnect:
                return TRANS (
                    "DrumPersona could not reach GitHub. Check your Internet connection, then try again. If your "
                    "connection works, your DAW may not let DrumPersona reach the Internet: download the kit from "
                    "the catalogue page, then use Import .sf2 / .sfz.");
            case E::HttpStatus:
                if (o.download.status >= 500 || o.download.status == 429)
                    return TRANS ("GitHub is not answering. Try again in a few minutes.");
                return TRANS ("This kit is no longer where the catalogue says.") + report;
            case E::RedirectRefused:
            case E::TooManyRedirects:
                return TRANS (
                           "GitHub sent the download somewhere DrumPersona does not trust, so nothing was downloaded.")
                    + report;
            case E::TooLarge:
            case E::ChecksumMismatch:
                return TRANS ("The downloaded file does not match the catalogue, so it was not installed.") + report;
            case E::Truncated:
                return TRANS ("The download stopped before the end, so nothing was installed. Try again.");
            case E::CannotWrite:
                return TRANS (
                    "The kit could not be saved on this computer. Check the free disk space, then try again.");
            case E::Cancelled: return TRANS ("Cancelled.");
        }
        return {};
    }

    /**
     * A new GitHub issue on drumpersona-kits, its title and text filled in: the kit's name and
     * id, the kind of failure, GitHub's answer, the DrumPersona version and the system. Never a
     * path, a user name or an address.
     * @param o the outcome of a kit that did not install.
     * @return the address to open in the browser.
     */
    static juce::String reportUrl (const Outcome& o)
    {
        const auto name = juce::String::fromUTF8 (o.kit.name.c_str()) + " (" + juce::String (o.kit.id) + ")";
        const auto body = "Kit: " + name + "\nFailure: " + failureKind (o)
            + "\nHTTP status: " + juce::String (o.download.status) + "\nHost: " + o.download.host
            + "\nDrumPersona: " + JucePlugin_VersionString + "\nSystem: " + systemName() + "\n";
        return juce::URL ("https://github.com/gaumondp/drumpersona-kits/issues/new")
            .withParameter ("title", "Kit " + name + ": " + failureKind (o))
            .withParameter ("body", body)
            .toString (true);
    }

private:
    /** The failure, in the English of an issue title. */
    static juce::String failureKind (const Outcome& o)
    {
        using E = DownloadError;
        switch (o.download.error)
        {
            case E::None:             return "import failed";
            case E::CannotConnect:    return "no connection";
            case E::HttpStatus:       return "server answered " + juce::String (o.download.status);
            case E::RedirectRefused:  return "redirect refused";
            case E::TooManyRedirects: return "too many redirects";
            case E::TooLarge:         return "file larger than the catalogue says";
            case E::Truncated:        return "download stopped early";
            case E::ChecksumMismatch: return "file does not match the catalogue (SHA-256)";
            case E::CannotWrite:      return "cannot save the file";
            case E::Cancelled:        return "cancelled";
        }
        return {};
    }

    static const char* systemName()
    {
#if JUCE_MAC
        return "macOS";
#elif JUCE_WINDOWS
        return "Windows";
#else
        return "Linux";
#endif
    }

    static juce::File savedIndexFile() { return DrumPersonaProcessor::savedCatalogFile(); }

    bool start (std::function<void()> job, std::function<void()> finish, std::function<void()> done)
    {
        if (busy_ || isThreadRunning()) return false;
        busy_ = true;
        progress_.cancel = false;
        progress_.received = 0;
        current_ = -1;
        http_->resume();
        job_ = std::move (job);
        finish_ = std::move (finish);
        done_ = std::move (done);
        status_.clear();
        startThread();
        return true;
    }

    void run() override
    {
        job_();
        juce::MessageManager::callAsync ([this, alive = alive_] {
            if (! *alive) return;
            stopThread (1000); // run() has returned: this only joins
            busy_ = false;
            finish_();
            if (done_) done_();
        });
    }

    void runInstall()
    {
        outcomes_.clear();
        // A folder of this install's own: another plug-in instance installing the same kit at the
        // same time writes and deletes in its own, never in this one's files.
        const auto dir = dp::plug::userAssetDir ("downloads").getChildFile (juce::Uuid().toString());
        dir.createDirectory();
        for (int i = 0; i < (int) queue_.size(); ++i)
        {
            current_ = i;
            Outcome o;
            o.kit = queue_[(std::size_t) i];
            if (progress_.cancel)
                o.download.error = DownloadError::Cancelled;
            else
            {
                const bool sfz = o.kit.format == dp::CatalogFormat::Sfz;
                const auto file = dir.getChildFile (juce::String (o.kit.id) + (sfz ? ".zip" : ".sf2"));
                o.download = downloadKitFile (*http_, juce::String (o.kit.url), (juce::int64) o.kit.size,
                                              juce::String (o.kit.sha256), file, progress_);
                if (o.download.error == DownloadError::None && sfz)
                {
                    // Unpacked beside the download, imported (which copies it into the library), then gone.
                    const auto unpacked = dir.getChildFile (juce::String (o.kit.id));
                    unpacked.deleteRecursively();
                    o.importError = dp::plug::extractKitArchive (file, unpacked, &progress_.cancel);
                    if (progress_.cancel) // the window closed: stop here, not after the whole archive
                    {
                        o.importError.clear();
                        o.download.error = DownloadError::Cancelled;
                    }
                    else if (o.importError.isEmpty())
                    {
                        const auto r = proc_.importSfz (
                            unpacked.getChildFile (juce::String::fromUTF8 (o.kit.sfzPath.c_str())
                                                       .replaceCharacter ('/', juce::File::getSeparatorChar())),
                            &o.kit);
                        o.importError = r.error;
                        o.kitIds = r.kitIds;
                    }
                    unpacked.deleteRecursively();
                }
                else if (o.download.error == DownloadError::None)
                {
                    const auto r = proc_.importSoundFont (file, &o.kit);
                    o.importError = r.error;
                    o.kitIds = r.kitIds;
                }
                file.deleteFile();
            }
            outcomes_.push_back (std::move (o));
        }
        dir.deleteRecursively(); // this install's folder, whatever it left
        current_ = -1;
    }

    void finishInstall()
    {
        int ok = 0;
        juce::StringArray failed;
        for (const auto& o : outcomes_)
        {
            if (o.ok())
                ++ok;
            else
                failed.add (juce::String::fromUTF8 (o.kit.name.c_str()) + juce::String::fromUTF8 (" \xE2\x80\x94 ")
                            + failureSentence (o));
        }
        status_.clear();
        if (ok > 0 || mapsUpdated_ == 0) // only maps updated: no "0 kits installed"
            status_ = ok == 1 ? TRANS ("1 kit installed.")
                              : dp::plug::fillIn (TRANS ("%1 kits installed."), { juce::String (ok) });
        if (ok > 0) status_ << " " << TRANS ("They are in the kit list, under Drum samples or Percussion samples.");
        if (mapsUpdated_ > 0)
            status_ << (status_.isEmpty() ? "" : " ")
                    << (mapsUpdated_ == 1
                            ? TRANS ("1 kit map updated: its new pads are in the kit.")
                            : dp::plug::fillIn (TRANS ("%1 kit maps updated: their new pads are in the kits."),
                                                { juce::String (mapsUpdated_) }));
        for (const auto& f : failed) status_ << "\n" << f;
    }

    /** One kit of the uninstall, then the next turn of the message loop. */
    void uninstallStep()
    {
        const int i = current_;
        if (i < (int) queue_.size())
        {
            removed_ += proc_.uninstallCatalogKit (queue_[(std::size_t) i].id) > 0 ? 1 : 0;
            current_ = i + 1;
            juce::MessageManager::callAsync ([this, alive = alive_] {
                if (*alive) uninstallStep();
            });
            return;
        }
        status_ = removed_ == 1
            ? TRANS ("1 kit uninstalled. Its kits are in the trash of your user folder.")
            : dp::plug::fillIn (TRANS ("%1 kits uninstalled. Their kits are in the trash of your user folder."),
                                { juce::String (removed_) });
        busy_ = false;
        uninstalling_ = false;
        if (done_) done_();
    }

    void finishCheck()
    {
        if (onlineResult_.error != DownloadError::None)
        {
            Outcome o;
            o.download = onlineResult_;
            status_ = failureSentence (o) + " " + TRANS ("The list you had is kept.");
            return;
        }
        const auto r = dp::readCatalog (onlineText_);
        if (! r.catalog)
        {
            status_ = r.error == "newer"
                ? TRANS ("The online kit list is made for a newer DrumPersona. Update DrumPersona to see it; the "
                         "list you had is kept.")
                : TRANS ("The online kit list could not be read, so the list you had is kept.") + " "
                    + TRANS ("Please report the problem.");
            return;
        }
        const auto before = rows().size();
        catalog_ = dp::mergeCatalogs (catalog_, *r.catalog);
        const auto saved = savedIndexFile();
        saved.getParentDirectory().createDirectory();
        dp::plug::writeUserFile (saved,
                                 onlineText_); // shortcut: a failed write only means the next opening searches again
        const auto added = (int) rows().size() - (int) before;
        status_ = added > 0 ? dp::plug::fillIn (TRANS ("%1 new kits in the list."), { juce::String (added) })
                            : TRANS ("No new kits: the list is up to date.");
    }

    std::shared_ptr<HttpClient> http_;
    DrumPersonaProcessor& proc_;
    dp::Catalog catalog_;
    DownloadProgress progress_;
    std::atomic<bool> busy_{ false };
    std::atomic<int> current_{ -1 };
    bool uninstalling_ = false; // message thread
    int removed_ = 0;           // the uninstall's kits removed so far (message thread)
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>> (true);
    std::function<void()> job_, finish_, done_;
    // Written by the worker while busy, read on the message thread once done.
    std::vector<dp::CatalogKit> queue_;
    std::vector<Outcome> outcomes_;
    int mapsUpdated_ = 0; // the last install's kits whose map was redone (message thread)
    DownloadResult onlineResult_;
    std::string onlineText_;
    // Message thread only.
    juce::String status_;
};

} // namespace dp::ui
