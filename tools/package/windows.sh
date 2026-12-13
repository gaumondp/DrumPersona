#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Build the Windows installer with NSIS (makensis must be on the PATH).
#
# Usage: tools/package/windows.sh <artefacts-dir> <version> <out-dir>
#   <artefacts-dir>  ...\plugin\DrumPersona_artefacts\Release (holds VST3\ CLAP\)
# Output: <out-dir>/DrumPersona-<version>-Windows-x64.exe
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
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
ART="$(cd "$ART" && pwd)"

# makensis wants Windows paths when it runs on Windows (Git Bash).
if command -v cygpath > /dev/null; then
    ART="$(cygpath -w "$ART")"
    ROOT_W="$(cygpath -w "$ROOT")"
    OUT_W="$(cygpath -w "$OUT")\\"
else
    ROOT_W="$ROOT"
    OUT_W="$OUT/"
fi

file="DrumPersona-$VER-Windows-x64.exe"
MSYS2_ARG_CONV_EXCL='*' makensis -V2 \
    "-DVERSION=$VER" "-DARTEFACTS=$ART" "-DREPO=$ROOT_W" "-DOUTFILE=$OUT_W$file" \
    "$ROOT_W/tools/package/windows.nsi"
echo "$OUT/$file"
