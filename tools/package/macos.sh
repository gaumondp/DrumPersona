#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Build the macOS installer: one .pkg that puts the three plug-ins in the
# "all users" folders (/Library/Audio/Plug-Ins/...) and their uninstaller
# (macos-uninstall.command) in /Library/Application Support/DrumPersona/,
# see docs/FILES_AND_REMOVAL.md.
#
# Usage: tools/package/macos.sh <artefacts-dir> <version> <out-dir>
#   <artefacts-dir>  .../plugin/DrumPersona_artefacts/Release (holds VST3/ CLAP/ AU/)
# Output: <out-dir>/DrumPersona-<version>-macOS-universal.pkg
#
# The bundles are signed ad hoc (no Apple developer account: the installer is not
# notarized) and must hold both arm64 and x86_64.
set -euo pipefail

if [[ $# -ne 3 ]]; then
    echo "usage: $0 <artefacts-dir> <version> <out-dir>" >&2
    exit 2
fi
ART="$1"
VER="$2"
OUT="$3"

VST3="$ART/VST3/DrumPersona.vst3"
CLAP="$ART/CLAP/DrumPersona.clap"
AU="$ART/AU/DrumPersona.component"
for b in "$VST3" "$CLAP" "$AU"; do
    [[ -d "$b" ]] || { echo "missing bundle: $b" >&2; exit 1; }
done

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
stage="$work/root"
base="$stage/Library/Audio/Plug-Ins"
mkdir -p "$base/VST3" "$base/CLAP" "$base/Components" "$OUT"
ditto "$VST3" "$base/VST3/DrumPersona.vst3"
ditto "$CLAP" "$base/CLAP/DrumPersona.clap"
ditto "$AU" "$base/Components/DrumPersona.component"

# A .pkg cannot uninstall itself: ship the uninstaller with it (docs/FILES_AND_REMOVAL.md).
uninstall_dir="$stage/Library/Application Support/DrumPersona"
mkdir -p "$uninstall_dir"
install -m 755 "$(dirname "$0")/macos-uninstall.command" "$uninstall_dir/Uninstall DrumPersona.command"

for b in "$base/VST3/DrumPersona.vst3" "$base/CLAP/DrumPersona.clap" "$base/Components/DrumPersona.component"; do
    exe="$b/Contents/MacOS/DrumPersona"
    archs="$(lipo -archs "$exe")"
    case " $archs " in
        *" arm64 "*) ;;
        *) echo "$exe has no arm64 slice ($archs)" >&2; exit 1 ;;
    esac
    case " $archs " in
        *" x86_64 "*) ;;
        *) echo "$exe has no x86_64 slice ($archs)" >&2; exit 1 ;;
    esac
    codesign --force --deep --sign - "$b"
    codesign --verify --deep --strict "$b"
done

# Keep each bundle where the installer puts it (an update must not "relocate"
# onto an older copy found elsewhere on the disk), and always write the chosen
# version, even over a newer one.
plist="$work/components.plist"
pkgbuild --analyze --root "$stage" "$plist" > /dev/null
i=0
while /usr/libexec/PlistBuddy -c "Print :$i" "$plist" > /dev/null 2>&1; do
    /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$plist"
    /usr/libexec/PlistBuddy -c "Set :$i:BundleIsVersionChecked false" "$plist"
    i=$((i + 1))
done

pkg="$OUT/DrumPersona-$VER-macOS-universal.pkg"
pkgbuild --root "$stage" \
         --component-plist "$plist" \
         --identifier io.github.gaumondp.drumpersona \
         --version "$VER" \
         --install-location / \
         "$pkg"
echo "$pkg"
