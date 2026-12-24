# tools/

Project scripts (not shipped in the plugin). Run from the repo root.

## ci_local.sh

The CI jobs this Mac can run, before a push: workflow guard, translation,
licence and manual lints, clang-format, clang-tidy (core and plugin), core tests.
`--full` adds the render and UI tests and pluginval; `--format` applies
clang-format. Needs Homebrew's `llvm`. The Linux, Windows and TSan jobs run only
on GitHub.

```
tools/ci_local.sh
```

## analyze_song_json.py

Judges the musical justness of a composed song. DrumPersona's editor has an
**MIDI and reports › Export analysis (JSON)...** menu item (`PluginProcessor::describeSongJson`)
that writes a structured dump of the whole song — per part the resolved
settings, per bar every event (tick, piece, limb, velocity, micro-timing, fill
flag). This script reads that dump and checks invariants.

```
python3 tools/analyze_song_json.py path/to/song.json --assets assets-xml
```

- **Hard checks** (exit non-zero = real bug): at most 4 limbs at any tick;
  `endCrash=0` means no crash anywhere in that part; every velocity in 1..127.
- **Soft checks** (reported, never fail): a "dead" kick variant (style declares
  several but only one shape appears); flat velocities (no accents landing). The
  average hits/bar is printed per part to eyeball, but is not asserted on.

