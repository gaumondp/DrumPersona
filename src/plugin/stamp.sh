#!/usr/bin/env bash
# Write the build-time stamp header (New York time). $1 = output header path.
# Run on every build by CMake so a plain rebuild refreshes the editor's stamp.
set -euo pipefail
out="$1"
stamp="$(TZ=America/New_York date '+%Y-%m-%d %H:%M:%S %Z')"
printf '#pragma once\n#define DP_BUILD_STAMP "build-%s"\n' "$stamp" > "$out"
