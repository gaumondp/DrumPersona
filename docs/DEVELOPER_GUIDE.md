# Developer guide — editing XML assets

How to create your own style, drummer (persona), kit, bridge or output layout by
hand-editing **XML data files** — no code, no rebuild. Every format, field by
field: [`ASSET_XML_FORMATS.md`](ASSET_XML_FORMATS.md). For the shipped catalogue see
[`DRUMMERS_AND_STYLES.md`](DRUMMERS_AND_STYLES.md); for the UI theme see
[`THEME.md`](THEME.md).

## Where your files live

Your files live in the **user directory**, separate from the shipped library,
and are never overwritten by a software update. They are in
`user/{styles,personas,kits,bridges,shapes,layouts}/` of the data folder, one per system (macOS
`~/Library/Application Support/DrumPersona`, Windows `%LOCALAPPDATA%\DrumPersona`,
Linux `~/.local/share/DrumPersona`); [`FILES_AND_REMOVAL.md`](FILES_AND_REMOVAL.md) lists
every file DrumPersona writes.

An asset's identity is its **`id` attribute**, never its file name. The id is a
short private code — 8 characters, Crockford base32 lowercase (digits and
letters without `i l o u`), e.g. `k7m2p9x4` — and it is never shown in the UI:
the pickers display `displayName`. The file name only organises your folder;
rename it freely. A DAW project remembers the id, so do **not** change the id
of an asset a project uses.

- **New asset:** give it a fresh id of that form. When DrumPersona creates or
  imports an asset (drummer editor, MIDI import), it generates one for you.
- **Override a shipped asset:** copy its file into `user/` and keep its id. A
  user file whose id matches a shipped one **wins** (overlay); the shipped
  original stays embedded in the binary (`BinaryData`) and is never modified.
- References between assets (`<SuggestedPersona id>`, `recommendedKit`) use ids
  too.

Reopen the plug-in after editing.

## The XML shape

Each asset is one root element whose attributes are scalar fields and whose
children are the repeated parts (lanes, elements, section colours…). A style:

```xml
<StyleDef schemaVersion="1" id="q3h8w2ne" displayName="My Groove" family="Rock"
          tsNum="4" tsDen="4" subdivision="16" swing="0.0">
  <SupportedTimeSig num="4" den="4"/>
  <!-- BeatGrouping only for odd meters, summing to the numerator:
       <BeatGrouping><G v="2"/><G v="2"/><G v="3"/></BeatGrouping> for 7/8 -->
  <Lane piece="Kick"  limb="RightFoot" velMin="90" velMax="110"
        weights="1,0,0,0,0,0,0.3,0,1,0,0,0,0,0,0.3,0"/>
  <Lane piece="Snare" limb="LeftHand"  velMin="90" velMax="115"
        weights="0,0,0,0,1,0,0,0,0,0,0,0,1,0,0,0"/>
  <FillRules lengthBars="1" density="0.5">
    <Piece name="Snare"/><Piece name="HighMidTom"/><Piece name="Crash1"/>
  </FillRules>
  <SuggestedPersona id="7wgvytbq"/>  <!-- Marge (assets-xml/personas/marge.xml) -->
</StyleDef>
```

The `weights` attribute is a comma-separated list; its length must equal the
bar's tick count (`numerator/denominator × subdivision`, e.g. 16 for 4/4 at
subdivision 16, 14 for 7/8). Odd meters (5, 7, 11, 13) must carry a
`<BeatGrouping>` summing to the numerator. All piece notes stay within General
MIDI (35–81).

A drummer (persona) has always-on `<Element>`s and optional **moods** (its other
ways of playing, here a section mood for the chorus):

```xml
<PersonaDef schemaVersion="1" id="z5c1r9tb" displayName="My Drummer"
            category="Custom" description="Your own words." menuDesc="Short line">
  <PreferredTimeSig num="4" den="4"/>
  <Element kind="Feel" enabled="true" frozen="false" timingStdMs="10.0" powerVary="0.12"/>
  <Element kind="GhostLayer" enabled="true" frozen="false" density="0.4"/>
  <Element kind="AutoCrossStick" enabled="true" frozen="false" threshold="0.35"/>
  <Element kind="LeadHand" enabled="true" frozen="false" threshold="0.80" routeTo="Ride"/>
  <Moods>
    <Mood id="c4h7ru5x" section="Chorus" powerBias="0.15" densityScale="1.1">
      <Element kind="GhostLayer" density="0.2"/>
    </Mood>
  </Moods>
</PersonaDef>
```

A **Soundless** drummer (plays nothing) is just `soundless="true"` with no
elements — see `assets-xml/personas/soundless.xml`.

### Personality elements

