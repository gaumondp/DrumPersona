# AGENTS.md — DrumPersona

Operating contract for any AI agent or contributor working in this repository.

> **CRITICAL: Always read the JUCE documentation and source
> (`~/.juce_cache/juce-src/modules/...`) before coding or thinking about a
> hack.** Find how JUCE does it, then follow it (hard rule 5).

> DrumPersona is written in **C++ with JUCE** under `src/` (CMake, CLAP + VST3
> + AU). Shipped presets and assets are **XML on disk** (`assets-xml/`).

## What this is

DrumPersona is a **rule-based drum performance engine** shipped as a CLAP/VST3
(and AU) instrument plug-in, written in **C++ with JUCE**, designed to never crash the audio thread. Each pad of a kit can **play an
internal synthesized sound, emit MIDI, or both** (the mixer's Int / MIDI
switches); a pad with no internal sound is MIDI only, routed to an external
sampler. The internal sounds are FM (DX7-compatible) or a SoundFont the user
imports: no sample ships. A shipped DX7 bank or SoundFont needs an explicit open
licence from its author.

## Product decisions (v1)

- **No network access without a click.** The only network code is the kit
  library (`KitDownloader.h`, `KitLibrary.h`, `KitLibraryWindow.h`): nothing at
  start-up, project load, window opening or in the background; only *Check for
  new kits* and *Install selected*, HTTPS to GitHub hosts only, each redirect
  checked, every file size- and SHA-256-verified. The network is the
  `HttpClient` interface: tests use a fake, ctest never touches the network
  (the real one is the hidden `[.network]` test). The catalogue is
  `drumpersona-kits-index.xml` of `github.com/gaumondp/drumpersona-kits`; a copy
  ships in `assets-xml/catalog/` and must pass `readCatalog` (a test fails
  otherwise).
- **Drums and percussion in one instance: two layers.** A `Layer`
  (`src/plugin/Source/ProcessorLayer.h`) holds what one player owns: persona,
  kit, MIDI map and channel (drums 10, percussion 11), worker, SoundBoard, pad
  mix. Shared: the parts, the style (its grid), tempo, triggers. The percussion
  composes `dp::percussionView` (each part's `Part::percussion`; a part where it
  rests plays the Soundless persona). Its worker is made once and never
  replaced (an empty layer plays Soundless). Its Power is linked to the drums'
  by default (plus an offset); the parameters `percPower`, `percDensity`,
  `percTiming`, `percPowerMin/Max`, `drumsMute`, `percMute` always exist. The
  UI's kit, pad and mixer calls act on the edited layer (the one the dock follows).
- **Percussion slots, not one piece per instrument.** After the 36 drum pieces
  (their ordinals never move), `dp::Piece` has 4 hand drums x 4 sounds and 8
  percussions x 2 (`isSlotPiece`, `handDrumOf`, `percOf`); a kit says what plays
  each (its pad `label`). Piece masks are 128 bits (`dp_model/piece_mask.hpp`,
  lock-free). The stand-in chain and the General MIDI fallback live in
  `substitutePiece`. The UI shows the slots' pads only with *Show percussion*.
- **Asset identity is a short unique id, never the file name.** Every asset
  (style, persona, kit, bridge) is identified by its internal `id` attribute — a
  **short UUID** (8 chars, Crockford base32, e.g. `k7m2p9x4`), unique and
  private. The **file name stays human-readable** (`marge.xml`, used by CMake
  embedding and on-disk organisation) but is NOT the identity: the app keys
  everything (pickers, project save/restore, override resolution) off the
  internal `id`, never off the file stem. Shipped assets have their id **frozen
  in the XML** — `marge` keeps the same uuid on every install forever.
  DrumPersona **generates a fresh uuid** when a user creates or imports an asset,
  so two users can exchange asset files without id collisions. A saved project
  that cannot find a referenced id must be revised (pre-v1: breaking the id
  scheme is accepted; there are no users yet). Ids are never shown to the user —
  the pickers display `displayName`.
