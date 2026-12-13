// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Robust user-file writes: atomic write, trash-on-overwrite, and the path/size
// guard rails for loading third-party presets.
// Pure std::filesystem, no JUCE -- dp_model stays UI/audio-free.

#include <cstddef>
#include <optional>
#include <string>

namespace dp
{

// Maximum accepted size of a single data file, in bytes (1 MiB). A larger file
// is refused before parsing so a malicious preset cannot exhaust memory.
inline constexpr std::size_t kMaxFileBytes = 1u << 20;

// Maximum accepted size of a MIDI file to import (5 MiB): a whole drum song is
// a few hundred KiB; anything far bigger is not a drum part.
inline constexpr std::size_t kMaxMidiBytes = 5u << 20;

// Move `target` into a timestamped "trash/<unix_ts>/" dir under `userRoot` (the data folder: one trash)
// instead of deleting it (restorable by hand). Returns the new path, or nullopt
// on error.
std::optional<std::string> trash (const std::string& userRoot, const std::string& target);

// The backup name for a file (append ".bak"), used before an overwrite.
std::string backupName (const std::string& fileName);

// Reject a relative path that escapes its root via "..", an absolute path, or a
// root/prefix component. True = safe to join onto a user root and stays inside.
bool isSafeRelative (const std::string& candidate) noexcept;

// A data file's byte length is within kMaxFileBytes.
bool withinSizeLimit (std::size_t len) noexcept;

} // namespace dp