`Feel` (pocket + timing variance), `GhostLayer`, `AutoCrossStick`,
`AutoRimshot` (threshold + target), `LeadHand` (hat → ride/crash above a
threshold; an open hat if the style has no such cymbal), `Reduction`,
`TomPattern`, `Redirection`, `Bias`, `Rudiment`, `TomRedirect`, `Flam`, `Accent`
(additive ornaments: crashes, open hats, kick pushes, tom runs, double kick,
ride bell, tambourine layer). Each can be
`enabled` / `frozen` independently; at most one of each type per persona. The
root `energy` attribute sets how far the drummer escalates above 60% power.
Tune both with `dp_render --drummer <you> --power 0.6` vs `--power 1.0`.
A style only ever voices the pieces in its lanes + fill pieces + its `<Reach>`,
plus the crash and hi-hat foot every drummer has (`gestureCapacity`) minus its
`<Avoid>` (capacity filter), so an element cannot add a genre voice the style
does not declare.
To let a genre use a bigger kit, add the pieces to the style's `<Reach>`; to
make a drummer use them, give its `Accent` a `doubleKick` / `rideBell` /
`layers` dose (a tom drummer's fills widen to the reach's toms on their own
above 60%). Measure with `dp_render --style <s> --drummer <d> --kit full_gm
--power 0.7` vs `--power 1.0` and `--json` (count the pieces per bar).

### Moods

