#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Build the macOS installer: one .pkg that asks which formats to install (VST3, CLAP, Audio Unit: each
# ticked, each a package of its own) and puts them in the "all users" folders (/Library/Audio/Plug-Ins/...).
# A fourth package, always installed and not shown, holds the uninstaller (macos-uninstall.command) in
# /Library/Application Support/DrumPersona/, see docs/FILES_AND_REMOVAL.md.
#
# Usage: tools/package/macos.sh <artefacts-dir> <version> <out-dir>
#   <artefacts-dir>  .../plugin/DrumPersona_artefacts/Release (holds VST3/ CLAP/ AU/)
# Output: <out-dir>/DrumPersona-<version>-macOS-universal.pkg
#
# From a script, the Installer takes the choices as a plist: `installer -pkg <pkg> -target /
# -showChoiceChangesXML` lists them (vst3, clap, au) and `-applyChoiceChangesXML <plist>` sets them.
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
ID="io.github.gaumondp.drumpersona"

VST3="$ART/VST3/DrumPersona.vst3"
CLAP="$ART/CLAP/DrumPersona.clap"
AU="$ART/AU/DrumPersona.component"
for b in "$VST3" "$CLAP" "$AU"; do
    [[ -d "$b" ]] || { echo "missing bundle: $b" >&2; exit 1; }
done

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
pkgs="$work/packages"
mkdir -p "$pkgs" "$OUT"

# One package: <name> <identifier> <root>. Each bundle stays where the installer puts it (an update
# must not "relocate" onto an older copy found elsewhere on the disk), and the chosen version is always
# written, even over a newer one.
component() {
    local name="$1" identifier="$2" root="$3" plist="$work/$1.plist" i=0
    pkgbuild --analyze --root "$root" "$plist" > /dev/null
    while /usr/libexec/PlistBuddy -c "Print :$i" "$plist" > /dev/null 2>&1; do
        /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$plist"
        /usr/libexec/PlistBuddy -c "Set :$i:BundleIsVersionChecked false" "$plist"
        i=$((i + 1))
    done
    pkgbuild --root "$root" --component-plist "$plist" --identifier "$identifier" --version "$VER" \
             --install-location / "$pkgs/drumpersona-$name.pkg"
}

# A format: <name> <identifier suffix> <bundle> <folder under Plug-Ins> <bundle name>. Checked for both
# slices (a universal installer), signed ad hoc, then packed alone.
format() {
    local name="$1" bundle="$2" folder="$3" file="$4"
    local root="$work/root-$name" dest="$work/root-$name/Library/Audio/Plug-Ins/$folder/$file"
    mkdir -p "$(dirname "$dest")"
    ditto "$bundle" "$dest"
    local exe="$dest/Contents/MacOS/DrumPersona" archs
    archs="$(lipo -archs "$exe")"
    case " $archs " in
        *" arm64 "*) ;;
        *) echo "$exe has no arm64 slice ($archs)" >&2; exit 1 ;;
    esac
    case " $archs " in
        *" x86_64 "*) ;;
        *) echo "$exe has no x86_64 slice ($archs)" >&2; exit 1 ;;
    esac
    codesign --force --deep --sign - "$dest"
    codesign --verify --deep --strict "$dest"
    component "$name" "$ID.$name" "$root"
}

format vst3 "$VST3" VST3 DrumPersona.vst3
format clap "$CLAP" CLAP DrumPersona.clap
format au "$AU" Components DrumPersona.component

# A .pkg cannot uninstall itself: ship the uninstaller with it (docs/FILES_AND_REMOVAL.md). It is in a package
# of its own, always installed, so the choice of formats never leaves it out.
common="$work/root-common"
mkdir -p "$common/Library/Application Support/DrumPersona"
install -m 755 "$(dirname "$0")/macos-uninstall.command" \
    "$common/Library/Application Support/DrumPersona/Uninstall DrumPersona.command"
component common "$ID" "$common"

# The installer's window: the three formats, ticked; the uninstaller's package is not shown.
dist="$work/Distribution.xml"
cat > "$dist" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>DrumPersona</title>
    <options customize="always" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <choices-outline>
        <line choice="vst3"/>
        <line choice="clap"/>
        <line choice="au"/>
        <line choice="common"/>
    </choices-outline>
    <choice id="vst3" title="VST3" description="The VST3 plug-in, for the hosts that read VST3." start_selected="true">
        <pkg-ref id="$ID.vst3"/>
    </choice>
    <choice id="clap" title="CLAP" description="The CLAP plug-in, for the hosts that read CLAP." start_selected="true">
        <pkg-ref id="$ID.clap"/>
    </choice>
    <choice id="au" title="Audio Unit" description="The Audio Unit, for Logic Pro and GarageBand." start_selected="true">
        <pkg-ref id="$ID.au"/>
    </choice>
    <choice id="common" visible="false" start_selected="true">
        <pkg-ref id="$ID"/>
    </choice>
    <pkg-ref id="$ID.vst3" version="$VER" onConclusion="none">drumpersona-vst3.pkg</pkg-ref>
    <pkg-ref id="$ID.clap" version="$VER" onConclusion="none">drumpersona-clap.pkg</pkg-ref>
    <pkg-ref id="$ID.au" version="$VER" onConclusion="none">drumpersona-au.pkg</pkg-ref>
    <pkg-ref id="$ID" version="$VER" onConclusion="none">drumpersona-common.pkg</pkg-ref>
</installer-gui-script>
XML

pkg="$OUT/DrumPersona-$VER-macOS-universal.pkg"
productbuild --distribution "$dist" --package-path "$pkgs" --version "$VER" "$pkg"
echo "$pkg"
