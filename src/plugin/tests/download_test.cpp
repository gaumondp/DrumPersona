// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The kit downloader: the network is an interface, so these tests never touch it. A fake
// client serves a good file, a redirect, a truncated file, a wrong checksum, an error, and
// counts its calls; the download keeps only a file that is whole and verified.

#include "KitDownloader.h"
#include "dp_model/catalog.hpp"

#include <catch2/catch_test_macros.hpp>

#include <map>

using namespace dp;

namespace
{
const juce::String kAsset = "https://github.com/gaumondp/drumpersona-kits/releases/download/avl-drumkits-1.0/a.sf2";
const juce::String kCdn = "https://release-assets.githubusercontent.com/github-production-release-asset/1/a.sf2";

/** A scripted server: a URL answers a status, a Location, and a body. */
struct FakeHttp final : HttpClient
{
    struct Answer
    {
        int status = 200;
        juce::String location;
        juce::MemoryBlock body;
    };
    std::map<juce::String, Answer> answers;
    std::vector<juce::String> asked;

    HttpReply get (const juce::URL& url) override
    {
        asked.push_back (url.toString (false));
        HttpReply r;
        const auto it = answers.find (url.toString (false));
        if (it == answers.end()) return r; // no connection
        r.status = it->second.status;
        r.location = it->second.location;
        r.body = std::make_unique<juce::MemoryInputStream> (it->second.body, true);
        return r;
    }
};

juce::MemoryBlock bytes (size_t n, char fill = 'x')
{
    juce::MemoryBlock b (n);
    b.fillWith ((juce::uint8) fill);
    return b;
}

juce::String shaOf (const juce::MemoryBlock& b) { return juce::SHA256 (b).toHexString(); }

/** A temp folder, gone at the end of the test. */
struct TempDir
{
    juce::TemporaryFile tmp;
    juce::File dir = tmp.getFile();
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File file() const { return dir.getChildFile ("kit.sf2"); }
    int count() const { return dir.getNumberOfChildFiles (juce::File::findFiles); }
};
} // namespace

