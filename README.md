# DrumPersona

<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo-dark.png">
    <img src="docs/images/logo.png" alt="DrumPersona logo" width="80">
  </picture>
</div>

<p align="center">
  <a href="https://github.com/gaumondp/DrumPersona/actions/workflows/ci.yml"><img alt="CI" src="https://img.shields.io/github/actions/workflow/status/gaumondp/DrumPersona/ci.yml?branch=main&label=CI%20%26%20tests"></a>
  <a href="https://github.com/gaumondp/DrumPersona/security/code-scanning"><img alt="CodeQL" src="https://img.shields.io/badge/CodeQL-enabled-blue"></a>
  <a href="https://github.com/gaumondp/DrumPersona/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/gaumondp/DrumPersona?display_name=tag"></a>
  <a href="https://github.com/gaumondp/DrumPersona/releases"><img alt="Downloads" src="https://img.shields.io/github/downloads/gaumondp/DrumPersona/total"></a>
  <a href="https://github.com/gaumondp/DrumPersona/stargazers"><img alt="Stars" src="https://img.shields.io/github/stars/gaumondp/DrumPersona?style=flat"></a>
  <a href="https://github.com/gaumondp/DrumPersona/issues"><img alt="Issues" src="https://img.shields.io/github/issues/gaumondp/DrumPersona"></a>
  <a href="https://github.com/gaumondp/DrumPersona/commits/main"><img alt="Last commit" src="https://img.shields.io/github/last-commit/gaumondp/DrumPersona"></a>
  <a href="#license"><img alt="License" src="https://img.shields.io/badge/license-Apache--2.0%20OR%20MIT-blue"></a>
  <img alt="Platforms" src="https://img.shields.io/badge/platforms-macOS%20%7C%20Windows%20%7C%20Linux-lightgrey">
  <img alt="Formats" src="https://img.shields.io/badge/formats-CLAP%20%7C%20VST3%20%7C%20AU-lightgrey">
</p>

A rule-based drum performance engine, shipped as a CLAP / VST3 / AU instrument
plug-in that a DAW (digital audio workstation, such as REAPER) loads on a track. It
generates expressive, non-looping drum performances from **styles** (what a genre
plays) and **personas** (how a drummer plays it). It **emits MIDI** (the notes) that
you route to the sampler of your choice, and four kits also play an internal FM
(frequency modulation) sound, a DX7-compatible engine, the core of Dexed, with the
import of DX7 sound banks (`.syx`) and of SoundFont and SFZ drum kits (`.sf2`,
`.sfz`).

**No samples shipped**: DrumPersona is the drummer, not the drum kit. For an
acoustic sound, import a SoundFont you have or play it through a drum
instrument you already own (any General-MIDI kit). If you want a tool that
*composes* drums for your own sampler, this is for you; if you want a one-click
sampled kit, this is not it (yet).

## Table of contents

