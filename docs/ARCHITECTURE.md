# DrumPersona — Architecture

A layered C++/JUCE codebase. The composition core has no audio or
JUCE dependency, so it is unit-tested on its own (Catch2).

## Module layers (`src/`)

| Layer | Module | Role |
|-------|--------|------|
| L0 | `dp_time` | Tempo, time signature, tick grid (`ticksPerBar`), beat grouping. |
| L0/L1 | `dp_model` | Domain enums + validation; Style/Persona/Kit/Bridge defs; the `dp::Tree` XML parser/serializer + loaders; `SongStructure`; `ThemeDef`; `Bar`/`Event`. No JUCE. |
| L2 | `dp_compose` | The composition core: grooves from style lanes, persona elements, 1/f feel (Voss-McCartney), limb-playability resolver, fills (11 dials + power profiles), any style in any meter (`meter_fit`), capacity filter, deterministic `dp::Rng` (PCG). |
| L3 | `dp_engine` | Kit→Bridge→MIDI pipeline (`renderBar`, choke groups) and Standard MIDI File export (`writeSmf`). |
| L4 | `dp_rt` | Realtime plumbing: `ComposeWorker` fills a lock-free bar cache off the audio thread; `BarCache` is an immutable window read by `processBlock`; `PlayClock` publishes the playhead with its time and tempo so the screen can move it on between two blocks. |
| — | `plugin/` | The JUCE plug-in: `PluginProcessor` (CLAP/VST3, the audio `processBlock`, state, asset library via `BinaryData`, themes) and `PluginEditor` (the themed, scrollable editor). |

`dp_compose` and `dp_model` depend on no framework and build in seconds.

The reverb (`dp_synth/reverb.hpp`) is not run while its input has been exactly zero for the whole of its
tail (`Reverb::tailSeconds`, under -140 dB: at least three seconds): it writes zeros, `silent()` is true, and the
master bus and the shared reverb skip mixing it in. Sound coming in starts it again at once.
The room draws its modulation noise from its own generator, so two instances never disturb each other. The gated type
runs the room behind a gate that a hit opens (`Reverb::processGated`): the size is how long the gate stays open (80 ms to
0.5 s), and a hit after it has closed starts from an empty room.

## Concurrency (realtime)

The audio thread only ever **reads**; a worker thread composes.

- **Worker thread** (`dp_rt::ComposeWorker`) — composes a rolling window of bars
  and publishes it as an immutable `BarCache` through a `dp::RtSnapshot`.
  It recomposes only when a fingerprint (power, perc-limit, requested window) or
  a reconfigure (style/drummer/structure/overrides) changes.
- **Audio thread** (`PluginProcessor::processBlock`) — reads the published
  cache, the kit/bridge and the trigger table wait-free, reads the bar for the
  current transport position, and emits MIDI. It never composes, allocates or
  locks. A cache miss emits nothing that tick (no stall). Its request to
  the worker (bar + params) goes through a single-writer seqlock on atomics;
  the worker polls it every millisecond, so the audio thread never wakes it.
  MIDI output goes into the host's `MidiBuffer`: JUCE's VST3 wrapper and
  clap-juce-extensions pre-reserve 2048 bytes before playback (`ensureSize`),
  and `clear()` keeps that capacity, so `addEvent` does not allocate as long as
  a block fits. `dp_render --check` asserts that even a whole bar does, counting
  9 bytes per message: a note-on and a note-off per hit, plus the CC a hi-hat
  stroke may carry (densest shipped bar: a full-power mambo, 55 hits, under 1 KB). A host that sizes its buffer on demand reserves
  nothing: its buffer grows on the first dense blocks, then keeps its size.

`dp::RtSnapshot<T>` (`dp_rt/rt_snapshot.hpp`) is the one publication primitive
between threads: non-realtime threads publish immutable snapshots; the single
realtime reader takes the live one with two atomic operations, no lock, and
never frees anything (a publisher waits for the reader, then frees the old
snapshot on its own thread). It ports farbot's `NonRealtimeMutatable`
(Renn-Giles & Rowland, ADC 2019) and is checked under ThreadSanitizer.
It replaced `std::atomic_load` on `shared_ptr`, which libc++ implements with a
mutex.

## Composition pipeline (`composeBarCore`)

