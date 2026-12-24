#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Test of the Linux archive (tools/package/linux.sh): the archive holds both formats, and
# install.sh puts in only the formats you choose (--formats vst3,clap, both by default),
# leaves the other format as it was, refuses a format it does not know, and uninstall.sh
# removes whatever is there. It needs no Linux: the plug-ins are fake and HOME is a temp folder.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

art="$work/artefacts"
mkdir -p "$art/VST3/DrumPersona.vst3/Contents/x86_64-linux" "$art/CLAP"
echo vst3 > "$art/VST3/DrumPersona.vst3/Contents/x86_64-linux/DrumPersona.so"
echo clap > "$art/CLAP/DrumPersona.clap"

"$here/linux.sh" "$art" 9.9.9 "$work/out" > /dev/null
tarball="$(ls "$work"/out/DrumPersona-9.9.9-Linux-*.tar.gz)"
tar -C "$work" -xzf "$tarball"
pack="$(ls -d "$work"/DrumPersona-9.9.9-Linux-*/)"

# A fresh home for each case.
fresh() { rm -rf "$work/home"; mkdir -p "$work/home"; }
run() { HOME="$work/home" sh "$pack/$1" "${@:2}"; }
has_vst3() { [ -e "$work/home/.vst3/DrumPersona.vst3/Contents/x86_64-linux/DrumPersona.so" ]; }
has_clap() { [ -e "$work/home/.clap/DrumPersona.clap" ]; }

fresh
run install.sh > /dev/null
has_vst3 || fail "default: no VST3"
has_clap || fail "default: no CLAP"

fresh
run install.sh --formats vst3 > /dev/null
has_vst3 || fail "--formats vst3: no VST3"
! has_clap || fail "--formats vst3: a CLAP was installed"

fresh
run install.sh --formats=clap > /dev/null
has_clap || fail "--formats=clap: no CLAP"
! has_vst3 || fail "--formats=clap: a VST3 was installed"

fresh
run install.sh --formats vst3,clap > /dev/null
has_vst3 && has_clap || fail "--formats vst3,clap: one is missing"

# Installing one format leaves the other as it was.
fresh
run install.sh --formats vst3 > /dev/null
mkdir -p "$work/home/.clap"
echo "old clap" > "$work/home/.clap/DrumPersona.clap"
run install.sh --formats vst3 > /dev/null
[ "$(cat "$work/home/.clap/DrumPersona.clap")" = "old clap" ] || fail "installing the VST3 touched the CLAP"

# A format the installer does not know, or none: nothing is installed, and it says why.
fresh
if run install.sh --formats vst2 > /dev/null 2> "$work/err"; then fail "an unknown format was accepted"; fi
grep -q "vst2" "$work/err" || fail "the error does not name the format"
! has_vst3 && ! has_clap || fail "something was installed after an error"
if run install.sh --formats "" > /dev/null 2>&1; then fail "no format was accepted"; fi
if run install.sh --formats > /dev/null 2>&1; then fail "--formats without a value was accepted"; fi

# The uninstaller removes whichever is there, and leaves another vendor's plug-ins.
fresh
run install.sh --formats clap > /dev/null
mkdir -p "$work/home/.vst3/Other.vst3"
run uninstall.sh > /dev/null
! has_clap || fail "uninstall left the CLAP"
[ -d "$work/home/.vst3/Other.vst3" ] || fail "uninstall removed another vendor's plug-in"
run uninstall.sh > /dev/null || fail "a second uninstall failed"

echo "linux-install: ok"
