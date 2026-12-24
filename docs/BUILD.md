# Building DrumPersona

How to build and test DrumPersona: the pure-core unit tests (no JUCE,
fast) and the loadable plug-in bundles (CLAP/VST3). macOS is the primary
development platform; the core also builds on Windows and Linux in CI.

## Prerequisites

- **CMake** 3.22 or newer (`cmake --version`).
- A **C++17** compiler (Apple Clang / clang / MSVC).
- **git** on `PATH` — JUCE and Catch2 are fetched via CMake `FetchContent`.
- Nothing else for the pure core; the plug-in target pulls JUCE automatically.

The fetched sources are downloaded once into `~/.juce_cache` (`DP_FETCH_CACHE`,
set in the root `CMakeLists`) and shared by every build tree, so a second build
tree configures fast. Each tree builds them in its own folder: a Makefiles tree
and a Ninja tree, or a Debug and a Release one, never write over each other.

## Pure-core build + unit tests (what CI runs)

No JUCE, builds in seconds. This is the fast inner loop.

```sh
cmake -S src -B src/build -DDP_BUILD_TESTS=ON -DDP_BUILD_PLUGIN=OFF
cmake --build src/build
ctest --test-dir src/build --output-on-failure
```

The core modules (`dp_time`, `dp_model`, `dp_compose`, `dp_engine`, `dp_rt`)
have no audio/JUCE dependency and are tested on their own. The lints need only Python 3 (`tools/*_lint.py`).

## Build + install the plug-in bundles

Use the helper script — it is the ONLY supported way to build the plug-in,
because it guarantees no stale/cached bundle survives and bakes a visible build
stamp so you can confirm which binary you are testing:

```sh
tools/build_plugin.sh
```

It refuses to run while REAPER is open (a running DAW keeps the old plug-in
loaded). It builds in a Release tree of its own, `src/build-plugin`, so the
test tree `src/build` is left alone. It (1) uninstalls every existing `DrumPersona*` bundle, (2) reconfigures so the
build stamp refreshes to now, (3) builds VST3 + CLAP + AU, (4) reinstalls them (JUCE
`COPY_PLUGIN_AFTER_BUILD`), (5) prints the stamp baked into the installed binary,
and (6) validates the VST3 with `pluginval` at strictness 10 when it is
installed, then the AU with Apple's `auval` (skip both with `DP_SKIP_PLUGINVAL=1`).

Installed to the standard macOS folders:

```
~/Library/Audio/Plug-Ins/CLAP/DrumPersona.clap
~/Library/Audio/Plug-Ins/VST3/DrumPersona.vst3
~/Library/Audio/Plug-Ins/Components/DrumPersona.component   (AU)
```

A raw configure for the plug-in (if you need it without the script):

```sh
cmake -S src -B src/build -DDP_BUILD_PLUGIN=ON
cmake --build src/build --target DrumPersona_VST3 DrumPersona_CLAP DrumPersona_AU
```

Each built bundle is copied into those folders. `-DDP_INSTALL_PLUGIN=OFF`
builds without copying: `tools/ci_local.sh` builds `src/build` so, the
plug-in in it, and never replaces what a DAW has loaded.

## In-process UI tests

With the plug-in configured (`-DDP_BUILD_PLUGIN=ON`), `DrumPersonaUiTests`
instantiates the real processor and editor headlessly (Catch2, the pamplejuce
pattern) and checks what the user sees: menus in label order, no raw asset id
in any menu, per-part overrides storing ids, and the hover tooltip driven
through the window peer. `ctest` runs them too.

```sh
cmake --build src/build --target DrumPersonaUiTests
src/build/plugin/DrumPersonaUiTests            # or a tag: '[pickers]', '[tooltip]'
```

Set `DP_UI_SNAPSHOT_DIR=<dir>` to also write one PNG per right-panel tab
(`tab-1-Partsetup.png` …) for a visual review of the real rendered editor:

```sh
DP_UI_SNAPSHOT_DIR=/tmp/dp-ui src/build/plugin/DrumPersonaUiTests '[snapshot]'
```

User files go to a temp dir (`DP_DATA_DIR`), never your real library. The
tooltip test opens a small always-on-top window for about a second: macOS drops
mouse events at a point another window covers.

## Use it in Reaper (macOS)

1. **Options → Preferences → Plug-ins → VST → Re-scan** (or relaunch Reaper).
2. Insert **DrumPersona** (CLAP, VST3 or AU) on an instrument track.
3. Route its **MIDI output** to the track holding your drum sampler —
   DrumPersona emits MIDI in v1, it ships no sound.
4. The build stamp at the bottom of **Prefs...** is copyable (click it); confirm it
   matches the stamp `tools/build_plugin.sh` printed, so you are not testing a
   cached build.

## Build guarantees

- The audio thread never allocates, locks or throws. `pluginval` strictness 10 exercises this.
- The XML asset library (styles/personas/kits/bridges) is embedded into the binary via JUCE `BinaryData`, so the default library
  needs no files beside the bundle.

## Troubleshooting

- **CMake "generator does not match"** — a stale `CMakeCache.txt` from a
  different generator; delete the build dir's cache or use a fresh build dir.
- **The bundle builds but Reaper does not see it** — re-scan plug-ins, and make
  sure it is in the folder for the format you enabled.
- **First plug-in build is slow** — JUCE compiles once (minutes); incremental
  builds afterwards are fast. The pure-core build stays in seconds.

## Releasing

The installers are built by the `release` workflow, which never publishes.

1. Set the version in `src/CMakeLists.txt` (`project(DrumPersona VERSION x.y.z)`) and commit.
2. Push the tag `vx.y.z` (it must match). **Actions > release > Run workflow** builds the
   same files without a tag, as a dry run.
3. The run holds three installers and `SHA256SUMS.txt`: a macOS `.pkg` (universal), a
   Windows `.exe` (NSIS, x64) and a Linux `.tar.gz`. Download them, check them, then
   publish: `gh release create vx.y.z --notes-file notes.md <the four files>`.

Each installer lets you choose the formats (VST3, CLAP, and Audio Unit on macOS): see
`docs/FILES_AND_REMOVAL.md`. The scripts are in `tools/package/` (`macos.sh`, `windows.sh` with
`windows.nsi`, `linux.sh`); each takes `<artefacts-dir> <version> <out-dir>`. None of the installers
is signed or notarized.