Soundless short-circuit (empty bar) → base groove from style lane weights →
persona elements applied **in the order declared in the persona** (feel,
redirection, power-hand, cross-stick/rimshot, reduction cascade, ghosts,
tom-groove, bias) → section density thinning (`densityScale < 1`) → power
scaling of velocities → 1/f micro-timing + pocket → limb playability resolver
(one strike per limb per tick) → **capacity filter** (drop any piece outside
`gestureCapacity`: the style's lanes, fills and reach, plus the crash and
hi-hat foot every drummer has, minus the style's `avoid`). The per-bar seed is a function of the bar
index only, so the same bar composes identically every time.
After the kit, the worker applies the tempo (`ComposeParams::bpm`, whole BPM):
`limitToTempo` drops the single strokes a limb cannot sustain (by beat
strength, against the next bar's downbeat) and `limitLimbJitter` keeps the feel
above human speed (`kMinHandGapMs` / `kMinFootGapMs`, the limits `dp_render
--check` holds). Below about 200 BPM neither changes a note.

**Any style in any meter.** Before composing a bar, the worker takes the style
in the host meter (`bar_cache.cpp`, cached per style and meter): the style
itself when it declares that meter, else `fitStyleToMeter` (`dp_compose/meter_fit`)
re-lays every lane, variant, velocity profile and mask on the host bar by role
— the group (first / answer / lift, `meterGrouping`), the pulse in the group,
the place in the pulse — on `playbackSubdivision`'s grid. A style whose backbeat
sits on beat 3 puts it on the second group of a two-group bar. Fill length in
x/8 and x/16 counts whole groups. `composeNeutralBar` remains only for a meter
outside `meterIsSupported`. The rhythm visualizer rings the same groups
(`buildBarView` → `meterGrouping`).

At a part boundary the transition bar gets a **fill** (`composeFill`) using the
part's style/drummer (`fillKindAt`). The fill takes over from its start tick: a
fill shorter than the bar (Length) lets the groove play the beats before it, and
a `Groove`-type fill keeps the groove's hi-hat throughout, its strokes on the
left hand; then one stroke per limb per tick, the
fill winning a clash. A fill that plays always strikes its first beat.

An **Intro** part is shaped after composition by the worker (`bar_cache.cpp`,
pure builders in `dp_compose/intro`): the part's `IntroDials` (drummer
`introDefaults` → part/link-head `introOverride`, `resolveIntroDials`) make the
first bar a count-in (`countInPulses` in the host meter + `countInEvents`), the
other bars the groove or a ride body (`applyRideBody`), and the last pulse a
roll pickup (`addRollPickup`) answered by a crash on the next part's downbeat.
Count-in and roll bars skip the fill; a Soundless drummer skips all of it.

## Arrangement

`SongStructure` is an ordered list of `Part { kind, bars, reps, styleOverride,
personaOverride, …, uid, locked, frozen, secondKickSnare }`. `partAt`/`sectionAt`
map an absolute bar to its part/section (looping); `partAtNoLoop` stops at the
end (the song ends, it does not restart). The worker composes each bar in its
part's section, applying the per-part style/drummer override when set.

- **Phrase over the bar.** A part with a `phrase` (shared by its link group) composes
  its groove as a run of bars of that meter laid end to end from the part's first bar,
  on the same grid as the host's bar, and cuts each host bar out of the run; the run
  realigns with the bar line at their least common multiple, and starts again on the bar
  after a repetition fill. `phraseLimbs` keeps the run to the feet or the hands: the
  other limbs play the host's bar, then the limb checks resolve the merge. A drummer's
  mood may carry a phrase too (`PersonaDef::moodPhrase`); the part's own wins. The fill, Half time and
  the limb checks apply on top as for any bar. Only the playback grid is one per song,
  so a phrase whose bar does not fall on that grid plays the bar as usual.
- **Moods.** Before a bar is composed, the worker builds the drummer that plays it:
  the drummer as written → the song's mood or the part's own (`Part::moodOverride`)
  → the drummer's section mood, unless the part drops it (`Part::sectionMood`) →
  the part's own settings (`withPersonaOverrides`). `withPartMoods` (dp_model,
  `song_structure.hpp`) does the first three and is shared by playback, the part
  preview, the resolved-setting getters and the `.mid` export, so they never
  disagree. A mood is merged with the file's own element reader (`mergeMood`):
  power biases add, densities multiply, half time and percussion scales apply.

