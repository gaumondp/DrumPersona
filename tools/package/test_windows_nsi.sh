#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Check of the Windows installer script (tools/package/windows.nsi) without Windows: it must compile with
# makensis, warnings counting as errors, from fake plug-ins; and it must offer the choice of the formats
# (a components page with one section for the VST3 and one for the CLAP, and /FORMATS=vst3,clap on the
# command line). What the installer does when it runs is tested on Windows by test_windows_installer.ps1.
# Skipped where makensis is not installed.
set -euo pipefail

if ! command -v makensis > /dev/null; then
    echo "windows-nsi: skipped (makensis is not installed)"
    exit 0
fi

here="$(cd "$(dirname "$0")" && pwd)"
nsi="$here/windows.nsi"
fail() { echo "FAIL: $*" >&2; exit 1; }

grep -q '!insertmacro MUI_PAGE_COMPONENTS' "$nsi" || fail "no components page"
grep -q '^Section "VST3"' "$nsi" || fail "no VST3 section"
grep -q '^Section "CLAP"' "$nsi" || fail "no CLAP section"
grep -q '/FORMATS=' "$nsi" || fail "no /FORMATS= option"
# The section before the formats makes the folder; the one after writes the uninstaller. Both hidden.
grep -q '^Section "-Folder"' "$nsi" || fail "no hidden section that chooses the folder"
grep -q '^Section "-Uninstaller"' "$nsi" || fail "no hidden section that writes the uninstaller"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/art/VST3/DrumPersona.vst3/Contents" "$work/art/CLAP"
echo vst3 > "$work/art/VST3/DrumPersona.vst3/Contents/DrumPersona.vst3"
echo clap > "$work/art/CLAP/DrumPersona.clap"
root="$(cd "$here/../.." && pwd)"
MSYS2_ARG_CONV_EXCL='*' makensis -V2 -WX "-DVERSION=9.9.9" "-DARTEFACTS=$work/art" "-DREPO=$root" \
    "-DOUTFILE=$work/out.exe" "$nsi" > "$work/log" 2>&1 || { cat "$work/log" >&2; fail "makensis failed"; }
[[ -s "$work/out.exe" ]] || fail "no installer"

echo "windows-nsi: ok"