It is the ear-free half of the feedback loop: the `.mid` export is for
listening, this is for measuring. The headless counterpart that needs no plugin
at all is `dp_render` (`src/dp_tools/`, see `docs/DEVELOPER_GUIDE.md`): it
writes the same JSON for any style x drummer, and its `--check` mode is the CI
gate for the hard invariants above and more. `dp_render --kit-file PATH` plays
through a kit XML outside the library (a SoundFont's own key map), and its
`--mid` then writes that kit's keys.

## variety_report.py

How differently one player plays across styles, or several players play one
style: renders each combination with `dp_render`, fingerprints how often each
piece strikes each position of the bar, and lists the most similar pairs
(cosine similarity, 1.0 = the same part). `--check MAX` exits 1 when a pair
reaches MAX; `--mid-dir DIR` writes a `.mid` per combination to listen to.

```
python3 tools/variety_report.py --percussionists --kit percussion
python3 tools/variety_report.py --drummer marge
python3 tools/variety_report.py --style mambo
```

## groove_stats.py

Measures how real drummers play a genre, from the [Groove MIDI Dataset](https://magenta.withgoogle.com/datasets/groove)
(Google LLC, CC BY 4.0): per piece, how often each cell of the bar is struck, the most
frequent kick/snare and hand bars, and how far the off-beats swing. A style's weights are
set from these numbers; nothing of the dataset is copied.

```
curl -LO https://storage.googleapis.com/magentadata/datasets/groove/groove-v1.0.0-midionly.zip
unzip groove-v1.0.0-midionly.zip
python3 tools/groove_stats.py groove reggae
python3 tools/groove_stats.py groove blues --triplet   # a 12-cell bar
```

A genre played by one or two drummers shows their habits: read it with the genre's own
definition. `variety_report.py --drummer marge --check 0.98` runs in the render tests: no
two styles may play the same part.

## midi_drum_report.py

Measures a folder of drum MIDI recordings before turning it into a drummer:
tempo / meter map, pieces (Superior Drummer 3 hi-hat articulations decoded),
notes per bar, bar-pattern repetition, velocity per piece, and timing vs the
16th grid with robust numbers that separate quantized takes, grace-note
figures and real feel. No dependency.

```
python3 tools/midi_drum_report.py <folder-or-file.mid>...
```

Its companion `dp_drummer_from_midi` (built with the plug-in,
`src/build/plugin/dp_drummer_from_midi --name <Name> <folder>`) runs the
plug-in's own "From MIDI…" analysis and writes the drummer XML. The whole
recipe is in `docs/DEVELOPER_GUIDE.md` ("A drummer from a folder of drum MIDI
recordings").

`dp_style_from_midi` (also built with the plug-in,
`src/build/plugin/dp_style_from_midi --name <Name> --family <Family> --out f.xml <file.mid>...`)
merges several recordings of one groove into a draft style (hit positions
only). Recipe: `docs/DEVELOPER_GUIDE.md` ("A style from a family of drum MIDI
recordings").

## i18n_lint.py

Translation lint (CI job `lints`, and the ctest `i18n_lint`): every string
the plug-in passes to `TRANS()` — plus the Fill dock schema, the Habits titles
and the Pocket shuffle choices, which reach `TRANS()` through a variable — has a
French and a Spanish line in `src/plugin/Source/Localisation.h`. Words that read
the same in every language are listed in its `SAME` set.

```
python3 tools/i18n_lint.py .
```

## licence_lint.py

Licence lint (CI job `lints`): every project under `src/*/third_party/`
has its upstream licence file, a copyright or SPDX line in each source file's
first 40 lines, and a line in `NOTICE`.

```
python3 tools/licence_lint.py .
python3 tools/licence_lint.py --self-test
```

## red_flags.py

Red flags (CI job `red-flags`, pull requests only): lists what in a change
deserves a line-by-line read: added network, process or file-deletion code,
build fetches, encoded blobs, binaries, files over 1 MB, and changes under
`.github/`, CMake and `tools/`. It annotates each flag; the job fails only for
a pull request from a fork. A flag says where to read first, not that the
change is wrong.

```
python3 tools/red_flags.py origin/main HEAD
python3 tools/red_flags.py --self-test
```

## manual_lint.py

Manual lint (CI job `lints`): `docs/MANUAL.md`'s sections are numbered
1, 2, 3... in reading order, its table of contents lists every one with a
working anchor, and every in-page link and "section N" reference points at a
section that exists. Add a section with the next number, list it in the table
of contents, and renumber what follows.

```
python3 tools/manual_lint.py .
python3 tools/manual_lint.py --self-test
```

## build_plugin.sh

Local plugin build helper.

## package/ (the installers)

`macos.sh`, `windows.sh` (with `windows.nsi`) and `linux.sh` each take
`<artefacts-dir> <version> <out-dir>` and build one installer: the macOS `.pkg`, the
Windows `.exe` and the Linux `.tar.gz`. The `release` workflow runs them (see
`docs/BUILD.md`, *Releasing*). `macos-uninstall.command` is the macOS uninstaller the
`.pkg` installs; `test_macos_uninstall.sh` tests it on a fake disk (it runs in the
`lints` CI job and in `ci_local.sh`). Each installer lets you choose the formats: the `.pkg` is one
package per format (VST3, CLAP, Audio Unit) and one for the uninstaller, `windows.nsi` has a
components page and `/FORMATS=vst3,clap`, `linux-install.sh` (the archive's `install.sh`) takes
`--formats vst3,clap`. Tests: `test_macos_pkg.sh` (macOS), `test_windows_nsi.sh` (compiles the NSIS
script, needs `makensis`), `test_linux_install.sh`, and `test_windows_installer.ps1`, which the
`release` workflow runs on Windows against the installer it has just built.

## make_brand_assets.py and brand_lint.py

`make_brand_assets.py` makes every logo and icon from the one source drawing
(`branding/source/logo-v1.jpeg`): the plug-in's header logo, the README logos, the icon tiles,
`DrumPersona.icns`, `DrumPersona.ico` and the Linux icon sizes. It needs Pillow, and macOS for the
`.icns`. `brand_lint.py` (CI job `lints`, and a ctest) checks that they are all there and
well formed, and that the old logos are gone. Details: `branding/README.md`.

```
python3 tools/make_brand_assets.py
python3 tools/brand_lint.py .
```

## dp_kit_build (src/plugin/tools/kit_build.cpp)

Builds a sampled kit for [drumpersona-kits](https://github.com/gaumondp/drumpersona-kits)
from a **recipe**: an XML file that names the recordings and how they play (which key, which
DrumPersona pad, velocity layers, round robins, level, choke groups). The format is described
at the top of `src/dp_synth/include/dp_synth/kit_recipe.hpp`. For each recording it:

- cuts the silence before the hit (1 ms kept) and after it (under -70 dB of its peak),
- fades its last 5 ms, so a recording cut while still sounding never clicks,
- sets its level: `rmsDb` puts every recording of a sound at the same level over its first
  50 ms (a round robin whose variants differ in loudness sounds like a mistake), then
  `gainDb` trims one; the peak never goes over -1 dBFS (the tool says when it held one),
- writes it as FLAC, 24 bits, at its own rate and channels.

Then it writes the kit as **SFZ** (`<folder>.sfz`, what DrumPersona imports), as a
**Decent Sampler** preset (`<folder>.dspreset`, the same mapping, round robins and chokes:
`tags` / `silencedByTags` / `silencingDecay`), and a `README.txt` of the recordings' author,
source and licence; zips the folder; and prints the archive's size, SHA-256 and the catalogue
`<Kit>` that installs it (a `Key` with its label for each percussion slot). Last, it loads the
kit as DrumPersona does (the same reader, the same hits) and lists what each key plays;
anything DrumPersona would not play makes it fail.

```
ninja -C <build> dp_kit_build
dp_kit_build recipe.xml --out out [--id <8 chars>] [--release <tag>]
```

`--id` keeps the kit's catalogue id across versions (a fresh one otherwise); `--release`
names the drumpersona-kits release the archive is uploaded to (default `<folder>-1.0`).

To add a kit: check the licence of every recording (CC0, CC BY, CC BY-SA, MIT, Apache-2.0 or
GPL; "royalty free" is not a licence to share the samples), write the recipe beside a script
that downloads the recordings, build, listen, then upload the `.zip` to a release and add the
`<Kit>` to `drumpersona-kits-index.xml` (and to `assets-xml/catalog/`, which must still pass
`readCatalog`).

### --pack: a kit already published as SFZ

A kit its author publishes as SFZ (its `.sfz` and samples) needs no recipe: it ships as it is.
`--pack` checks it and writes its catalogue entry:

```
dp_kit_build --pack <folder> --sfz <path of the .sfz in the folder> --name "<kit name>" --out out
             [--keys keys.json] [--labels labels.json] [--nature drums|percussion]
             [--id <8 chars>] [--release <tag>] [--archive <the author's .zip> | --trim <folder>]
```

- It loads the kit as DrumPersona does and lists, piece by piece, the key it plays, its
  velocity layers and round robins, the kit's keys no piece plays (what the kit's README
  lists as not played), every opcode DrumPersona does not play, the time the hits take to
  make and their memory (what choosing the kit costs in the plug-in).
- `--keys` maps the kit's keys to the General MIDI keys of DrumPersona's pieces:
  `{ "keys": { "69": 60 } }`. A value may be a list (`[42, 44]`) for a sound two pieces share,
  or `0` / `[]` for a sound no piece plays (reported, left out). A piece that shares its General
  MIDI key with another (Snare2 and SnareRimshot are both 40) is given by its name instead:
  `"38": "Snare2"`. A key the map does not name plays its own General MIDI piece. Percussion
  slots (hand drums, percussions) play only from the map. `--labels` names the pads:
  `{ "<General MIDI key>": "<pad name>" }`.
- `--trim <folder>` is for a kit whose samples start late or end on a click. It packs a copy,
  made in `<folder>`, instead of the author's files. Each sample a `.sfz` names loses the silence
  before its hit (1 ms kept) and after its sound, and its last 5 ms fade out. Its level, channels
  and rate stay as they are, and it is written as 24-bit FLAC (lossless). The `.sfz` files keep
  every byte but their `sample=` values (`OH\kick_1.wav` becomes `OH/kick_1.flac`); other files are
  copied; recordings no `.sfz` names are left out. It refuses a `.sfz` with `#include`, `#define`
  or `default_path`, whose samples it would miss. It prints how much silence it cut and how many
  samples ended loud. The kit's README must say the files are changed, and why.
- Without `--archive` it zips the folder **reproducibly**: entries sorted by path, all dated
  2000-01-01, so the same files always give the same SHA-256. With `--archive` the author's own
  `.zip` is uploaded unchanged, after checking that every entry is under the folder and that it
  unpacks as the Kit Library unpacks it.
- The zip's name is the **release asset name**: letters, digits, `.`, `-` and `_` only (a space
  becomes `-`), because GitHub renames other characters on upload and the catalogue URL would
  no longer match. The folder inside keeps its name.
- It prints the archive's size and SHA-256 and the `<Kit format="sfz" sfz="..." pieces="...">`
  entry (`pieces`: the pieces the kit plays, as measured, which the drummers' kit suggestions
  weigh; the recipe mode writes it too; add `families="..."` by hand), with a
  `Key` for each piece moved off its General MIDI key (`none="true"` when the key plays another
  piece of this kit).

Pack scripts and key maps for the published kits live in the drumpersona-kits
repository (`pack_sfz_kits.sh`, the `sfz-keys*.json` of each collection). To check a packed kit
end-to-end, as the plug-in installs it, run the hidden UI test with the archive and the index:

```
DP_SFZ_KIT_ZIP=out/Kit.zip DP_SFZ_KIT_INDEX=drumpersona-kits-index.xml DP_SFZ_KIT_ID=<id> \
    <build>/plugin/DrumPersonaUiTests "[.sfz-file]"
```
