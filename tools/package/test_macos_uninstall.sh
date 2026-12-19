#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Test of tools/package/macos-uninstall.command on a fake disk (it needs no macOS):
# it removes the three plug-ins from the system and the user folders, keeps the
# user's data, removes itself, and a second run still succeeds.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

root="$work/disk"
home="$work/home"
plug="Library/Audio/Plug-Ins"
for d in "$root" "$home"; do
    for b in VST3/DrumPersona.vst3 CLAP/DrumPersona.clap Components/DrumPersona.component; do
        mkdir -p "$d/$plug/$(dirname "$b")"
        mkdir -p "$d/$plug/$b/Contents"
    done
done
# Another vendor's plug-in must stay.
mkdir -p "$root/$plug/VST3/Other.vst3"
mkdir -p "$home/Library/Application Support/DrumPersona"
echo mine > "$home/Library/Application Support/DrumPersona/my-drummer.xml"

folder="$root/Library/Application Support/DrumPersona"
mkdir -p "$folder"
script="$folder/Uninstall DrumPersona.command"
cp "$here/macos-uninstall.command" "$script"
chmod 755 "$script"

fail() { echo "FAIL: $*" >&2; exit 1; }

DP_ROOT="$root" DP_HOME="$home" "$script" > /dev/null

for d in "$root" "$home"; do
    for b in VST3/DrumPersona.vst3 CLAP/DrumPersona.clap Components/DrumPersona.component; do
        [[ ! -e "$d/$plug/$b" ]] || fail "$d/$plug/$b is still there"
    done
done
[[ -d "$root/$plug/VST3/Other.vst3" ]] || fail "another vendor's plug-in was removed"
[[ -f "$home/Library/Application Support/DrumPersona/my-drummer.xml" ]] || fail "the user's data was removed"
[[ ! -e "$script" ]] || fail "the uninstaller did not remove itself"
[[ ! -e "$folder" ]] || fail "its empty folder is still there"

# Nothing left to remove: a second run (from a fresh copy) still succeeds.
mkdir -p "$folder"
cp "$here/macos-uninstall.command" "$script"
chmod 755 "$script"
DP_ROOT="$root" DP_HOME="$home" "$script" > /dev/null || fail "second run failed"

echo "macos-uninstall: ok"
