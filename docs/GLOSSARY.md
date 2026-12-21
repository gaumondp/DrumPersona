# DrumPersona — Glossary

Every acronym, abbreviation and technical term used in the DrumPersona
interface, documentation and asset files, defined once. Ordered by topic, from
the plug-in format down to the individual drum pieces. When a term appears as a
short label in the editor (for example a one- or two-letter column header), the
label is shown in **bold** next to its full name.

## Table of contents

- [Plug-in and formats](#plug-in-and-formats)
- [Transport and timing](#transport-and-timing)
- [The library: the four asset kinds](#the-library-the-four-asset-kinds)
- [Song, parts and arrangement](#song-parts-and-arrangement)
- [Structure-editor columns](#structure-editor-columns)
- [Fills](#fills)
- [Persona (drummer) elements](#persona-drummer-elements)
- [Kit pieces](#kit-pieces)
- [Articulations and limbs](#articulations-and-limbs)
- [Feel and playability](#feel-and-playability)
- [MIDI output](#midi-output)
- [Data and files](#data-and-files)

---

## Plug-in and formats

| Term | Meaning |
|---|---|
| **DrumPersona** | This plug-in: a rule-based drum performance engine that emits MIDI (it ships no sounds in v1). |
| **CLAP** | CLever Audio Plug-in — an open, royalty-free plug-in format. One of DrumPersona's two shipped formats. |
| **VST3** | Virtual Studio Technology 3 — Steinberg's plug-in format. DrumPersona's other shipped format. |
| **AU** | Audio Unit — Apple's plug-in format (needed by Logic and GarageBand). Produced via `clap-wrapper`. |
| **DAW** | Digital Audio Workstation — the host application (Reaper, Logic, …) that loads the plug-in. |
| **Host** | The DAW instance running the plug-in; it provides the transport (play, tempo, position). |
| **MIDI** | Musical Instrument Digital Interface — the note/control messages DrumPersona outputs; you route them to an external sampler for sound. |
| **Engine** | The composition core that turns rules into a performance. |
| **Sampler** | The third-party instrument that turns DrumPersona's MIDI into drum sounds. |

## Transport and timing

| Term | Meaning |
|---|---|
| **Transport** | The host's play state and playhead: playing/stopped, tempo, and bar/beat position. |
| **Clock** | The DAW: DrumPersona follows its transport, tempo and time signature (there is no internal clock in v1). |
| **BPM** | Beats Per Minute — tempo. |
| **Bar** | One measure. Its length is the time signature the DAW reports at that bar. |
| **Beat** | One count of the time signature (a quarter note in 4/4). |
| **Time signature** | Beats per bar over the beat unit, e.g. `4/4`, `7/8`, `6/8`. Set in the DAW; every style plays in every supported one (x/2, x/4 up to 16 beats; x/8, x/16 up to 32). |
| **Home meter** | The time signature a style is written in. In any other, its voices are re-laid on the host bar by place (group, position in the group, position in the pulse). |
| **Beat group** | A run of 2 or 3 pulses felt as one beat: 7/8 = 2+2+3, 9/8 = 3+3+3. After the bar's first group, the groups alternate as the **answer** (the backbeat) and the **lift** (the half-bar push). |
| **PPQ** | Pulses Per Quarter note — the MIDI tick resolution used when exporting a `.mid`. |
| **Tick** | The smallest time unit on the bar grid (compose grid) or in the MIDI file (MIDI ticks). |
| **Subdivision** | How finely a style's bar grid is divided (e.g. 16 = sixteenth notes in 4/4). |

## The library: the four asset kinds

| Term | Meaning |
|---|---|
| **Library** | The whole set of shipped + user assets loaded by the plug-in. |
| **Style** | The genre/groove rules: which pieces play where, the time signature, and the fill rules. Named by genre/technique, never by a song or band. |
| **Persona** / **Drummer** | A player's habits and feel applied on top of a style (ghosts, cross-stick, fill rudiment, pocket, etc.). First-name only. The editor's menu calls it **Drummer**; the data files call it a persona. |
| **Kit** | Which physical drum each piece maps to, and the GM note for each. DrumPersona ships 13 kits (9 MIDI kits, 4 FM sound kits). |
| **Bridge** | The MIDI map to the target sampler: it remaps each kit note to the product's note and sets the channel, choke groups and hi-hat CC. |
| **Generic** | A persona (or style flavour) with no real-world basis — a neutral, from-scratch player. |
| **Inspired** | A persona built as an original evocation of a *kind* of playing, still first-name only. |
| **Custom** | A persona you made and saved yourself; never shipped with the product. |
| **Mood** | One of a drummer's other ways of playing, kept in the drummer itself. The **song's mood** plays in every part that does not choose its own; a **section mood** is the drummer's own way of playing one kind of part (its chorus), on top. |

## Song, parts and arrangement

| Term | Meaning |
|---|---|
| **Song** | The whole arrangement: an ordered list of parts that plays top to bottom and ends after the last one, the way its last drummer ends a song (the **Ending**: a kick, a kick and crash, a dry stop, a big ending or a fade). |
| **Part** | One block of the song (an Intro, a Verse, …) with its own bars, repeats and per-part settings. |
| **Section** / **Kind** | The type of a part. The values are **Intro**, **Verse**, **Pre-Chorus**, **Chorus**, **Bridge**, **Outro**, **Drum Solo**, **Breakdown**, **Interlude**, **Transition**, **Stop-time** and **Other** (the fallback when no kind is set; *Generic* in project files). The kind drives the row tint and the drummer's per-section behaviour. |
| **Breakdown** | A stripped-down section (fewer pieces, lower density). |
| **Interlude** | A contrasting passage between sections; it starts in half time, a little softer. |
| **Stop-time** | A part where the band hits each downbeat together and the drums leave the rest of the bar silent. |
| **Transition** | A short part (two bars to start with) whose fill leads into the next section. |
| **Drum Solo** | A section that is all drums — fills and figures, not a backing groove. |
| **Repeats** (Reps) | How many times a part repeats back to back (played length = bars × repeats). |
| **Lock** | A part's padlock: the part keeps the notes it played when locked, whatever setting changes. |
| **Part panel** | The panel on the right of the window, with the selected part's four tabs: *Part setup*, *Pocket*, *Habits*, *Fill*. |
| **Part power** | A part option: −50 to +50 % added to the Power dial while the part plays. |
| **Power at the end** | A part option: the Part power its last bar reaches, in a straight line from its first (a ramp up or down). Equal to Part power: no ramp. |
| **Half time** | A part option: the kick and snare of the bar's first half spread over the whole bar, the backbeat on 3. |
| **2nd kick and snare** | A part option playing every kick on the second kick and every snare stroke on the second snare (**Snare2**), when the kit has them. |
| **Link** | Marking a part as the same musical block as an earlier part of the same type, so they share a colour group and move together. |
| **Seed** | Each bar's random seed comes from its part's identity and the bar's place inside the part, so the same part always plays the same bars — a transport jump never glitches, and editing other parts never changes it. |
| **Memorisation** | Composed bars are cached so a section replays identically; only a change to a setting the bar uses re-composes it. |

## Structure-editor columns

The column headers above the rows of the *Parts* section, left to right; the other per-part settings are in the **Part panel**:

| Label | Full name | Meaning |
|---|---|---|
| **Part** | Section kind | The part's type (see above). |
| **Bars** | Bars | How many bars the part lasts. |
| **Repeats** | Repeats | Repetitions of the part. |
| **Link** | Link | Link to an earlier same-type part (*with 2*), or *none* to unlink. |
| **Lock** | Lock | The padlock: keep this part's notes. |
| **Order** | Order | Move the part up or down, or remove it. |
| **Trigger note** | (Part setup tab) | A MIDI note that, when received, jumps playback to this part at the next bar boundary (off by default). |
| **RF** (Fill tab) | Repetition Fill | Per-part override forcing or suppressing the fill *inside* the part (at its internal repeat boundaries). |
| **TF** (Fill tab) | Transition Fill | Per-part override forcing or suppressing the fill at the *end* of the part (the transition into the next part). |
| **Shuffle** (Pocket tab) | Shuffle | Per-part groove shuffle: *straight* / *8th* / *16th*, plus a depth. Swings the groove without changing the written rhythm. |
| **Pocket ms** (Pocket tab) | Pocket | Per-part timing offset in milliseconds (−50…+50): negative = ahead of the host (rush), positive = behind (lay back). |
| **Style** (Global) | Global Style | The song-wide style selector (a part's Part setup tab can override it). |
| **Drummer** (Global) | Global Drummer | The song-wide drummer selector (a part's Part setup tab can override it). |

## Fills

| Term | Meaning |
|---|---|
| **Fill** | A short drum figure that breaks the groove, usually at the end of a part (a transition) or a repeat. |
| **Fill rules** | The style's description of which pieces a fill may use and how long it is. |
| **Power profile** | How a fill's loudness ramps across its length: Constant, Straight, Ramp-Up, Ramp-Down, Ramp-Down-Hard, Accented. |
| **Stop** | A fill that cuts to silence before the downbeat: its tail is dropped for a dramatic break. The **Fill Stop** parameter sets how much of the bar is cut. |
| **Dials** | The fine fill controls: density, tom, snare and hat focus, ghosts, S/T emphasis, shuffle, uniformity, snare-crash, tom range, tom direction, the length and shape of transition and repetition fills apart, the end cymbal, the open-hat lead-in and its opening, and stop. **Composition settings, not host-automatable** — set them and the affected bars re-compose. Global, or per part (the contextual Fill panel). |

## Intros

| Term | Meaning |
|---|---|
| **Count-in** | The first bar of an Intro part counting the band in, one stroke per pulse of the host meter: **Sticks**, **Hi-hat** or none. |
| **Sticks** | The drummer clicking sticks together (GM2 / GS note 31), used for the count-in. |
| **Intro body** | What the other Intro bars play: the **Groove**, or **Ride** (ride time, no snare backbeat). |
| **Roll pickup** | A crescendo snare roll on the Intro's last pulse, answered by a crash on the next part's downbeat. |

## Persona (drummer) elements

A persona's behaviour is a list of **elements**, applied in the order written in
its file:

| Element | Meaning |
|---|---|
| **Zone** | Filters *where in the bar* a voice may place its notes: centred keeps the whole bar, moving it drops the start or the end ticks. It does not change how notes are generated, only which part of the bar is allowed. (Internal element: `BiasElement`.) |
| **Redirection** | Sends one piece's hits to another (e.g. hi-hat → ride, or → a tom in strong grooves). |
| **LeadHand** | Above a power threshold, moves the right-hand hat hits to a louder voice (ride, open hat, crash); the left foot can then keep time on the hi-hat (quarters, eighths or the backbeat). |
| **AutoCrossStick** | Below a power level, plays the snare as a cross-stick (side-stick) instead of a full hit. |
| **AutoRimshot** | Above a power threshold, hardens the snare to a rimshot. |
| **Reduction** | Thins the rhythm at low power (drops notes, simplifies). |
| **GhostLayer** | Adds quiet ghost notes on the snare. |
| **TomPattern** | Moves part of the groove onto toms. |
| **Rudiment** | The persona's preferred sticking pattern, which colours its fills. |
| **Feel** | The persona's timing feel (pocket) and micro-timing character. |
| **Description** | A persona's editable free-text note (**Desc** in the editor); a user edit is never overwritten by an update. |

## Kit pieces

The internal piece names a kit maps to GM notes. **Hat** = hi-hat.

| Piece | Meaning |
|---|---|
| **Kick** | Bass drum. |
| **Kick2** | Second/auxiliary bass drum (double-kick). |
| **Snare** | Snare drum (full head hit). |
| **SnareRimshot** | Snare rimshot (harder, rim + head together). |
| **SideStick** | Cross-stick / rim click (the quiet snare articulation). |
| **ClosedHat** | Closed hi-hat. |
| **PedalHat** | Hi-hat closed with the foot pedal. |
| **OpenHat** | Open hi-hat. |
| **HighTom / HighMidTom / LowMidTom / LowTom / FloorTom / LowFloorTom** | The toms, from highest to lowest. |
| **Ride** | Ride cymbal (bow). |
| **RideBell** | Ride cymbal bell. |
| **Crash1 / Crash2** | Crash cymbals. |
| **China** | China cymbal. |
| **Splash** | Splash cymbal. |
| **Cowbell / Tambourine / Triangle** | Auxiliary percussion. |

## Articulations and limbs

| Term | Meaning |
|---|---|
| **Articulation** | *How* a note is struck, not a separate piece. Values: **Single**, **Double**, **Bounce**, **Brush**, **Roll**, **Flam**. (So a brush is a snare articulation, not its own note.) |
| **Limb** | Which of the drummer's four limbs plays a note, used by the playability resolver. Editor shorthands: **LH** left hand, **RH** right hand, **LF** left foot, **RF** right foot. **Percussion** is the percussion section beside the drummer: each piece on it is its own player. |
| **Rudiment** | A standard sticking pattern (single/double stroke, paradiddle, …) that shapes a fill. |

> Note: **RF** means two different things by context — the **R**epetition **F**ill
> column in the structure editor, and the **R**ight **F**oot limb in the bar
> editor. The surrounding column makes which one clear.

## Feel and playability

| Term | Meaning |
|---|---|
| **Power** | The intensity knob (0–100%). Drives element thresholds (cross-stick, rimshot, reduction, hat→ride) and fill loudness. Automatable by the host. |
| **Simplify** | 0–100%: the higher, the simpler the drummer plays; at the top only the essentials remain. Only takes notes away, never softer (that is Power). Global or per part (Habits tab), for the drums and the percussion. Automatable by the host. |
| **Velocity min / max** | In the Mixer's main output: the kit is never played softer than at the Min Power nor harder than at the Max, while the drummer still decides with the real Power. Automatable by the host. |
| **Feel** / **Pocket** | The human timing character: notes pushed slightly early or late, per piece. A drummer may reach further on the off-beats than on the beat (its strength factors). |
| **Beat strength** | How strongly a tick is felt, as in music theory: **strong** on a beat (or the start of a group in an odd meter), **medium** on the eighth between, **weak** on the other subdivisions. |
| **Micro-timing** | The per-note timing offset in milliseconds that creates the feel. |
| **1/f (pink) noise** | The correlated randomness (Voss-McCartney) used for velocity and timing, so variation sounds human rather than white-noise random. |
| **Playability** | The constraint that a human could play the bar: ≤ 4 simultaneous hits, ≥ 1 ms separation on a shared tick, no impossible limb moves. The resolver enforces it. |
| **Velocity** | How hard a note is struck (1–127 in MIDI). |

## MIDI output

| Term | Meaning |
|---|---|
| **GM** | General MIDI — the standard that fixes drum sounds to notes 35–81 on channel 10. The default bridge targets GM. |
| **Channel 10** | The GM percussion channel (channel index 9, zero-based, on the wire). |
| **Note-on / Note-off** | The MIDI messages that start and stop a note. Every note-on is paired with a note-off. |
| **CC** | Control Change — a MIDI controller message. **CC #4** carries continuous **hi-hat openness** when the bridge enables it, so a sampler picks the matching open/closed sound. |
| **Choke group** | Pieces that cut each other off (a closed hat chokes an open hat; a cymbal choke). Data-driven in the bridge. |
| **SMF** | Standard MIDI File — the `.mid` format used by *Export MIDI* and *Import from MIDI…*. |
| **Import from MIDI** | Derives a user Style from a drum `.mid` clip. |

## Data and files

| Term | Meaning |
|---|---|
| **XML** | The text format of every asset definition file (`assets-xml/`, `user/`). |
| **Overlay** | How user files merge over shipped assets: a user file whose `id` matches a shipped one wins, and the shipped original is never overwritten. |
| **id** | An asset's identity — the root `id` attribute, a private 8-character code (Crockford base32, e.g. `k7m2p9x4`), never the file name and never shown in the UI. DrumPersona generates one for every asset it creates or imports. |
| **schema_version** | An asset file's data-stability version, used to migrate older files safely on load. |
| **Atomic write** | Save via a temporary file + rename, so a crash mid-save never corrupts the existing file. |
| **Bar Lab** | The window that shows each bar of the song note by note, as it plays (see *The Bar Lab* in the user manual). |
| **Playhead line** | The line that moves over the bars of the Bar Lab while the host plays. With *Follow* on, the view turns the page when the line leaves the bars it shows. |
| **Note edit** | A note set in the Bar Lab (or a step kept silent there), played over the composed bar and kept through every recompose. It belongs to its bar, to that bar on every repeat, or to every bar of its part (its *scope*), and follows its part when the song changes around it. |
| **Freeze bar** | Turn a bar's notes as it plays now into note edits, so recomposing no longer changes it. |
