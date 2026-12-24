#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Test of the macOS installer (tools/package/macos.sh) on fake plug-ins: the .pkg lets you choose the
# formats (VST3, CLAP, Audio Unit, each ticked by default), and each format is a package of its own that
# holds only its bundle; the uninstaller goes in a package that is always installed. macOS only.
set -euo pipefail

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "macos-pkg: skipped (not macOS)"
    exit 0
fi

here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

# Fake bundles: a universal executable (the installer refuses a bundle without both slices) and an Info.plist.
printf 'int main(void) { return 0; }\n' > "$work/main.c"
clang -arch arm64 -arch x86_64 -o "$work/DrumPersona" "$work/main.c"
art="$work/artefacts"
bundle() { # <dir> <type>
    mkdir -p "$1/Contents/MacOS"
    cp "$work/DrumPersona" "$1/Contents/MacOS/DrumPersona"
    cat > "$1/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>DrumPersona</string>
<key>CFBundleIdentifier</key><string>test.drumpersona.$2</string>
<key>CFBundlePackageType</key><string>BNDL</string>
<key>CFBundleVersion</key><string>1</string>
</dict></plist>
PLIST
}
bundle "$art/VST3/DrumPersona.vst3" vst3
bundle "$art/CLAP/DrumPersona.clap" clap
bundle "$art/AU/DrumPersona.component" au

"$here/macos.sh" "$art" 9.9.9 "$work/out" > /dev/null
pkg="$work/out/DrumPersona-9.9.9-macOS-universal.pkg"
[[ -f "$pkg" ]] || fail "no .pkg"
pkgutil --expand-full "$pkg" "$work/x"

# Which package holds which bundle.
holds() { # <package-dir> <relative path under Plug-Ins>
    [[ -e "$work/x/$1/Payload/Library/Audio/Plug-Ins/$2" ]]
}
holds_anything_else() { # <package-dir> <relative path it may hold>
    local found
    found="$(cd "$work/x/$1/Payload" && find . -type f -not -path "./Library/Audio/Plug-Ins/$2/*" -not -path "./Library/Application Support/DrumPersona/*" | head -1)"
    [[ -z "$found" ]]
}
holds drumpersona-vst3.pkg VST3/DrumPersona.vst3 || fail "the VST3 package has no VST3"
holds drumpersona-clap.pkg CLAP/DrumPersona.clap || fail "the CLAP package has no CLAP"
holds drumpersona-au.pkg Components/DrumPersona.component || fail "the Audio Unit package has no Audio Unit"
holds_anything_else drumpersona-vst3.pkg VST3 || fail "the VST3 package holds more than the VST3"
holds_anything_else drumpersona-clap.pkg CLAP || fail "the CLAP package holds more than the CLAP"
holds_anything_else drumpersona-au.pkg Components || fail "the Audio Unit package holds more than the Audio Unit"
[[ -f "$work/x/drumpersona-common.pkg/Payload/Library/Application Support/DrumPersona/Uninstall DrumPersona.command" ]] \
    || fail "the common package has no uninstaller"
[[ ! -e "$work/x/drumpersona-common.pkg/Payload/Library/Audio" ]] || fail "the common package holds a plug-in"

# The installer's choices: the three formats are shown and ticked; the uninstaller's package is not shown and is always installed.
dist="$work/x/Distribution"
[[ -f "$dist" ]] || fail "no Distribution file"
for id in vst3 clap au; do
    grep -q "<choice id=\"$id\"" "$dist" || fail "no choice $id"
    grep -A3 "<choice id=\"$id\"" "$dist" | grep -q 'start_selected="true"' || fail "choice $id is not ticked by default"
done
grep -A3 '<choice id="common"' "$dist" | grep -q 'visible="false"' || fail "the common package is shown"
grep -q 'customize="always"' "$dist" || fail "the installer does not offer the choice"
if grep -q 'enable_currentUserHome="true"' "$dist"; then fail "the installer offers a home-folder install it cannot do"; fi

# What the Installer itself reads from it. `installer` can hang for good when the system's installer
# service is stuck (a reboot clears it; the process can not even be killed): run it in the background
# into a file and give it 60 s, never wait on it.
installer -pkg "$pkg" -target / -showChoiceChangesXML > "$work/choices.xml" 2> /dev/null < /dev/null &
asked=$!
for _ in $(seq 60); do kill -0 "$asked" 2> /dev/null || break; sleep 1; done
if kill -0 "$asked" 2> /dev/null; then
    fail "installer did not answer in 60 s (the system's installer service is stuck: reboot, then run again)"
fi
choices="$(cat "$work/choices.xml")"
for id in vst3 clap au common; do
    grep -q "<string>$id</string>" <<< "$choices" || fail "the Installer does not list the choice $id"
done

# A plug-in's package keeps its place: an update must not relocate onto another copy of the bundle.
for p in vst3 clap au; do
    grep -q 'relocatable="false"' "$work/x/drumpersona-$p.pkg/PackageInfo" || fail "the $p package may be relocated"
done

echo "macos-pkg: ok"
