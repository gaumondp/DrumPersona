// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/robust.hpp"

#include <cctype>
#include <chrono>
#include <filesystem>
#include <system_error>

namespace dp
{
namespace fs = std::filesystem;

namespace
{
// Our strings are UTF-8 (JUCE's toStdString). fs::path(std::string) reads
// them in the Windows ANSI code page, so an accented user folder (René)
// would become another folder: build and print paths as UTF-8.
fs::path utf8Path (const std::string& s) { return fs::u8path (s); }
} // namespace

std::optional<std::string> trash (const std::string& userRoot, const std::string& target)
{
    std::error_code ec;
    const fs::path t = utf8Path (target);
    if (t.filename().empty()) return std::nullopt;
    const auto ts =
        std::chrono::duration_cast<std::chrono::seconds> (std::chrono::system_clock::now().time_since_epoch()).count();
    const fs::path trashDir = utf8Path (userRoot) / "trash" / std::to_string (ts);
    fs::create_directories (trashDir, ec);
    if (ec) return std::nullopt;
    const fs::path dest = trashDir / t.filename();
    fs::rename (t, dest, ec);
    if (ec) return std::nullopt;
    return dest.u8string();
}

std::string backupName (const std::string& fileName) { return fileName + ".bak"; }

bool isSafeRelative (const std::string& candidate) noexcept
{
    // Reject absolute paths the SAME way on every OS. std::filesystem judges
    // "absolute" per platform: on Windows a leading-slash path like
    // "/abs/x.xml" or a drive prefix "C:x" is NOT is_absolute(), so it would
    // slip through. Check the raw string first, then the portable cases.
    if (! candidate.empty() && (candidate.front() == '/' || candidate.front() == '\\'))
        return false;                          // POSIX root or Windows root-relative
    if (candidate.size() >= 2 && std::isalpha ((unsigned char) candidate[0]) && candidate[1] == ':')
        return false;                          // Windows drive prefix (C:..., C:\...)
    const fs::path p (candidate);
    if (p.is_absolute()) return false;
    if (p.has_root_name() || p.has_root_directory()) return false; // UNC, \\server, etc.
    for (const auto& comp : p)
    {
        const auto s = comp.string();
        if (s == "..") return false;          // ParentDir escapes
        // "." (CurDir) and normal names are fine. An empty trailing component
        // (trailing slash) is harmless.
    }
    return true;
}

bool withinSizeLimit (std::size_t len) noexcept { return len <= kMaxFileBytes; }

} // namespace dp