TEST_CASE ("SHA-256 matches the NIST vector", "[download]")
{
    CHECK (juce::SHA256 (juce::CharPointer_UTF8 ("abc")).toHexString()
           == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE ("only GitHub over HTTPS is allowed", "[download]")
{
    CHECK (isAllowedKitUrl (juce::URL (kAsset)));
    CHECK (isAllowedKitUrl (juce::URL (kCdn)));
    CHECK (isAllowedKitUrl (juce::URL (kCatalogOnlineUrl)));
    CHECK_FALSE (isAllowedKitUrl (juce::URL ("http://github.com/x")));
    CHECK_FALSE (isAllowedKitUrl (juce::URL ("https://github.com.evil.example/x")));
    CHECK_FALSE (isAllowedKitUrl (juce::URL ("https://example.com/x")));
    CHECK_FALSE (isAllowedKitUrl (juce::URL ("ftp://github.com/x")));
}

TEST_CASE ("a good file, behind GitHub's redirect, is kept once verified", "[download]")
{
    const auto body = bytes (200000);
    FakeHttp http;
    http.answers[kAsset] = { 302, kCdn, {} };
    http.answers[kCdn] = { 200, {}, body };
    TempDir t;
    DownloadProgress p;
    const auto r = downloadKitFile (http, kAsset, (juce::int64) body.getSize(), shaOf (body), t.file(), p);
    CHECK (r.error == DownloadError::None);
    CHECK (t.file().getSize() == (juce::int64) body.getSize());
    CHECK (t.count() == 1); // no .part left
    CHECK (p.received.load() == (juce::int64) body.getSize());
    CHECK (http.asked.size() == 2);
}

TEST_CASE ("a download that fails leaves no file, with a reason", "[download]")
{
    const auto body = bytes (5000);
    const auto fails = [&] (FakeHttp::Answer cdn, juce::int64 size, juce::String sha, bool cancel = false) {
        FakeHttp http;
        http.answers[kAsset] = { 302, kCdn, {} };
        http.answers[kCdn] = std::move (cdn);
        TempDir t;
        DownloadProgress p;
        p.cancel = cancel;
        const auto r = downloadKitFile (http, kAsset, size, sha, t.file(), p);
        CHECK (t.count() == 0);
        return r;
    };
    const auto sha = shaOf (body);
    CHECK (fails ({ 200, {}, bytes (4000) }, 5000, sha).error == DownloadError::Truncated);
    CHECK (fails ({ 200, {}, bytes (6000) }, 5000, sha).error == DownloadError::TooLarge);
    CHECK (fails ({ 200, {}, bytes (5000, 'y') }, 5000, sha).error == DownloadError::ChecksumMismatch);
    const auto missing = fails ({ 404, {}, {} }, 5000, sha);
    CHECK (missing.error == DownloadError::HttpStatus);
    CHECK (missing.status == 404);
    CHECK (fails ({ 302, "https://example.com/a.sf2", {} }, 5000, sha).error == DownloadError::RedirectRefused);
    CHECK (fails ({ 302, "http://release-assets.githubusercontent.com/a", {} }, 5000, sha).error
           == DownloadError::RedirectRefused);
    CHECK (fails ({ 302, kCdn, {} }, 5000, sha).error == DownloadError::TooManyRedirects);
    CHECK (fails ({ 200, {}, body }, 5000, sha, true).error == DownloadError::Cancelled);
}

TEST_CASE ("no connection is said as such, and a file already there is not touched", "[download]")
{
    FakeHttp http; // answers nothing
    TempDir t;
    t.file().replaceWithText ("old");
    DownloadProgress p;
    const auto r = downloadKitFile (http, kAsset, 10, juce::String::repeatedString ("a", 64), t.file(), p);
    CHECK (r.error == DownloadError::CannotConnect);
    CHECK (t.file().loadFileAsString() == "old");
}

/** A server whose first answers are cut short (a stalled Windows connection), then good. */
struct FlakyHttp final : HttpClient
{
    int cutAnswers = 0; // how many first GETs are cut short
    int calls = 0;
    juce::MemoryBlock body;
    HttpReply get (const juce::URL&) override
    {
        HttpReply r;
        r.status = 200;
        const bool cut = calls++ < cutAnswers;
        juce::MemoryBlock b (body.getData(), cut ? body.getSize() * 64 / 100 : body.getSize());
        r.body = std::make_unique<juce::MemoryInputStream> (b, true);
        return r;
    }
};

TEST_CASE ("a download cut short at 64% is retried and then kept (Windows stall, issue 5)", "[download]")
{
    FlakyHttp http;
    http.body = bytes (5000);
    TempDir t;
    DownloadProgress p;

    http.cutAnswers = 2; // two cuts, then a whole file: the third try wins
    CHECK (downloadKitFile (http, kAsset, 5000, shaOf (http.body), t.file(), p).error == DownloadError::None);
    CHECK (http.calls == 3);
    CHECK (t.file().getSize() == 5000);

    http.calls = 0;
    http.cutAnswers = 99; // never whole: gives up after 3 tries, with the reason, and no file
    t.file().deleteFile();
    CHECK (downloadKitFile (http, kAsset, 5000, shaOf (http.body), t.file(), p).error == DownloadError::Truncated);
    CHECK (http.calls == 3);
    CHECK (t.count() == 0);
}

TEST_CASE ("the online index is read as text, bounded", "[download]")
{
    FakeHttp http;
    http.answers[kCatalogOnlineUrl] = { 200, {}, juce::MemoryBlock ("<KitIndex/>", 11) };
    DownloadProgress p;
    juce::String text;
    CHECK (fetchCatalogText (http, text, p).error == DownloadError::None);
    CHECK (text == "<KitIndex/>");
    http.answers[kCatalogOnlineUrl].body = bytes (2 * 1024 * 1024);
    CHECK (fetchCatalogText (http, text, p).error == DownloadError::TooLarge);
}

// Hidden ([.]): touches the real network, so never in ctest. Run by hand:
// DrumPersonaUiTests "[.network]"
TEST_CASE ("the real GitHub: the online index reads, a kit downloads through the redirect and verifies", "[.network]")
{
    JuceHttpClient http;
    DownloadProgress p;
    juce::String text;
    const auto r = fetchCatalogText (http, text, p);
    INFO ("status " << r.status << " host " << r.host);
    REQUIRE (r.error == DownloadError::None);
    const auto cat = dp::readCatalog (text.toStdString());
    REQUIRE (cat.catalog.has_value());
    const dp::CatalogKit* smallest = nullptr;
    for (const auto& k : cat.catalog->kits)
        if (smallest == nullptr || k.size < smallest->size) smallest = &k;
    REQUIRE (smallest != nullptr);
    TempDir t;
    const auto d = downloadKitFile (http, juce::String (smallest->url), (juce::int64) smallest->size,
                                    juce::String (smallest->sha256), t.file(), p);
    INFO ("status " << d.status << " host " << d.host);
    CHECK (d.error == DownloadError::None);
    CHECK (t.file().getSize() == (juce::int64) smallest->size);
}
