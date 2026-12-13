#!/usr/bin/env bash
# Build + install the DrumPersona JUCE plugin with a GUARANTEE that no stale or
# cached bundle survives. The flow:
#   1. uninstall EVERY DrumPersona* bundle from the user plugin folders,
#   2. reconfigure CMake so DP_BUILD_STAMP is refreshed to NOW,
#   3. build VST3 + CLAP + AU,
#   4. (JUCE COPY_PLUGIN_AFTER_BUILD reinstalls them),
#   5. print the stamp baked into the installed binary so you can confirm it
#      matches the one shown in the plugin UI.
#
# Usage: tools/build_plugin.sh            (from the repo root)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PLUG="$HOME/Library/Audio/Plug-Ins"

# A DAW that runs keeps the old plug-in loaded and may hold its files: close it first.
if pgrep -xq REAPER; then
    echo "REAPER is running: close it, then run this again." >&2
    exit 1
fi

echo "==> Uninstalling any existing DrumPersona bundles"
rm -rf "$PLUG/CLAP/"DrumPersona*.clap \
       "$PLUG/VST3/"DrumPersona*.vst3 \
       "$PLUG/Components/"DrumPersona*.component 2>/dev/null || true

echo "==> Reconfiguring (refreshes the build stamp)"
cd "$ROOT/src"
# A tree of its own (src/build-plugin): src/build is the tree of the tests (tools/ci_local.sh,
# Release like every tree: assertions are off), with another generator. Remove the stamp cache entry so string(TIMESTAMP)
# re-evaluates to now.
rm -f build-plugin/CMakeCache.txt 2>/dev/null || true
cmake -B build-plugin -G Ninja -DCMAKE_BUILD_TYPE=Release -DDP_BUILD_PLUGIN=ON -DDP_BUILD_TESTS=OFF >/dev/null

echo "==> Building VST3 + CLAP + AU"
cmake --build build-plugin --target DrumPersona_VST3 DrumPersona_CLAP DrumPersona_AU

echo "==> Installed bundles:"
ls -d "$PLUG/CLAP/"DrumPersona*.clap "$PLUG/VST3/"DrumPersona*.vst3 2>/dev/null || true

echo "==> Build stamp baked into the installed CLAP binary:"
strings "$PLUG/CLAP/DrumPersona.clap/Contents/MacOS/DrumPersona" 2>/dev/null \
    | grep -o 'build-[0-9-]* [0-9:]* [A-Z]\{2,4\}' | head -1 || echo "  (stamp not found)"

# Validate the VST3 with pluginval (tracktion's cross-platform validator) when
# it is installed. Skip with DP_SKIP_PLUGINVAL=1. A non-zero exit fails the
# whole script (set -e), so a regression in plugin conformance is caught here.
PV="/Applications/pluginval.app/Contents/MacOS/pluginval"
if [[ "${DP_SKIP_PLUGINVAL:-0}" != "1" && -x "$PV" ]]; then
    echo "==> Validating VST3 with pluginval (strictness 10)"
    "$PV" --strictness-level 10 --validate "$PLUG/VST3/DrumPersona.vst3"
    echo "==> pluginval: PASSED"
elif [[ "${DP_SKIP_PLUGINVAL:-0}" != "1" ]]; then
    echo "==> pluginval not found (brew install --cask pluginval) -- skipping validation"
fi

# Validate the AU with Apple's auval (ships with macOS). Same skip switch; a failure stops the script.
if [[ "${DP_SKIP_PLUGINVAL:-0}" != "1" ]] && command -v auval >/dev/null; then
    echo "==> Validating AU with auval"
    auval -v aumu Dprs Drpm | tail -4
    echo "==> auval: PASSED"
fi

echo "terminé"
