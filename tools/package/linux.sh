#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Build the Linux archive: the VST3 and CLAP plug-ins, an install.sh (it installs the formats you choose) and an
# uninstall.sh (see docs/FILES_AND_REMOVAL.md).
#
# Usage: tools/package/linux.sh <artefacts-dir> <version> <out-dir>
#   <artefacts-dir>  .../plugin/DrumPersona_artefacts/Release (holds VST3/ CLAP/)
# Output: <out-dir>/DrumPersona-<version>-Linux-<arch>.tar.gz
set -euo pipefail

if [[ $# -ne 3 ]]; then
    echo "usage: $0 <artefacts-dir> <version> <out-dir>" >&2
    exit 2
fi
ART="$1"
VER="$2"
OUT="$3"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"

[[ -d "$ART/VST3/DrumPersona.vst3" ]] || { echo "missing $ART/VST3/DrumPersona.vst3" >&2; exit 1; }
[[ -f "$ART/CLAP/DrumPersona.clap" ]] || { echo "missing $ART/CLAP/DrumPersona.clap" >&2; exit 1; }

arch="$(uname -m)"
name="DrumPersona-$VER-Linux-$arch"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
dir="$work/$name"
mkdir -p "$dir" "$OUT"
cp -R "$ART/VST3/DrumPersona.vst3" "$dir/DrumPersona.vst3"
cp "$ART/CLAP/DrumPersona.clap" "$dir/DrumPersona.clap"
cp "$ROOT/LICENSE" "$ROOT/LICENSE-AGPL-3.0" "$ROOT/NOTICE" "$dir/"

install -m 755 "$(dirname "$0")/linux-install.sh" "$dir/install.sh"
install -m 755 "$(dirname "$0")/linux-uninstall.sh" "$dir/uninstall.sh"

tar -C "$work" -czf "$OUT/$name.tar.gz" "$name"
echo "$OUT/$name.tar.gz"
