# Attribution

DrumPersona is an independent implementation, written from general drumming
knowledge and the sources listed here. It ships no third-party samples, presets
or proprietary assets. Third-party **source code** lives only in
`src/<module>/third_party/<project>/`, with its own licence file and copyright
headers, and is listed in `NOTICE` (`tools/licence_lint.py` checks this).

## Measured from real drumming

**Groove MIDI Dataset** (Google LLC,
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/),
<https://magenta.withgoogle.com/datasets/groove>). `tools/groove_stats.py`
measures hit positions and off-beat swing; several styles carry weights set from
those numbers. No file of the dataset is copied or shipped.

**Wikimedia Commons drum patterns** (category *MIDI files of drum patterns*,
public domain). Some styles take the places of their kick and snare from these
generic patterns (the d-beat, the gallop, the double-time and half-time rock
beats). No file is shipped.

## Textures

The surface texture shipped in `src/plugin/Resources/surfaces/` come from
[ambientCG](https://ambientcg.com), licensed under the Creative Commons CC0 1.0
Universal License (no credit required; given anyway):

- `surface-imperfections.jpg`: the Color map of
  [Surface Imperfections 003](https://ambientcg.com/a/SurfaceImperfections003).

## Standards

General MIDI Percussion note numbers (35–81, channel 10) are an open standard.
Drum rudiment and musical genre names are generic terms.

## Downloadable kits

Kits installed from the Kit library are separate downloads. Each keeps its own
licence, shown in the Kit library window.

## Logo

The logo (`branding/source/logo-v1.jpeg`) was conceived by Patrick Gaumond with
the help of Google Gemini, an AI image generator. The icons and logos derived
from it are made by `tools/make_brand_assets.py`.

## Dependencies

Fetched at configure time by CMake `FetchContent` (pinned versions in
`src/CMakeLists.txt` and `src/plugin/CMakeLists.txt`):

| Dependency | Role | License (as used here) |
|---|---|---|
| **JUCE** 8.0.15 | plug-in framework, formats, UI | AGPLv3 (JUCE is dual AGPLv3 / commercial; this project uses the AGPLv3) |
| VST3 SDK 3.8 (in JUCE) | VST3 format | MIT |
| **clap-juce-extensions** | CLAP wrapper | MIT |
| **Catch2** v3.7.1 | unit tests | BSL-1.0 |

JUCE bundles further permissively licensed components; see its `LICENSE.md`.

The **source code** is `Apache-2.0 OR MIT`. A compiled plug-in **binary** also
contains JUCE and is distributed under the **AGPLv3** (`LICENSE-AGPL-3.0`); this
repository is its complete corresponding source.