- **Seeds.** Every part gets a `uid`, unique in the structure, kept through
  moves and saves. A bar is seeded by `seedKey` = the part's uid and the bar's
  place inside the part, so editing the song around a part never re-composes
  it. A linked part with `sameNotes` takes its group head's uid and the bar's
  place modulo the head's length: the same seeds, so the same notes. A part's
  `take` is mixed into its uid (take 0 leaves it as it is): `dp::newTake` gives
  it other seeds, and `prevTake` keeps the one before for `dp::previousTake`.
- **Undo.** The processor keeps one copy of the `SongStructure` from before the
  last part edit (add, remove, move, kind, link, take) and the serialized song just
  after it; Undo is offered only while the song still equals that, so a later
  setting is never lost to it.
- **Lock.** A locked part carries `frozen`: one `FrozenBar` (events, fill flag,
  the meter it was composed in) per played bar. `ComposeWorker::composePartForLock`
  builds them through the worker's own path, stopping before the kit pass; the
  worker then plays them instead of composing, while a bar in another meter
  composes afresh. Everything after composition (the 2nd kick and snare, the kit,
  the percussion limit, Timing, note edits, the limb jitter bound) still runs.
- **Note edits (the Bar Lab).** Each layer holds a `dp::BarEdits`
  (`dp_model/bar_edits.hpp`): notes keyed by `EditKey` (the part's uid, the bar
  in the part, the repeat, and a scope of Bar, Repeats or Part), so they follow
  their part as the song changes. `resolveEdits` gives a bar its edits (the
  closest scope wins a cell, a cell being a tick and a row, `rowOf`: the hi-hat's
  openings share one); the worker plays them last (`applyEdits`, into
  `Bar::locked`, `NoteOrigin::Edit`), then through the kit and Timing. Each
  `Event` carries an `origin` (groove, accent, fill, edit) the Bar Lab colours
  by; no playing rule reads it. The Bar Lab reads the bars through
  `barsForView`, the `.mid` export's path, so it shows what plays. Note-edit
  undo is the processor's (before / after snapshots, the session only).
- **2nd kick and snare.** `applySecondKickSnare` (dp_compose) moves kicks to
  Kick2 and snare strokes to Snare2, each only when the kit plays that drum,
  just before `applyKitRouting`.

## Output

The kit has two jobs. In composition (`applyKitRouting`, called by the compose
worker on every bar, before the percussion limit and the Timing shift) a piece the
kit plays stays, a muted piece is dropped, a redirected piece moves to its pad
and takes that pad's limb, and an absent piece gets its stand-in
(`substitutePiece`) or is dropped; when a hit moved, one stroke per limb per tick
is enforced again. So playback, the `.mid` export and the analysis JSON, which all
compose through the worker, agree. In output, the kit gives each piece its
internal GM note; the bridge remaps it to the
target product note and sets the channel. Every note-on is paired with a
note-off. `.mid` export (`dp_engine::writeSmfTimed`) is a format-0 SMF (VLQ
deltas, a Set Tempo `FF 51` and a Time Signature `FF 58` at every change, metas
before notes at an equal tick, note-off before note-on), byte-checked in tests.

## Host timeline (tempo and meter changes)

`dp_time::TimeMap` is the song's meter + tempo map, **learned** from the host as
it plays: JUCE's `PositionInfo` gives the bar start (`getPpqPositionOfLastBarStart`,
from VST3 `barPositionMusic` / CLAP `bar_start`) and, under CLAP only, the bar
number (`getBarCount`, from `bar_number`). `processBlock` feeds every block to
`TimeMap::observe` (fixed capacity, append-only, release/acquire publish: no
lock, no allocation) and anchors the scheduler's grid at the host's bar start,
so a meter change moves the grid origin, never a downbeat. The worker composes
each bar in the meter the map gives it (`ComposeWorker::setTimeMap`), and the
exports lay bars on the same map (`dp_rt::exportTimeline`): each bar's start,
length, grid and tempo, plus the SMF timeline. Under VST3 the bar NUMBER is
counted from the spans learned so far (see the manual, section 3).

## State & persistence

