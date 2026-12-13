#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Build the Linux archive: the VST3 and CLAP plug-ins, an install.sh and an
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

cat > "$dir/install.sh" <<'EOF'
#!/bin/sh
# Install DrumPersona for you only (default) or system-wide (--system, run as root).
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
if [ "${1:-}" = "--system" ]; then
    vst3=/usr/lib/vst3
    clap=/usr/lib/clap
else
    vst3="$HOME/.vst3"
    clap="$HOME/.clap"
fi
mkdir -p "$vst3" "$clap"
rm -rf "$vst3/DrumPersona.vst3"
cp -R "$here/DrumPersona.vst3" "$vst3/DrumPersona.vst3"
cp "$here/DrumPersona.clap" "$clap/DrumPersona.clap"
echo "Installed in $vst3 and $clap. Rescan plug-ins in your DAW."
EOF

cat > "$dir/uninstall.sh" <<'EOF'
#!/bin/sh
# Remove what install.sh wrote (same option). Your data folder is left alone.
set -eu
if [ "${1:-}" = "--system" ]; then
    vst3=/usr/lib/vst3
    clap=/usr/lib/clap
else
    vst3="$HOME/.vst3"
    clap="$HOME/.clap"
fi
rm -rf "$vst3/DrumPersona.vst3" "$clap/DrumPersona.clap"
echo "Removed. Your data is in ${XDG_DATA_HOME:-$HOME/.local/share}/DrumPersona (kept)."
EOF
chmod 755 "$dir/install.sh" "$dir/uninstall.sh"

tar -C "$work" -czf "$OUT/$name.tar.gz" "$name"
echo "$OUT/$name.tar.gz"
