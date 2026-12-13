// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_model/robust.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

using namespace dp;
namespace fs = std::filesystem;

namespace
{
fs::path scratch (const char* tag)
{
    fs::path dir = fs::temp_directory_path() / (std::string ("dp-robust-") + tag);
    fs::create_directories (dir);
    return dir;
}
std::string slurp (const fs::path& p)
{
    std::ifstream f (p, std::ios::binary);
    return std::string (std::istreambuf_iterator<char> (f), {});
}
} // namespace

TEST_CASE ("trash moves a file into a timestamped dir instead of deleting", "[robust]")
{
    auto dir = scratch ("trash");
    auto root = dir / "user";
    fs::create_directories (root);
    auto f = root / "doomed.xml";
    std::ofstream (f) << "keep me";
    const auto moved = trash (root.string(), f.string());
    REQUIRE (moved.has_value());
    REQUIRE_FALSE (fs::exists (f));
    REQUIRE (slurp (*moved) == "keep me");
    fs::remove_all (dir);
}

TEST_CASE ("isSafeRelative rejects escapes, withinSizeLimit bounds parsing", "[robust]")
{
    REQUIRE (isSafeRelative ("styles/my_style.xml"));
    REQUIRE (isSafeRelative ("./a/b.xml"));
    REQUIRE_FALSE (isSafeRelative ("../escape.xml"));
    REQUIRE_FALSE (isSafeRelative ("/abs/path.xml"));
    REQUIRE_FALSE (isSafeRelative ("a/../../b.xml"));

    REQUIRE (withinSizeLimit (1024));
    REQUIRE (withinSizeLimit (kMaxFileBytes));
    REQUIRE_FALSE (withinSizeLimit (kMaxFileBytes + 1));

    REQUIRE (backupName ("persona.xml") == "persona.xml.bak");
}

TEST_CASE ("a user folder with accents is written where its UTF-8 name says", "[robust]")
{
    // The plug-in hands UTF-8 paths (JUCE). On Windows a plain fs::path would read
    // them in the ANSI code page and write to a "RenÃ©" folder instead.
    const auto root = fs::temp_directory_path() / fs::u8path (u8"dp_robust_Ren\u00e9_\u00f1");
    fs::remove_all (root);
    const std::string target = root.u8string() + "/kits/k.xml";
    fs::create_directories (fs::u8path (target).parent_path());
    std::ofstream (fs::u8path (target)) << "<KitDef/>";
    CHECK (fs::exists (fs::u8path (target)));
    const auto moved = trash (root.u8string(), target);
    REQUIRE (moved.has_value());
    CHECK (fs::exists (fs::u8path (*moved)));
    CHECK (moved->find (u8"Ren\u00e9") != std::string::npos);
    fs::remove_all (root);
}
