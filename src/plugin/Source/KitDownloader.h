// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Downloading a catalogue kit (or the online catalogue) from GitHub. The network is the
// HttpClient interface, so tests use a fake and ctest never touches the network. Never on the
// audio thread: called from the kit library's worker thread.
//
// Redirects are followed here, not by JUCE (withNumRedirectsToFollow (0): on macOS the
// session's completion handler then gets nil and hands back the 3xx; on Windows the loop stops
// at it), so every hop is checked against the allowed hosts. A file is written to a ".part"
// beside the target, and only renamed onto it once its size and SHA-256 match.

#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>

#include <atomic>
#include <memory>
#include <mutex>

namespace dp
{

/** Where "Check for new kits" reads the online catalogue. */
inline constexpr const char* kCatalogOnlineUrl =
    "https://raw.githubusercontent.com/gaumondp/drumpersona-kits/kits/drumpersona-kits-index.xml";

/** What a GET gave: status 0 and no body when there was no connection. */
struct HttpReply
{
    int status = 0;
    juce::String location; // the Location header of a redirect
    std::unique_ptr<juce::InputStream> body;
};

/** The network, as the downloader sees it: one GET, redirects not followed. */
class HttpClient
{
public:
    virtual ~HttpClient() = default;
    /**
     * @param url the address.
     * @return the status, the Location header and the body; status 0 if no connection.
     */
    virtual HttpReply get (const juce::URL& url) = 0;
    /** Stop the GET in progress and refuse new ones (from any thread): a closing window stops at once. */
    virtual void abort() {}
    /** Accept GETs again after abort (a new search or install after Cancel). */
    virtual void resume() {}
};

/** The real network, through juce::WebInputStream. */
class JuceHttpClient final : public HttpClient
{
public:
    /**
     * One GET. The timeout bounds both connecting and silence while reading (NSURLRequest's
     * timeoutInterval on macOS is an idle timeout).
     * @param url the address.
     * @return the reply.
     */
    HttpReply get (const juce::URL& url) override
    {
        auto s = std::make_unique<juce::WebInputStream> (url, false);
        s->withConnectionTimeout (30000).withNumRedirectsToFollow (0);
        auto tracked = std::make_unique<Tracked> (*this, std::move (s));
        {
            const std::lock_guard<std::mutex> lock (mutex_);
            if (aborted_) return {};
            current_ = tracked->stream.get();
        }
        auto& web = *tracked->stream;
        HttpReply r;
        if (! web.connect (nullptr) || web.isError()) return r;
        r.status = web.getStatusCode();
        r.location = web.getResponseHeaders()["Location"]; // StringPairArray ignores key case
        r.body = std::move (tracked);
        return r;
    }

    /** WebInputStream::cancel() interrupts a blocking connect or read. */
    void abort() override
    {
        const std::lock_guard<std::mutex> lock (mutex_);
        aborted_ = true;
        if (current_ != nullptr) current_->cancel();
    }