- [Features](#features)
- [Download](#download)
- [This is free, open software](#this-is-free-open-software)
- [License](#license)
- [No warranty](#no-warranty)
- [Getting started](#getting-started)
- [Documentation](#documentation)

## Features

- **89 styles** in 13 families:
  - **Rock by era**: 50s-60s, 70s, 80s & New Wave, 90s-today (post-punk, synth
    pop, hardcore, pop-punk, grunge, indie…);
  - **Metal** (gallop, thrash, groove, djent…) and **Prog** (odd meters: 5/4,
    7/8, 9/8, 11/8…);
  - **Polyrhythms**: 3 over 4, 4 over 3, hemiola, the Afro 12/8 bell (their
    own guide: [`docs/POLYRHYTHMS.md`](docs/POLYRHYTHMS.md));
  - **Blues & Roots**, **Soul, Funk & Gospel**, **Jazz & Fusion**, **Latin &
    Brazilian**, **Caribbean & African**, **Electronic & Hip-Hop**.
- **41 personas**: 34 drummers, from a dead-steady machine (Grid) to a wild one
  (Wilde) and playing-school personas, plus **7 percussionists** (Afro-Cuban
  Percu, Brazilian Bia, Middle-Eastern Nour, flamenco Spanol, the tabla player
  Ravik, and two manners for any percussion style, Mira and Teo) who play beside
  the drummer in the same instance, on their own layer, kit and MIDI channel.
- **11 percussion styles** (son, samba and bossa, maqsum, tabla thekas, Carnatic
  talas, cajón pop…), chosen apart from the drum style.
- **Percussion slots**: four hand drums and eight percussions a kit can fill
  with any instrument (a darbuka, a cajón), beside the General MIDI pieces.
- **Rule-based composition**, never a loop library: grooves are generated with
  a human 1/f micro-timing feel and a limb-playability resolver (no part a real
  drummer could not play). A **Power** dial drives the drummer's decisions, not
  only the volume; parts, fills, intros, endings and linked sections in a song
  structure editor, or a whole song at once from the Song wizard.
- **Bar Lab**: each bar of the song note by note, as it plays, with a playhead
  line that moves over the bars and the part that plays lit; add, silence or
  re-weight notes on a bar, its repeats or its whole part, copy and paste
  notes, rows and bars, with undo. Your notes survive every recompose.
- **Any style in any meter**, with every drummer and percussionist — simple,
  compound and asymmetric, following the host's meter changes bar by bar. The
  supported time signatures:
  - x/2 and x/4: 1 to 16 beats (2/2, 3/4, 4/4, 5/4, 7/4, 11/4…);
  - x/8 and x/16: 1 to 32 pulses (6/8, 7/8, 9/8, 12/8, 13/8, 15/16, 17/16…).

  A style written in another meter is re-laid on the bar's groups, never
  squeezed in ([manual, section 10](docs/MANUAL.md#10-time-signatures)).
- **13 kits**: 9 MIDI kits (Basic, Standard, Rock Big, Prog Rock, Metal, Jazz
  Minimal, Percussion, Full GM, Compact), all strict General MIDI, and 4 FM
  sound kits (eKit-Persona-1 and -2, and their variants eKit-Persona-1 Skins and
  eKit-Persona-2 Deep). Import DX7 banks (`.syx`), SoundFont (`.sf2`) and SFZ
  drum kits, or install free sampled kits from the **Kit library**.
- **16 stereo outputs** with output layouts per kit, a mixer per pad and a
  shared reverb (plate, room, hall or gated).
- **Bridges** that remap to external samplers: General MIDI channel 10 plus
  seven product presets (Superior Drummer 3, Steven Slate Drums 5.5, Addictive
  Drums 2, BFD, MT-Power DrumKit 2, Decent Sampler and DrumGizmo).
- **MIDI out + `.mid` export**, note-off and choke-group correct; **MIDI
  import** of a groove as a new style.
- **Editable drummer personas** (drummer editor, or measured from your MIDI).
- **English, French and Spanish** interface.
- **Stable, safe data**: your edits live separately from shipped content and are
  never overwritten by an update; every write is atomic (temp file, then
  rename).

## Download

Pick your system on the [latest release page](https://github.com/gaumondp/DrumPersona/releases/latest)
([all releases](https://github.com/gaumondp/DrumPersona/releases)). Each file name carries the
version.

| System | File | Installs | Uninstall |
|---|---|---|---|
| **macOS** (Apple silicon and Intel) | [`DrumPersona-<version>-macOS-universal.pkg`](https://github.com/gaumondp/DrumPersona/releases/latest) | VST3, CLAP, AU | double-click **Uninstall DrumPersona.command** in `/Library/Application Support/DrumPersona/` |
| **Windows** (64-bit) | [`DrumPersona-<version>-Windows-x64.exe`](https://github.com/gaumondp/DrumPersona/releases/latest) | VST3, CLAP | Settings > Apps > Installed apps > DrumPersona |
| **Linux** (x86_64) | [`DrumPersona-<version>-Linux-x86_64.tar.gz`](https://github.com/gaumondp/DrumPersona/releases/latest) | VST3, CLAP | `./uninstall.sh` from the unpacked folder (`install.sh` sets it up) |

- Each installer lets you **choose the formats** to install (VST3, CLAP, and Audio Unit on macOS).
- The release also holds `SHA256SUMS.txt`: check your download against it.
- The installers are **not signed** (no Apple or Windows certificate): macOS asks for **Open Anyway**
  in System Settings > Privacy & Security, Windows SmartScreen for **More info > Run anyway**.
  DrumPersona is tested in REAPER; Logic Pro and GarageBand may hide an unsigned Audio Unit.
  Steps, folders and removal by hand: [`docs/FILES_AND_REMOVAL.md`](docs/FILES_AND_REMOVAL.md).
- Your own drummers, styles and kits are kept by default when you uninstall.
- To build it yourself: [`docs/BUILD.md`](docs/BUILD.md).

## This is free, open software

DrumPersona is **open source and free**, and will stay that way: there is no
paid edition. There is **no licence key, no activation, no DRM**. It sends **no
telemetry** and collects **no data**. It goes online only when you click
*Check for new kits* or *Install selected* in the Kit library, over HTTPS to
GitHub only; otherwise nothing leaves your machine.

## License

- **Source code**: `Apache-2.0 OR MIT`, your choice (`LICENSE-APACHE`,
  `LICENSE-MIT`).
- **Plug-in binaries** (CLAP, VST3, AU) contain [JUCE](https://juce.com), used
  under its open-source licence, the **GNU AGPLv3**. A distributed binary is
  covered by the AGPLv3 (`LICENSE-AGPL-3.0`); this repository is its complete
  source. DrumPersona is free software and is never sold.
- **Third-party code and components**: `NOTICE` and `ATTRIBUTION.md`.

Product names mentioned here (Superior Drummer, Steven Slate Drums, Addictive
Drums, BFD, MT-Power DrumKit, Decent Sampler, DrumGizmo, Dexed, DX7) belong to
their owners. They only say what DrumPersona works with; there is no
affiliation.

## No warranty

DrumPersona is provided **"AS IS", without warranty of any kind**, express or
implied. You use it **at your own risk**. The authors are **not liable** for any
damage or data loss arising from its use. See the licence files above for the
full terms.

## Getting started

Install it from the [Download](#download) section, then load DrumPersona on an
instrument track in your DAW, route its MIDI output to a drum sampler (e.g. Steven
Slate Drums, Superior Drummer, or any General-MIDI-compatible kit) or pick one of
its own sound kits, pick a style and a drummer, and play. See
[`docs/TUTORIAL.md`](docs/TUTORIAL.md).

## Documentation

- **Tutorial** — first steps and two worked examples.
  [`docs/TUTORIAL.md`](docs/TUTORIAL.md)
- **Manual** — the complete user manual: every control and how the pieces fit
  together. [`docs/MANUAL.md`](docs/MANUAL.md)
- **Glossary** — every acronym and interface term defined (RF, TF, GM, CC, …).
  [`docs/GLOSSARY.md`](docs/GLOSSARY.md)
- **Drummers and styles** — the shipped drummers and styles catalogue.
  [`docs/DRUMMERS_AND_STYLES.md`](docs/DRUMMERS_AND_STYLES.md)
- **Polyrhythms** — polyrhythms and polymeter: the Polyrhythms styles, the
  drummers who play them, and what a DAW can and cannot do.
  [`docs/POLYRHYTHMS.md`](docs/POLYRHYTHMS.md)
- **Developer guide** — create your own styles, drummers, kits and bridges by
  editing XML (structured text files).
  [`docs/DEVELOPER_GUIDE.md`](docs/DEVELOPER_GUIDE.md)
- **Asset XML formats** — every field of those files.
  [`docs/ASSET_XML_FORMATS.md`](docs/ASSET_XML_FORMATS.md)
- **Themes** — the seven built-in themes, and how to make your own
  with a theme file. [`docs/THEME.md`](docs/THEME.md)
- **Files and removal** — where DrumPersona's files are on macOS, Windows and
  Linux (the plug-ins, and your own drummers, styles and kits), and how to
  remove it by hand. [`docs/FILES_AND_REMOVAL.md`](docs/FILES_AND_REMOVAL.md)
- **Tools** — developer scripts: song analysis, and building a drummer or a
  style from drum MIDI recordings. [`tools/`](tools/README.md)
- **Build** — compile, bundle, and install for a DAW.
  [`docs/BUILD.md`](docs/BUILD.md)
- **Architecture** — how the engine is built.
  [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)
- **Limitations** — what DrumPersona does not do, or does narrowly, by design.
  [`docs/LIMITATIONS.md`](docs/LIMITATIONS.md)
- **Contributing** — how to contribute. [`CONTRIBUTING.md`](CONTRIBUTING.md)
- **Agents** — contract for AI agents and contributors.
  [`AGENTS.md`](AGENTS.md)