- **Time signature follows the DAW, not DrumPersona.** v1 is **not** independent
  of the host for meter: the composed bar uses the signature the host reports at
  that position (`juce::AudioPlayHead` time signature), not a signature stored
  per part. There is deliberately **no per-part time-signature override** in v1.
    A part's *phrase over the bar* (`Part::phrase`) is not one: the bar keeps the
    host's meter and length; only the groove runs a figure of another meter across
    the bars (on the same playback grid), realigning at their least common multiple.
  - **Every style plays in every supported meter** (x/2 and x/4 up to 16 beats,
    x/8 and x/16 up to 32: `meterIsSupported`). A style declaring the host meter
    (`supportedTimeSignatures`) composes its own lanes; any other is **re-laid
    on the host bar by role** (`dp_compose/meter_fit`): which group of the bar
    (`meterGrouping`), where in the group, where in the pulse. Never silence,
    never a desync, never a 4/4 groove crammed into 7/8.
  - A **neutral sober grid** (kick, snare, hats on the grouping's strong ticks)
    is only the last resort for a meter outside `meterIsSupported`.
  - `dp_render --require-groove` locks it: in a foreign meter a style keeps the
    fills, snare and moving kick it has at home.
  - The **drummer** never imposes the signature: `preferredTimeSignatures` is a
    preference, not a constraint. "Marge in 7/8" plays the style in 7/8, it is
    not refused.

## Hard rules

1. **No third-party material.** No code, presets or samples from elsewhere
   except under `src/*/third_party/` (see `NOTICE`). Real artist, band and song
   names never appear in shipped assets: personas are first-name-only, styles
   are genre/technique names.
2. **Never crash the audio thread.** No allocation, no locking, no exceptions on
   the audio path. The worker composes bars off-thread; `processBlock` only
   reads a pre-composed, lock-free bar cache and publishes via atomics.
3. **TDD, test first.** For each unit: write the XML/fixture → a red Catch2 test
   → then the implementation until green. Tests precede code. Pure logic lives
   in `dp_model` / `dp_compose` / `dp_time` / `dp_engine` and is tested without
   JUCE; the plugin layer is validated with `pluginval`.
4. **English only** in the repo (code, comments, Markdown).
5. **Never guess: read the references first.** Before writing any behaviour,
   read:
   - **JUCE** — the real JUCE source for any widget/class you touch
     (`~/.juce_cache/juce-src/modules/...`): e.g. `juce_TabbedComponent`,
     `juce_Viewport`, `juce_PropertyPanel`, the colour ids, the documented
     layout contracts. Do NOT invent an API or a layout trick; find how JUCE
     does it and follow it. Guessing a JUCE pattern then patching it is the most
     expensive mistake on this project.
   - **The existing C++ code in `src/`** — match its patterns and layering.

## Layout — the C++ product (`src/`)

- `src/dp_time` (L0) — tempo, time signature, tick grid, `BeatGrouping`.
- `src/dp_model` (L1) — Style/Persona/Kit/Bridge defs, Song/Part/Bar,
  `FillDials`/`PartPocket`, XML load/save, SongStructure (de)serialization.
- `src/dp_compose` (L2) — the composition core: grooves, feel, playability, odd
  meters (`grid`), fills. No audio/JUCE dependency; pure-C++ Catch2 tests.
- `src/dp_engine` (L3) — Kit→Bridge GM mapping, Standard MIDI File read/write
  (`smf`), `styleFromMidi` import.
- `src/dp_rt` (L4) — realtime plumbing: the lock-free compose worker + bar cache.
  No JUCE, no `unsafe`-equivalent tricks on the audio path.
- `src/dp_synth` — the internal sound: the FM engine (a DX7-compatible
  6-operator voice on the vendored msfa core, as Dexed), DX7 `.syx` reading
  (`fm_sysex`), SoundFont 2 kits (`soundfont`: TinySoundFont renders each hit
  off the audio thread, a `SampleEngine` plays it back), the voices and the
  `SoundBoard` (voices at 48 kHz resampled to the host, pad mix, reverb, main
  bus), patch editing, and `sound_measure` (the numbers the shipped-sound tests
  hold each sound to). Only FM and imported SoundFonts: each is checkable 1:1
  against its reference (a DX7 sysex, the file's own samples), where a
  synthesized acoustic or analog model has none. Pure C++, no JUCE. Patches are
  XML in `assets-xml/patches/`.
- `src/plugin` — the JUCE plugin: `PluginProcessor` (audio `processBlock`, host
  sync, APVTS, asset library, per-part setters, `.mid` import/export), and the
  editor (`PluginEditor` + `PartRow`, `PartSetupDock`/`PocketDock`/`FillDock`
  tabs, and windows of their own: the Bar Lab `BarLab.h`, the Outputs, the kit
  library, the sound editor, the rhythm visualizer). This is the only layer that
  includes JUCE.
- `assets-xml/` — the shipped library (styles, personas, kits, bridges, patches) as XML.
- `src/CMakeLists.txt` — the build; artefacts CLAP + VST3 + AU.

- `tools/` — dev scripts: the song-JSON
  analyser, the plugin build helper, `midi_drum_report.py` (measure drum MIDI
  recordings). With `src/plugin/tools/dp_drummer_from_midi` (the plugin's
  "From MIDI…" analysis, headless) it is THE way to build a drummer from a
  folder of MIDI files — reuse them, follow the recipe in
  `docs/DEVELOPER_GUIDE.md` ("A drummer from a folder of drum MIDI recordings").
  See `tools/README.md`.

## Platform

**macOS is the primary development platform** (iteration, local tests, Reaper on
macOS). Windows is a first-class *product* target, validated in CI.
Write portable code: `juce::File` / `std::filesystem`, no hard-coded separators,
resolve standard locations per platform.

## Before you commit

These gates must be green — read the real output, never commit on a build
that hides warnings:

- Build: `cmake --build src/build` (CLAP for iteration; VST3 for a pluginval
  pass). CLAP-only is the fast iteration path.
- Tests, sized to the change. The suite has three ctest labels:
  `core` (the pure C++ modules, ~460 tests, ~4 s with `-j8`), `render`
  (`dp_render` invariants over the whole library, ~13 s with `-j8`) and `ui`
  (the JUCE plug-in and editor, ~130 tests, ~70 s, **serial only**: they share
  the message loop and real timers, and flake under `-j`).
  - Every commit: the tests of what you touched (run the test binary with its
    Catch2 tag or name, e.g. `src/build/plugin/DrumPersonaUiTests "[kitlib]"`)
    plus `ctest -j8 -L core` in `src/build`.
  - The composer, a style, a drummer or a kit asset changed: add
    `ctest -j8 -L render`.
  - The editor or the processor changed: add the touched `[tags]` of
    `DrumPersonaUiTests`; the whole `ctest -L ui` only at the end of a task.
  - The full suite (`ctest -j8 -LE ui && ctest -L ui`) and pluginval at the end
    of a task or before a push, not after each small step.
- **Before a push**: `tools/ci_local.sh` — the CI jobs this Mac can run
  (workflow guard, the lints, clang-format, clang-tidy, core tests), about
  a minute once built; `--full` adds render, UI and pluginval, `--format` fixes
  the layout. The Linux, Windows and TSan jobs run only on GitHub: keep code
  portable (include what you use: GCC needs `<algorithm>` for `std::find`;
  MSVC refuses `#warning` and flags that override each other).
- Plugin sanity: `pluginval --strictness-level 10 --validate <the .vst3>`
  (`tools/build_plugin.sh` builds, installs and runs it), at the end of a task.
- Translation lint: `python3 tools/i18n_lint.py .` (also a ctest) — every
  `TRANS()` string has a French and a Spanish line in `Localisation.h`.
- Licence lint: `python3 tools/licence_lint.py .` — every folder under
  `src/*/third_party/` has its licence file, copyright headers and a line in
  `NOTICE`.

Source code we write is dual-licensed `Apache-2.0 OR MIT`; contributions are
inbound=outbound, no separate CLA. Plug-in binaries contain JUCE and are
distributed under the AGPLv3 (`LICENSE-AGPL-3.0`). Fully open source, never sold:
never use the commercial JUCE licence.

**Reusing other people's code.** Free code may be copied in when its licence is
MIT, Apache-2.0, GPL-2.0-or-later or GPL-3.0 (they combine with the AGPLv3 binary;
GPL-2.0-only does not). It goes under `src/<module>/third_party/<project>/` with
the upstream licence file and copyright headers kept, and a line in `NOTICE`.
Code only, never assets (samples, tables, binary SDKs). Read the licence header of
every file you copy, not just the project's LICENSE file.
