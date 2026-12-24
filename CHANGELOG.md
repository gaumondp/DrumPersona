# Changelog

All notable changes to DrumPersona. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow
[Semantic Versioning](https://semver.org/) (while below 1.0, a minor version may change what a file can hold).

## [0.2.0] - 2026-12-24

### Added

- **Seven built-in themes**, all variations of one console look: Green (the default), Amber
  and Blue, flat; Marble Green, Marble Amber and Marble Blue, with a marble texture on the
  frame; and Marble Blue 45, the same texture turned 45 degrees. Dials with a shadow, glowing
  readouts, section title plates and a green scroll bar.
- **Textures for your own themes**: a theme names up to two grey, tileable pictures
  (`<Surface id="..." strength="..." angle="..."/>`) and a shade for the edges; drop your
  pictures in the `themes/surfaces` folder. See [`docs/THEME.md`](docs/THEME.md).
- **A gated reverb**, the fourth reverb type beside Plate, Room and Hall: the room behind a
  gate that a hit opens. **Size** sets how long the gate stays open (80 ms to 0.5 s). It is
  offered on the main output, on each output of a layout and on the shared room.
- **The installers let you choose the formats**: a tick per format (VST3, CLAP, and Audio
  Unit on macOS) in the macOS `.pkg` and the Windows `.exe`; `--formats vst3,clap` for
  `install.sh` on Linux and `/FORMATS=vst3,clap` for a silent Windows install.
- This changelog.

### Changed

- The five 0.1 themes (Dark - Simple, Light - Simple, Graphite - Metal, Aluminum - Metal and
  Cyber Analog - Metal) and their Simple and Metal materials are gone, replaced by the seven
  above. A Prefs choice that names a theme that no longer exists opens with Green.
- The editor opens in about 120 ms instead of 560 ms with a large library: the drummers'
  suggestions and menu words are kept until the library changes, and the asset files are
  parsed once and listed once per sort.
- The reverb is not run once its whole tail has gone by with nothing coming in: an idle
  default reverb costs about a tenth of what it did.

### Fixed

- The Room reverb no longer makes a noise spike (about 250 microseconds) every few blocks, and
  two instances no longer disturb each other: the modulation noise comes from a generator of
  its own, not the shared `rand()`.

## [0.1.1] - 2026-12-20

### Fixed

- Kit downloads that stop part-way are retried (3 tries in all) before the kit is reported as
  failed.
- No more freeze when installing a large SoundFont or uninstalling kits with a big library.
- A clearer progress bar: 100% means every kit is verified and written to the disk, and
  uninstalling shows the bar too.
- An alert when kits to install and installed kits are checked at the same time.
- The lists are titled *Available drum kits* and *Available percussion*.

## [0.1.0] - 2026-12-19

First public release: the drummer engine, 89 styles, the kits and bridges, a macOS
uninstaller, and installers for macOS, Windows and Linux.