    void resume() override
    {
        const std::lock_guard<std::mutex> lock (mutex_);
        aborted_ = false;
    }

private:
    /** The body, which tells the client when the stream it may cancel is gone. */
    struct Tracked final : juce::InputStream
    {
        Tracked (JuceHttpClient& c, std::unique_ptr<juce::WebInputStream> s) : client (c), stream (std::move (s)) {}
        ~Tracked() override
        {
            const std::lock_guard<std::mutex> lock (client.mutex_);
            if (client.current_ == stream.get()) client.current_ = nullptr;
        }
        juce::int64 getTotalLength() override { return stream->getTotalLength(); }
        bool isExhausted() override { return stream->isExhausted(); }
        int read (void* dest, int bytes) override { return stream->read (dest, bytes); }
        juce::int64 getPosition() override { return stream->getPosition(); }
        bool setPosition (juce::int64 pos) override { return stream->setPosition (pos); }
        JuceHttpClient& client;
        std::unique_ptr<juce::WebInputStream> stream;
    };
    std::mutex mutex_;
    bool aborted_ = false;
    juce::WebInputStream* current_ = nullptr;
};

enum class DownloadError
{
    None,
    CannotConnect,
    HttpStatus,       // the server answered, but not with the file (see status)
    RedirectRefused,  // sent somewhere that is not GitHub over HTTPS
    TooManyRedirects,
    TooLarge,         // more bytes than the catalogue says
    Truncated,        // fewer bytes than the catalogue says
    ChecksumMismatch, // the bytes are not the catalogue's file
    CannotWrite,
    Cancelled,
};

struct DownloadResult
{
    DownloadError error = DownloadError::None;
    int status = 0;     // the last HTTP status
    juce::String host;  // the last host contacted, for the details
};

/** Shared with the window: progress published, cancel requested, both lock-free. */
struct DownloadProgress
{
    std::atomic<juce::int64> received{ 0 };
    std::atomic<bool> cancel{ false };
};

/**
 * @param url an address.
 * @return true for HTTPS to github.com or GitHub's release and raw-file hosts only.
 */
inline bool isAllowedKitUrl (const juce::URL& url)
{
    if (url.getScheme() != "https") return false;
    const auto host = url.getDomain().toLowerCase();
    return host == "github.com" || host == "release-assets.githubusercontent.com"
        || host == "objects.githubusercontent.com" || host == "raw.githubusercontent.com";
}

namespace detail
{
/**
 * GET, following up to 5 redirects, each checked; then copy at most maxBytes + 1 bytes of the
 * body to out, block by block, checking cancel between blocks.
 * @return the result; error None when the body was copied (its length is the caller's to check).
 */
inline DownloadResult getFollowing (HttpClient& http, juce::String address, juce::int64 maxBytes,
                                    juce::OutputStream& out, DownloadProgress& progress)
{
    DownloadResult r;
    progress.received = 0;
    for (int hop = 0;; ++hop)
    {
        if (progress.cancel) return { DownloadError::Cancelled, r.status, r.host };
        const juce::URL url (address);
        r.host = url.getDomain();
        if (! isAllowedKitUrl (url)) return { DownloadError::RedirectRefused, r.status, r.host };
        if (hop > 5) return { DownloadError::TooManyRedirects, r.status, r.host };
        auto reply = http.get (url);
        r.status = reply.status;
        if (reply.status == 0 || reply.body == nullptr) return { DownloadError::CannotConnect, 0, r.host };
        if (reply.status >= 300 && reply.status < 400 && reply.location.isNotEmpty())
        {
            address = reply.location; // a relative Location is refused by isAllowedKitUrl (no https scheme)
            continue;
        }
        if (reply.status != 200) return { DownloadError::HttpStatus, r.status, r.host };
        juce::HeapBlock<char> block (64 * 1024);
        for (;;)
        {
            if (progress.cancel) return { DownloadError::Cancelled, r.status, r.host };
            const auto n = reply.body->read (block.get(), 64 * 1024);
            if (n <= 0) break;
            if (progress.received + n > maxBytes) return { DownloadError::TooLarge, r.status, r.host };
            if (! out.write (block.get(), (size_t) n)) return { DownloadError::CannotWrite, r.status, r.host };
            progress.received += n;
        }
        return r;
    }
}

/** One try: download to a ".part", keep it only if whole and verified. */
inline DownloadResult downloadKitFileOnce (HttpClient& http, const juce::String& url, juce::int64 size,
                                           const juce::String& sha256, const juce::File& target,
                                           DownloadProgress& progress)
{
    const auto part = target.getSiblingFile (target.getFileName() + ".part");
    DownloadResult r;
    {
        part.deleteFile();
        juce::FileOutputStream out (part);
        if (! out.openedOk()) return { DownloadError::CannotWrite, 0, {} };
        r = detail::getFollowing (http, url, size, out, progress);
        out.flush();
        if (r.error == DownloadError::None && out.getStatus().failed()) r.error = DownloadError::CannotWrite;
    }
    if (r.error == DownloadError::None && part.getSize() != size) r.error = DownloadError::Truncated;
    if (r.error == DownloadError::None && juce::SHA256 (part).toHexString() != sha256)
        r.error = DownloadError::ChecksumMismatch;
    if (r.error == DownloadError::None && ! part.moveFileTo (target)) r.error = DownloadError::CannotWrite;
    part.deleteFile();
    return r;
}
} // namespace detail

/**
 * Download a catalogue kit to target, verified. A connection that drops or stalls part-way
 * (the import froze at 64% on Windows, issue 5) is tried again, 3 tries in all; a refusal, a
 * wrong checksum, a write error or Cancel is not.
 * @param http the network.
 * @param url the catalogue's url for the kit.
 * @param size the catalogue's size, in bytes.
 * @param sha256 the catalogue's SHA-256, lowercase hex.
 * @param target the file to create or replace; untouched unless the download is good.
 * @param progress bytes received, and the cancel request.
 * @return the result.
 */
inline DownloadResult downloadKitFile (HttpClient& http, const juce::String& url, juce::int64 size,
                                       const juce::String& sha256, const juce::File& target, DownloadProgress& progress)
{
    DownloadResult r;
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        r = detail::downloadKitFileOnce (http, url, size, sha256, target, progress);
        const bool transient = r.error == DownloadError::Truncated || r.error == DownloadError::CannotConnect;
        if (! transient || progress.cancel) break;
    }
    return r;
}

/**
 * Read the online catalogue (at most 1 MB, the data-file limit).
 * @param http the network.
 * @param text receives the index's text when the result is None.
 * @param progress bytes received, and the cancel request.
 * @return the result.
 */
inline DownloadResult fetchCatalogText (HttpClient& http, juce::String& text, DownloadProgress& progress)
{
    juce::MemoryOutputStream out;
    auto r = detail::getFollowing (http, kCatalogOnlineUrl, 1 << 20, out, progress);
    if (r.error == DownloadError::None) text = out.toUTF8();
    return r;
}

} // namespace dp