Plug-in state lives in the APVTS ValueTree: the Power/Perc-Limit parameters,
plus the chosen style/drummer/kit/bridge, the project's retouches to the kit when
there are any (`dp_kitedit`, a `<KitDef>`), its own note-name preferences when it
has them (`dp_prefs`), the serialized `SongStructure`
(`serializeStructure`), each layer's note edits (`serializeBarEdits`: `dp_notes`,
`dp_percNotes`), the selected theme, and the editor window size — all
restored on project reload. The preferences kept for every project live in
`prefs.xml` in the user data folder; the project's win. Personal drummer names
(`dp::Names`, keyed by id) live in `names.xml` beside it, never in the project:
`personaName` resolves them for every label, the asset file keeps its own
`displayName`. User themes load from `themes/*.xml` in the data folder (`dp::dataRootPath`: one folder per
system, see `docs/FILES_AND_REMOVAL.md`; created on first launch). One trash, `trash/<time>/`
in that folder, takes every file the plug-in sets aside (`dp::trash`).

The pickers ask for the label of every style, kit, bridge, drummer and layout, several times while
the window opens, so reading them is kept cheap (`ProcessorInternal.h`): `cachedAsset` keeps the parse of
an asset file for as long as the file's text is the same (a file edited, replaced or taken out is read
again); `personaDerived` (`PluginProcessor.cpp`) keeps a drummer's kit suggestions and menu words until the
lists of drummers, percussion styles, kits and styles, or the saved catalogue, change; an `AssetScanScope`
lists each asset folder once for a whole sort or grouping. Tests count the parses and the folder scans
(`assetParseCount`, `assetScanCount`, `kitSuggestionReads`).

Formats are not migrated on load before v1: they change freely. Every asset keeps
a `schemaVersion`, unused for now, as the seed of the v1 migration.

## Theming

A pure `dp::ThemeDef` (hex palette, section tints, accent, surfaces, pad
colours, font size, an optional `glow`) drives a
JUCE `DpLookAndFeel` that maps the standard colour ids; built-in Green, Amber and Blue,
their three Marble variants and Marble Blue 45, plus user themes (`ThemeDef::builtIns()`). A theme may name up to two textures
(`<Surface id=...>`, `dp::SurfaceLayer`). A texture is a grey, square, tileable
picture: `dp::reliefFromGrey` (`dp_model/surface.hpp`) turns it into a signed alpha
(white above the picture's own average, black below), so painting it over a colour
keeps that colour's average; `SurfaceLibrary` (`Surfaces.h`) finds the picture by id
(the user's `themes/surfaces` folder first, then the ones embedded from
`src/plugin/Resources/surfaces`) and caches the relief. `Theme.h` paints it
(`paintTexture`), shades the edges (`paintEdges`) and combines both
(`paintSurface`, `paintPanel`). Every theme draws the turned-metal dial body with its shadow,
the near-black number displays, the title bars (`paintTitleBar`) and a raised fold arrow
(`FramedTabs.h`: the rounded tab frame). The texture is on the window sheet; the cards,
panels and plates carry it only when `ThemeDef::textureCards` is on (`cardSurfaces()`).
Every texture is painted over a flat colour, under the widgets, so text contrast is
the palette's (a test measures it for each built-in theme). The folded section summaries are in `SectionSummary.h`. The theme and the UI language are
preferences (`dp::Prefs`, global `prefs.xml` or the project's `dp_prefs`, the
project first); the Prefs window applies them live. User files are read through
`readUserFile`, which refuses one over `dp::kMaxFileBytes`.

## Cautions for the plug-in layer

- **Window resize**: the native `setResizable` / `ResizableCornerComponent` only;
  never drive the window size by hand on a state change (hosts refuse hot resizes).
- **Controls**: native `juce::Slider` and friends, styled through `LookAndFeel`;
  never hand-roll what JUCE provides.
- **Never tear down a control mid-interaction**: do not rebuild interactive
  components on a high-frequency signal (the play tick); bind the live view to the
  signal, rebuild only on a structural change.
- **Audio-driven display**: read the `std::atomic` state from a light
  `juce::Timer` on the UI thread (an atomic does not notify the UI).
- **macOS signing**: an unsigned, ad-hoc or non-hardened bundle is hidden by Logic,
  GarageBand and recent Ableton. Sign with the hardened runtime and the
  `com.apple.security.cs.disable-library-validation` entitlement, after the final
  build (Apple's [Hardened Runtime](https://developer.apple.com/documentation/security/hardened_runtime)).