A mood names only what it changes; the rest is the drummer. A **section mood**
(`section="Chorus"`) plays in every part of that kind, on top of the song's mood.
`powerBias` −1..1 shifts the power; `densityScale` 1.0 unchanged, <1 thins, >1 makes
the style's optional hits and busier lane variants more likely. The full syntax is in
`docs/ASSET_XML_FORMATS.md`. Give each mood a fresh short id (8 characters, as the
drummer's own). Hear it with `dp_render --drummer <you> --structure Verse:4x1,Chorus:4x1`.

A **song mood** (a `name`, no `section`) is one the user picks, for the song or a
part. Name it for what it changes (*Ride time*, *Floor tom groove*): the name is
shown through the translation tables, so give it a French and a Spanish line in
`src/plugin/Source/Localisation.h` (`tools/i18n_lint.py` reads the shipped moods'
names). A percussionist's mood scales the lanes of one instrument with
`<Percussion piece=".." scale=".."/>` (0 mutes it).

A shipped song mood must keep its promise: `src/dp_rt/tests/shipped_moods_test.cpp`
maps each name to a count it raises or lowers (Ride time: ride strokes; Palmas only:
fewer cajón strokes) and plays the drummer with and without it over every shipped
style; a name it does not know fails. Add the name there when you add one. Compare
by ear and by numbers with `dp_render --drummer <you> --mood all --summary`.

## Output layouts

An output layout spreads a layer's pads over the 16 outputs and sets each
output's effects (format: [`ASSET_XML_FORMATS.md`](ASSET_XML_FORMATS.md), section 5).
The easiest way to make one is the Outputs window (*Save layout as…*, into
`user/layouts/`); by hand:

1. Copy a shipped layout from `assets-xml/layouts/` and give it a fresh `id`.
2. Set `layer` (`Drums` or `Percussion`, or leave it out for either) and the
   `<Route>` lines by family; add a `<Pad>` line for a pad that leaves its
   family (a side stick on the hi-hat's output, say).
3. Name an `<Output>` only where it differs from the main output strip:
   compressor, reverb, volume, MIDI channel. A pad's reverb send is not in the
   layout: it is each card's *Rev*.
4. For a kit of the catalogue, add `<ForKit catalogId="…"/>` with the kit's `id`
   in `assets-xml/catalog/drumpersona-kits-index.xml` (the id an installed kit
   keeps). The picker then stars the layout for that kit.

A kit added to the shipped catalogue needs a shipped layout that names it: the
`[layout]` test of `dp_model_tests` fails until one does.

## Naming rules

No real artist, band or song names. A `Custom` persona is yours and never ships with the product.

## A drummer from a folder of drum MIDI recordings

Put the `.mid` files of ONE player in a folder outside the repository (the file
names may carry real names).

1. **Measure what is there** — meters, pieces (sampler articulations decoded),
   density, how repetitive the bars are, timing:

   ```
   python3 tools/midi_drum_report.py <folder>
   ```

   Read the timing lines with care: a plain spread mixes quantized clips,
   grace-note figures (big offsets landing on a 32nd) and real feel. The
   *robust* and *core* numbers separate them.
2. **Extract the measured traits** with the plug-in's own "From MIDI…" path
   (same parser, same analysis, fresh private id):

   ```
   src/build/plugin/dp_drummer_from_midi --name <Name> --out new.xml <folder>
   ```

   It fills `Feel` (pocket, timing, powerVary), `GhostLayer`, `LeadHand` /
   `AutoCrossStick` when the right hand or the snare articulation says so, and
   rough fill estimates. `densityScale` is an extrapolation, not a measurement.
   Only General MIDI notes are counted: sampler articulations (the report
   lists them, e.g. Superior Drummer 3 half-open hats) are invisible to it, so
   cross-check a `LeadHand` against the report's hi-hat vs ride counts — a
   right hand moved to the ride (or, on a style without a ride, to an open-hat
   wash) is the most audible mistake a drummer can make.
3. **Author the rest by hand** in `assets-xml/personas/<name>.xml`:
   `category` + `description` (no real names), `PreferredTimeSig` from the
   report's meters, `energy`, `FillDefaults`, the habit elements, section
   overrides, `recommendedKit` (add a kit under `assets-xml/kits/` if none
   fits — a kit may route a piece to another GM sound, e.g. cowbell → clap).
   Prefer the robust timing over the raw one when the clips mix quantized and
   played takes.
4. **Check and listen** — every style at several powers, a side-by-side with
   other drummers, and `.mid` renders at the recordings' tempi:

   ```
   src/build/dp_tools/dp_render --style all --drummer <name> --check
   src/build/dp_tools/dp_render --style all --drummer <name> --power 1.0 --check
   src/build/dp_tools/dp_render --style prog_5_4 --drummer all --summary
   src/build/dp_tools/dp_render --style prog_5_4 --drummer <name> --bpm 188 --mid <name>.mid
   ```

   The summary's columns are averages: also count the PIECES actually played
   at low, default (0.7) and full power (`--json -`, then tally `piece`), and
   make sure each voice the drummer should keep (closed hi-hat, snare…) is
   still there.

5. **Update the counts** the tests and docs assert (`shipped_assets_test.cpp`,
   README, `DRUMMERS_AND_STYLES.md`).

## A style from a family of drum MIDI recordings

Repeatable recipe (it built the six newer Post-Punk styles). Group the `.mid`
files that share ONE groove (same meter, same feel); measure them first with
`tools/midi_drum_report.py` to find the groups.

1. **Merge the hit positions** with the plug-in's own "Import from MIDI…" path:

   ```
   src/build/plugin/dp_style_from_midi --name <Name> --family <Family> --out draft.xml a.mid b.mid ...
   ```

   Each file is imported as the plug-in does (drums channel only, the song's
   main meter; a pickup bar in another meter is ignored), then a piece's
   weight on a step is its mean over the files, so the family's common groove
   stands out and no single song is copied. A file in another meter is refused.
2. **Author the style** in `assets-xml/styles/<name>.xml` from the draft — the
   draft is positions only (a quantized MIDI at one velocity says nothing about
   feel): drop the noise lanes (weights under about 0.1), put each piece on the
   right limb, write `velMin`/`velMax`, `velJitter`, a `velProfile` with the
   backbeat accent, two or three `<Variant>`s per main lane (sparse / base /
   busier), keep some optional cells (0 < w < 1) so Power has room, then
   `FillRules`, `Reach`, `SuggestedPersona`, a fresh 8-character id, and a
   genre/technique name (never a song title).
3. **Check** with `dp_render --style <stem> --drummer all --check` at several
   powers and with `--sig 7/8 --require-groove`, compare `--summary` at
   `--power 0.3` and `1.0`, then update the counts (step 5 above).

## The song-structure editor (per-part settings)

The song structure is edited **in the plug-in**, under *Song structure*. Each
row carries the part's structure — kind, bars, repeats, link, lock, order — and
the Part panel (its tabs Part setup, Pocket, Habits, Fill) carry the rest of
the selected part; the user manual (sections 6 to 12) describes them. All of it
is **saved with the DAW project** (`serializeStructure`: one `:`-separated
record per part, the part's uid, lock and frozen notes included). A transition
fill plays on the last bar of each part. The Bar Lab (`BarLab.h`) shows each
bar through `DrumPersonaProcessor::barsForView`, the export's compose path; each
note's `Event::origin` (groove, accent, fill) colours it.

`PartRow::columns` is the single layout of a row; the editor paints the column
headers from it, so a new column is added in one place.

## Checking a style or drummer without a DAW: `dp_render`

`dp_render` (built with the tests, `src/build/dp_tools/dp_render`) renders a song
through **exactly** the playback path — the same composer, scheduler and `.mid`
rule as the plugin — with no JUCE and no host:

```
# one metrics row per drummer on a style: notes/bar, kick/snare/hat/tom/cymbal
# per bar, velocity spread, ghosts, flams, fills, distinct bars, feel in ms
src/build/dp_tools/dp_render --style basic_rock --drummer all --summary

# hard invariants over every style x drummer (what CTest runs)
src/build/dp_tools/dp_render --style all --drummer all --check

# what the plugin would export, for a closer look or a listen
src/build/dp_tools/dp_render --style odd_7_8 --drummer terry --json song.json --mid song.mid
```

Options: `--structure demo|Verse:4x2,Chorus:4x1`, `--power`, `--perc`,
`--timing`, `--bpm`, `--sig 7/8` (play the style under a host meter), `--mood
ID|NAME|all` (play the drummer's song mood; `all` renders each drummer as written
and once per song mood, which is what CTest checks), `--phrase N/D` (every part phrases
its groove over the bar in that meter). IDs are
file stems or asset ids. Edit a style or drummer XML, re-run, compare the rows:
that is the loop for tuning assets. `--check` failures name the style, drummer,
bar and invariant; `DP_RENDER_MAX_FAILS=N` prints more of them.
