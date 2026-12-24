# DrumPersona asset XML formats — STYLE, PERSONA, KIT, SONG SHAPE & OUTPUT LAYOUT

Authoritative description of the shipped XML formats (style, persona, kit, song shape, output layout), matching the C++
loaders (`src/dp_model/src/io.cpp`). A generator that follows this produces
assets that round-trip: `loadX(xToXml(x)) == x`.

> **Read this before assuming a feature is missing.** The XML describes DATA;
> musical correctness (limb physics, swing, fill dynamics) is enforced by the
> **compose engine**, not spelled out in the file. See
> "Engine behaviours not visible in the format" at the end — several things a
> reader might think are absent are already done there.

---

## General rules (both formats)

- One asset per file, UTF-8, single root element, `schemaVersion="1"`.
- `id="<shortuuid>"` on the root = the asset's IDENTITY: 8 chars, Crockford
  base32 lowercased (0-9 a-z minus i,l,o,u), e.g. `7wgvytbq`. Private, unique,
  never shown. The FILE NAME (`marge.xml`) is human-readable but is NOT the
  identity. Generate a FRESH uuid for a new asset; never reuse a shipped one.
- `displayName="..."` = UI text (required).
- Cross-references use the TARGET's internal id (a shortuuid), never a file name.
- XML-escape `& < > "` in attribute text.
- Enums are case-sensitive; use the exact spellings below.

### Enums
- **Piece**: Kick, Kick2, Snare, SnareRimshot, SideStick, ClosedHat, PedalHat,
  OpenHat, HighTom, HighMidTom, LowMidTom, LowTom, FloorTom, LowFloorTom, Ride,
  RideBell, Crash1, Crash2, China, Splash, Cowbell, Tambourine, Triangle,
  CongaHigh, CongaLow, Bongo, Timbale, Maracas, Cabasa, Claves, Guiro, Agogo,
  WoodBlock, HandClap, Sticks (clicked sticks, GM2 note 31: the count-in),
  Snare2 (a second snare, played only by a part set to *Use the 2nd kick and
  snare*; GM has none, it defaults to note 40). A style never composes Snare2.
  HalfOpenHat (the hi-hat half open; default note 46, a kit without it plays
  the open hat), Ride2 (GM 59), Rototom1 to Rototom4 (high to low, default notes
  50, 48, 47, 45; a kit without them plays its highest toms), BrushSweep (a
  brush swept on the snare, default note 40; dropped on a kit without it). A
  brush tap is the snare struck with the `Brush` articulation. Pieces are saved by name, so
  this order is not a file format.
  Then the **percussion slots**, a role a kit fills with any instrument (its
  pad's `label` names it): HandDrum1Bass, HandDrum1Open, HandDrum1Slap,
  HandDrum1Mute, the same for HandDrum2 to HandDrum4, then Perc1Main, Perc1Alt
  to Perc8Main, Perc8Alt. Default notes 96 to 127 in that order (above General
  MIDI). A slot the kit lacks plays the nearest sound of the same drum, then the
  drum numbered below; a kit with no hand drum plays them on the congas, bongo
  and timbale (see the manual, section 4).
- **CountIn**: None, Sticks, Hihat · **IntroBody**: Groove, Ride
- **Limb**: LeftHand, RightHand, LeftFoot, RightFoot, Percussion (the percussion
  section beside the drummer: each piece on it is its own player, so two
  pieces on it never take a stroke from each other)
- **SectionKind**: Intro, Verse, PreChorus, Chorus, Bridge, Outro, DrumSolo,
  Breakdown, Interlude, Transition, StopTime, Generic
- **Category** (persona): Generic, Inspired, Custom
- **Articulation**: Single, Double, Bounce, Brush, Roll, Flam, Mallet
- **RudimentKind**: 11 generated in v1 (SingleStrokeRoll, DoubleStrokeOpenRoll,
  TripleStrokeRoll, SixStrokeRoll, SingleParadiddle, DoubleParadiddle,
  ParadiddleDiddle, Flam, FlamTap, Drag, SingleRatamacue) + a larger declared
  vocabulary not auto-generated in v1.

---

## 1) STYLE — `<StyleDef>` (assets-xml/styles/)

Root attributes: `schemaVersion`, `id`, `displayName`, `family` (free-text
group label), `tsNum`/`tsDen` (native meter), `subdivision`, `swing` (0..1),
`swingNote` (`8` or `16`, default `8`).

### swing: the style's own feel
`swing` leans the style's off-beats toward the triplet, at the song's tempo:
0 = straight, 1 = the off-beat on the last third. With `swingNote="8"` it acts on
the off-beat eighth of each beat, with `"16"` on the off-beat sixteenth of each
eighth; the cells around it move in proportion, so their order holds and the beats
stay. A part plays it, plays it straight, or sets its own in the Pocket tab
(`Part.shuffle`). Use it for a binary grid that swings (a reggae at 0.5, a house at
0.3 on sixteenths); a ternary `subdivision` expresses triplets exactly and needs none.

### subdivision IS VARIABLE — binary AND ternary grids
`subdivision` is the number of grid cells per **whole note** (4/4 @16 = 16
cells, 7/8 @16 = 14) and is **not fixed at 16**.
Pick it to match the groove's division:
- **16** → straight 16th grid (common 4/4 rock/pop/funk).
- **12** → ternary grid (eighth-note triplets, three cells per quarter):
  shuffles and triplet feels in x/4. **9 shipped styles already use
  `subdivision="12"`.** A 6/8 or 12/8 style needs no ternary grid: its
  eighths are already the triplet pulse, so `16` (two cells per eighth, as
  Soul Ballad) is the natural choice; 12 there gives no whole number of cells
  per eighth and playback falls back to 24 (see below).
- 24 / 48 → finer ternary grids when needed.
A `<Lane>`'s `weights` CSV length = the bar's cell count = ticksPerBar =
numerator × subdivision / denominator (see Lane below), NOT `subdivision`. A
ternary subdivision (e.g. 12) lets a shuffle or triplet style in x/4 express
triplets EXACTLY — no fake micro-time.
In a host meter the subdivision cannot divide (12 in 7/8: 7 × 12 / 8 = 10.5),
playback, export and the neutral fallback use its smallest exact multiple that
also gives whole ticks per beat (24 → a 21-tick 7/8 bar; 12 in 6/8 → 24), so
every meter plays — never silence (`playbackSubdivision`).
(Separately, `swing`/shuffle can push off-beats of a binary grid toward the
triplet at play time; see engine behaviours below. Ternary content uses a
ternary `subdivision`; swing is for binary grids that want a shuffle feel.)

### Children
- `<SupportedTimeSig num=".." den=".."/>` — meters the style can compose in
  (0+). The lanes are written cell by cell for the style's own bar, so a
  declared meter must have the same cell count (num × subdivision / den): 4/4
  @16 may declare 8/8, never 7/8 — the loader rejects it. A host meter the
  style does not declare is NOT refused: the engine re-lays the lanes (and
  their variants, velocity profiles and masks) on the host bar by the role of
  each tick (`fitStyleToMeter`, see the user manual, section 10). The style's own grouping
  is kept only where it sums to the host numerator (a 7/8 style's 2+2+3 is not
  used for an 11/8 host bar, which takes 2+2+2+2+3). A neutral fallback plays
  only outside the supported range (`meterIsSupported`: x/2, x/4 ≤ 16; x/8,
  x/16 ≤ 32).
- `<BeatGrouping><G v="2"/><G v="2"/><G v="3"/></BeatGrouping>` — group map for
  odd/compound meters. Each `<G v>` is a number of BEATS, and they **sum to the
  numerator** (7/8 = 2+2+3 = 7, validated by `BeatGrouping::isValidFor(num)`).
  NOT a number of grid cells.
- `<Lane piece="Kick" limb="RightFoot" velMin="90" velMax="110"
   weights="c0,c1,..."/>` — one voice. `weights` is a CSV of per-cell strengths
   0..1 (0 = never, 1 = always). Its length must equal the bar's cell count,
   which is **ticksPerBar = numerator × subdivision / denominator**, NOT
   `subdivision` itself. Examples: 4/4 sub=16 → 16 cells; 7/8 sub=16 →
   7×16/8 = 14 cells; 5/4 sub=16 → 20; 9/8 sub=16 → 18; 6/8 sub=16 → 12;
   3/4 sub=12 → 9. (`ticksPerBar` must be an integer, else the meter/subdivision
   pair is rejected.) `subdivision` is cells per whole note, not per bar.
   One `<Lane>` per voice.
   Optional humanisation attributes (both default off = mechanical, the old
   behaviour): `velJitter="0.3"` adds random velocity jitter on top of the
   `velMin..velMax` range (0..1, roughly ±35 velocity at 1.0). `velProfile`
   is a per-cell CSV multiplier applied to each cell's velocity (e.g.
   `velProfile="1.0,0.7,0.85,0.7"` makes cell 0 loudest); its length should
   match `weights`, extra/short entries are ignored. Final velocity is always
   clamped to 1..127.
   A lane may also carry **commutable motifs** as nested `<Variant>` children,
   turning the lane into a non-self-closing element:
   `<Lane piece="Kick" ...><Variant name="Latin" weight="3" weights="..."/>`
   `<Variant name="FotF" weight="1" weights="..."/></Lane>`. Per bar the engine
   picks ONE variant at random, weighted by `weight`, deterministically from the
   bar seed; the chosen variant's `weights` replace the lane's base `weights`
   for that bar (velJitter/velProfile/bias still apply). No `<Variant>` =
   the base `weights` play every bar (the default).
- `<FillRules lengthBars="1" density="0.5"><Piece name="Snare"/>...</FillRules>`
  — fill LENGTH + density + the pieces a fill MAY use. **Note:** fill *dynamics*
  (crescendo, tom direction, exit crash) are NOT here — they live on the PERSONA
  (see FillDefaults). The style says "how long / how busy / which pieces"; the
  drummer says "with what dynamic shape".
- `<Reach><Piece name="Kick2"/><Piece name="China"/>...</Reach>` — 0/1. The
  pieces the genre **tolerates** beyond its lanes and fill pieces (duplicates
  ignored; an unknown piece name refuses the file). They join the style's
  voices: a drummer's accents (double kick, ride bell, tambourine, the cymbal
  choice) and a tom drummer's widened fills above 60% power may use them,
  nothing else adds them. No `<Reach>` = only the lanes and fill pieces (the
  old behaviour). Written only when non-empty. A `Ride` voice brings its
  `RideBell`, like a hat brings its open and pedal strokes.
- `<Avoid><Piece name="Crash1"/></Avoid>` — 0/1. On top of the style's voices
  (lanes, fills, reach), every drummer may play the gestures every kit has:
  `Crash1` (start/end crash, cymbal accent, final hit) and `PedalHat` (the
  hi-hat foot) — `gestureCapacity`. `<Avoid>` lists the ones the genre refuses
  (Bossa (brush): no stick crash). Written only when non-empty.
- `<SuggestedPersona id="<persona-uuid>"/>` — 1 to 4; a drummer that suits the
  style (reference by internal id), starred in the drummer menu, never picked for the user.
- `<Pattern name="One drop" weight="4"/>` — 0+; the style's named patterns. A pattern is
  the `<Variant>` of that name in each lane that has one, played together (never one
  lane's variant with another's); a lane with no variant of that name plays its own
  `weights`. A bar plays the pattern its part names, else one drawn by `weight` for the
  whole part (a groove holds through a section; another part may draw another). Without
  `<Pattern>`, each lane draws its own variant every bar. Names hold none of `: ; , =`.
- `<Option name="Floor-tom drive" from="ClosedHat" to="FloorTom" cells="0,8"/>` — 0+;
  a choice the style offers a part, off until the part turns it up (0–100 %, the
  Part setup tab). Each stroke of `from`, on `cells` (ticks of the style's own bar; all
  when absent), moves to the piece `to`, or is left out when `to` is absent, with the
  part's amount as the odds; the bar is then made playable again. Cells apply only in
  the style's own meter.

---

## 2) PERSONA — `<PersonaDef>` (assets-xml/personas/)

Root attributes: `schemaVersion`, `id`, `displayName`, `category` (Generic |
Inspired | Custom), optional `description`, `menuDesc` (short tag), `recommendedKit`
(a kit uuid), `soundless` ("true"/"false", plays nothing), `energy` (0..1,
default 0.3: how far the drummer escalates above 60% power — 0 only gets
louder, 1 roughly quadruples its accents, ghosts and the style's optional hits
at full power), `role` ("percussion": a percussionist, which plays only
percussion, beside a drummer: the rhythm of the **percussion style** chosen,
in its own manner).

### Children
- `<PreferredTimeSig num=".." den=".."/>` — 0+, a preference, not a constraint.
- A persona carries no rhythm of its own: `<Percussion>` is refused. A
  percussionist's rhythm is a **percussion style**, a file of its own in
  `assets-xml/percussion/` (and yours in `user/percussion/`):
  `<PercussionStyleDef schemaVersion id displayName family [description] stepsPerBeat="4">`
  with `<SuggestedPersona id/>` for the percussionists it suits (a star in the
  picker; the first that stars a percussionist plays when none is chosen). Its
  `<Lane>`s are written like a style's (weights,
  velocities, `<Variant>`s), on a grid of `stepsPerBeat` steps a quarter, laid
  on the host bar. The lanes pick their variants **together**: a variant name
  the first lane draws plays in every lane that has one of that name, so one
  rhythm a bar (the doum and the tek of a maqsum). A variant the bar's grid
  cannot play is not drawn there: a stroke between two ticks of a binary grid
  (triplets on sixteenths), or two strokes on one tick (sixteenths on triplet
  eighths). An eighth on a triplet grid plays, swung. So `stepsPerBeat="12"`
  holds both the sixteenths and the triplet eighths, and each drum style's grid
  plays the variants it holds (a tabla's tigun on a shuffle, its chaugun on
  sixteenths). `<Meter num den>` holds the
  lanes of a rhythm of one meter (a 9/8 karsilama: 18 steps), played instead
  of the default lanes in that host meter. `<Fill>` holds the lanes a fill plays.
  A lane may instead **follow** the style's groove: `follow="kick|snare|hat|offbeat"`
  (no `weights`) takes its cells from the style's lanes on its own grid — the
  kick, the backbeat (snare, rimshot, side stick, clap), the time-keeping (hats,
  ride), or the off-beats between them (where neither kick nor snare is certain;
  the half-beats when the groove leaves none) — each weight times `amount`
  (0..1, default 1). `follow="accent"` plays on the drummer's sure kick and
  backbeat strokes, `follow="rest"` only where the drum style plays nothing (no
  kick, backbeat nor time-keeping), and `follow="lane" lane="<Piece>" [minVel]`
  where an earlier lane of the same part struck that piece, at `minVel` or more
  (the feet on the strong palmas). A lane may give a rule instead of `weights`:
  `euclid="k,n[,turn]"`, k strokes spread as evenly as can be over n steps,
  started `turn` steps in (`3,8` the tresillo, `7,12,7` the 12/8 bembé bell). A
  percussion style's lane repeats its n steps across the bar; a drum style's lane
  does not repeat, so there give n the bar's whole step count. The style carries the pattern, the player the manner. A
  percussion part the style writes itself (a Mambo's clave, congas, maracas,
  cowbell) wins over the player's lane of the same piece, or of the same role
  (one shaker: maracas or cabasa; one bell: cowbell or agogo).
- `<FillDefaults .../>` — 0/1. THE DRUMMER'S FILL DYNAMICS. Self-closing, all
  attrs optional (absent = neutral). Floats 0..1 unless noted (the plug-in shows
  them x 100: `0.35` reads 35 on screen, a `densityScale` of `0.9` reads 90%):
  densityScale, simplify, lengthVary, doubleStrokes, kickSingles, kickDoubles,
  kickCymbal, **startCrash, endCrash** (the exit accent/crash), chimes, hatEnding,
  early, openHatIntro, modulation, shuffle, uniformity, snareCrash, **tomRange**,
  **tomFocus**, snareFocus, hatFocus, ghosts, stEmph, stop, styleDrummerBalance,
  openHatOpening (0: the hat's last stroke before the fill opens; 1: it opens over
  the whole beat before);
  lengthBeats (int: a TRANSITION fill's last N beats, the groove before them; 0 =
  the whole bar; absent = 2, or 0 for a percussionist), repetitionLengthBeats
  (int, a REPETITION fill's; absent = lengthBeats), noGroove ("true"/"false"),
  **tomDirection**: Down | Up | Random (the tom trajectory in a fill),
  fillType: FreeForm | Groove | GrooveFree | BuildTom | BuildTomKick | BuildSnareTom
  (a transition fill's), repetitionFillType (the same choices, a repetition fill's;
  absent = Groove), endCymbal: Any | Crash1 | Crash2 | China | Splash (the end crash's
  cymbal; one the style does not let the drummer play falls back to the style's),
  stopMode: None | Downbeat | LastBeat | LastTwoBeats, hihatFoot: Off | Quarter | Eighth | Backbeat,
  powerProfile (the fill's Power mode): Constant (+20% throughout, default) |
  Straight | RampDown | RampDownHard | RampUp | Accented.
  (This is where "a fill isn't a flat 80s drum machine" is controlled: dynamic
  shape via the engine's fill power profile + tomDirection + end crash.)
- `<IntroDefaults countIn="Sticks" body="Groove" pickup="Roll"/>` — 0/1.
  HOW THE DRUMMER OPENS A SONG (Intro parts only). All attrs optional; absent
  = the values shown. `countIn`: None | Sticks | Hihat (the first Intro bar
  counts the band in, one stroke per pulse of the host meter; a Hihat count-in
  in a style with no closed hi-hat counts on the sticks). `body`: Groove |
  Ride (the other Intro bars: the groove, or ride time without the backbeat).
  `pickup`: None | Roll | Hit | Flam | Toms | OpenHat (the gesture on the last
  pulse of the Intro, then a crash on the next part's downbeat; None: no
  gesture, no crash). Simplify and a low fill `densityScale` step it down
  (Roll → Flam, Toms → OpenHat, then Hit, then None). The older
  `rollPickup="true|false"` still reads as Roll | None; `pickup` wins when both
  are present. A part can override all three. Unknown enum spellings are a
  load error.
- `<OutroDefaults ending="Crash" bars="1"/>` — 0/1. HOW THE DRUMMER ENDS A SONG
  (the song's last part). `ending`: Hit (a kick on the downbeat after the last
  bar) | Crash (kick and crash) | Stop (kick and snare, no cymbal) | Big (a crash
  on each ending bar's downbeat and a tom roll that grows over them, then a last
  kick and crash) | Fade (the ending bars softer and simpler, no fill, no final
  hit). `bars`: 1..4, the song's last bars the ending plays in (within the last
  part); it shapes Big and Fade, the others play the groove and a one-beat fill.
  Absent = Crash over 1 bar; any other `bars` value is a load error. The last
  part can override both. Simplify steps it down (Big → Crash from 0.5,
  everything but Fade → Hit from 0.9).
- `<Element kind="..." enabled="true" frozen="false" ...>` — the "personality",
  0+, AT MOST ONE per kind. Kinds + their attrs/children:
  - `Feel` timingStdMs powerVary, optional `strengthFactors="strong,medium,weak"`
    (0..4 each, default `1,1,1`: a stroke sits its piece's pocket × the factor of
    its tick's metric strength — strong on a beat, medium on the eighth between,
    weak on the other subdivisions);
    `accentuation="0..1"` (default 0): the hand marks the beat -- the eighths between the beats
    up to 30 % softer and the sixteenths up to 50 % softer, on the hi-hat or ride;
    children `<Pocket piece="Snare" ms="-5"/>` (0+)
  - `LeadHand` threshold routeTo="<Piece>", optional `foot` (Off | Quarter |
    Eighth | Backbeat, default Off): the pedal-hat chick the left foot plays once
    the hand has left the hi-hat
  - `Reduction` curve
  - `GhostLayer` density syncopation [toms] (0..1, default 0: ghost notes on the floor and low tom too, on the beat's last partial, up to one a beat)
  - `AutoCrossStick` threshold
  - `AutoRimshot` threshold routeTo="<Piece>"
  - `Redirection` from="<Piece>" to="<Piece>" [whenPowerAbove]
  - `Rudiment` limb0="<Limb>" limb1="<Limb>"; children `<Preferred name="<RudimentKind>"/>` (0+)
  - `TomPattern` priority (0..255) [roll="0.3"] [amount="0.5"]; children
    `<Step tick="0" piece="HighTom"/>` (0+). roll = density 0..1 of extra tom
    hits woven into the groove; amount scales their velocity. May also carry
    `<AltPattern name="Cascade"><Step.../></AltPattern>` children: named
    alternate melodic motifs. When present, the engine picks ONE motif per bar
    (uniformly over the base pattern + all AltPatterns, deterministically from
    the bar seed), so the tom line varies bar to bar instead of repeating one
    frozen shape. No AltPattern = the base pattern every bar.
  - `TomRedirect` from="Hat|Snare" toTom="<Piece>" threshold="0.6" — at/above
    the power threshold, moves the hi-hat or snare line onto a tom.
  - `Flam` amount="0.5" minVel="100" — gives strong (vel >= minVel) left-hand
    snare/tom hits a flam (a soft grace note on the same tick, 25 ms ahead),
    with probability amount.
  - `Accent` cymbals openHats extraKicks trailingToms doubleKick rideBell
    layers hatChatter gallop throwIns leadingHats (doses 0..1, absent = 0) minPower (0..1, default 0.4) — the
    drummer's additive ornaments: a crash on a kick beat (at most one per bar;
    which cymbal is picked among those the style has: Crash1 most often,
    Crash2 and China more as power rises, Splash more at low power), open hats
    on off-beats (mostly the last one), a 16th kick next to a kick (at most two
    per bar), a descending tom run after the last backbeat. `doubleKick`: a run
    of kicks on consecutive ticks alternates onto `Kick2` (left foot, no note
    added), gated per run; needs `Kick2` in the style's voices. `rideBell`: a
    ride hit on a beat becomes `RideBell` (two per bar at most). `layers`: a
    `Tambourine` on the 8th off-beats the left hand leaves free (six per bar
    at most). Nothing below minPower. Above 60% power the doses grow with the
    drummer's `energy`; the global/per-part Accents setting scales them
    (0–200%). `gallop`: a kick right before a backbeat snare, where the foot is free
    (two a bar at most). `throwIns`: one small figure a bar at the end of a beat, a soft
    snare then the high tom on the beat's last sixteenth, where the left hand is free. `leadingHats`: the hat (or ride) stroke just before a backbeat snare opens, leading into it.
    Always inside the style's voices and the bar. `hatChatter`: soft
    closed (some open) hi-hat sixteenths slipped between the hat's eighths,
    on a straight sixteenth grid and a free right hand.
  - `Pulse` piece="<Piece>" mode="add|skip|keep" where="beats|backbeat|beat3|offbeats|all"
    [velocity="0.8"] — 0+ (told apart by `piece`): a piece added, skipped, or kept alone (every
    other piece skipped) at places the host meter defines: its beats (each beat in x/2 and x/4,
    each group head in x/8 and x/16), every other beat from the second (the backbeat), the
    third beat, the off-beats (the "and" of each beat, the last triplet of a beat cut in three,
    the pulses inside each group of an x/8), or everywhere (not with `add`). Applied after the
    accents and `Linear`, so nothing puts back what it took out; never on a fill. An added
    stroke takes its limb's cell (an open hat added on the off-beats replaces the closed one).
  - `Cross` strokes="6" (2..32) — cross rhythm: the time hand (the hi-hat or the ride it
    was keeping time on) plays that many even strokes per bar against the host meter's
    beats, the first one accented; the kick and the snare keep the meter. Six in 4/4 on a
    triplet grid are quarter-note triplets (three against two). On a grid the bar does not
    divide by `strokes`, it plays a figure of three cells from each bar line instead (dotted
    eighths on sixteenths). Applied after `Linear`, never on a fill.
  - `Linear` amount="1.0" — linear playing: a hi-hat or ride stroke on a tick
    the kick or the snare strikes steps aside, with probability amount (the
    drums themselves are never touched).
  - `Cycle` bars="2" (1..16) — the groove repeats a cell of that many bars
    through each part (bar `pos` takes the seed of `pos % bars`); the part's
    fill still closes it.
  - `Bias` piece="<Piece>" allowedTicks="1,1,0,..." — a per-piece mask of which
    cells that voice may keep (0 drops it there); missing/short = all allowed.
    The user-facing label for this element is **Zone** (it filters where in the
    bar the voice plays); the XML tag and internal type stay `Bias`.
- `<Moods>` — 0..1, the drummer's **moods**: its other ways of playing, in this same file.
  Each `<Mood id=".." [name=".."] [section="Chorus"] [powerBias=".."] [densityScale=".."] [halfTime="true"]>`
  holds patches that name only what they change:
  - `<Element kind=".." attr=".."/>` — the drummer's element of that kind, with these
    attributes set (the same names and ranges as above); child `<Step>` / `<Pocket>` /
    `<Preferred>`, when given, replace the element's. An element the drummer does not have
    is added. `enabled="false"` switches one off. `Redirection` and `TomRedirect` are
    matched by `from`, `Bias` by `piece` (a different one is added).
  - `<Fill attr=".."/>` — the `<FillDefaults>` attributes it sets.
  - `<Percussion piece=".." scale=".."/>` — a percussionist's: every groove lane of that
    piece (its variants and its `<Meter>` lanes, not the fill) has its weights, or its
    `follow` share, times `scale` (≥ 0), never past 1. `0` mutes it; `4` turns a light
    0.25 cell into a sure stroke. On a percussion style with no lane of that piece
    it does nothing.
  - `powerBias` −1..1 is added to the power; `densityScale` (default 1.0) multiplies the
    density: <1 thins, >1 makes the style's optional hits and busier lane variants more
    likely (never a hit where the style has none).
  - `halfTime="true"` plays the groove in half time, as a part's own Half time does.
  - `cymbals="none"` plays no cymbal at all, in every pass (groove, fills, count-in, the
    crash a fill lands, the ending): the hi-hat and ride strokes on the cowbell on the beats
    and on the highest tom elsewhere (all on the tom when the kit has no cowbell), each crash
    as the lowest tom and the kick together, the hi-hat foot a soft cross-stick when the left
    hand is free. A locked part keeps what it froze.
  - `swell="4"` (2..16) plays each part in waves of this many bars: from the part's first
    bar, each wave rises from 0.4 under the Power dial (and 60 % simplified) to 0.1 over it
    (as composed), then its last bar is one big hit on the downbeat (the kick and a crash,
    else the lowest tom) and silence; the next wave starts again soft.
  - `phrase="3/4"` [`phraseLimbs="all|feet|hands"`] phrases the groove over the bar, as a
    part's own *Phrase over the bar* does (1..32 over 2, 4, 8 or 16); a part that sets its
    own phrase wins.
  - `section` — a **section mood**: it plays in every part of that kind (`Intro`, `Verse`,
    `PreChorus`, `Chorus`, `Bridge`, `Outro`, `DrumSolo`, `Breakdown`, `Interlude`, `Transition`,
    `StopTime`, `Generic`), on top of
    the song's mood. At most one per section; `id`s are unique in the file.
  A mood that does not read (an unknown kind, a bad value) refuses the whole file.

---

## 3) KIT — `<KitDef>` (assets-xml/kits/, and your own kits in `user/kits/`)

```xml
<KitDef schemaVersion="1" id="vj5e4wp4" displayName="Standard" kind="DrumOnly">
  <KitPiece piece="Kick" gmNote="36"/>
  <KitPiece piece="FloorTom" gmNote="90" label="Taiko"/>
  <PadRoute piece="Kick2" mode="Muted"/>
  <PadRoute piece="HighTom" mode="Redirect" to="FloorTom"/>
</KitDef>
```

- `<KitPiece piece gmNote [label]>` — a pad that plays. `gmNote` is the MIDI note
  it sends (0..127, before the bridge); `label` (optional, up to 40 bytes) is the
  name the pad shows instead of the piece's own. `tune` (optional, 0..1, default
  0.5) is the kit's own tuning of the pad over its sound: 0 an octave down, 1 an
  octave up, for every engine (the mixer card's Tune adds to it). A kit of deeper
  toms is the same sounds with their tune lowered: no sample is copied.
  Inside it, `<Articulation name note [patch]/>` (at most once per name) gives the
  pad's `Brush` or `Mallet` stroke its own MIDI note and, with `patch`, its own
  internal sound. A brush or mallet stroke on a pad without one plays as the plain
  stroke, at the velocity its style wrote. In the catalogue, `<Key piece articulation key/>` does the
  same for a kit's file.
- `<PadRoute piece mode [to]>` — what happens to a piece the kit does NOT play.
  `mode="Muted"`: its hits are dropped. `mode="Redirect"` with `to=<Piece>`: its
  hits are played on that pad (which must be a `KitPiece`). A piece with neither
  is absent: the drummer uses the nearest stand-in (no hi-hat: the ride; no ride:
  the lowest tom; a missing tom: the nearest tom).
- A route that cannot work (on a piece that plays, twice for one piece, or a
  redirect to a pad the kit lacks) is dropped when the kit loads, not an error.
  An unknown `piece` or `mode` refuses the file.
- The kit editor writes this format (Save as new kit); the project stores the
  retouched kit in the same form (`dp_kitedit`).

## 4) SONG SHAPE — `<SongShape>` (assets-xml/shapes/, and yours in `user/shapes/`)

A song shape is what the Song wizard starts from: the parts of a song, in order,
and optionally the style and drummer of the whole song. The examples ship in
`assets-xml/shapes/`; *Save as a shape…* writes yours to `user/shapes/`.

```xml
<SongShape schemaVersion="1" id="w6ffabmx" name="Jazz song" style="htecyscm" drummer="ghhnxejg">
  <Part kind="Intro" bars="4" reps="1"/>
  <Part kind="Verse" bars="8" reps="4"/>
  <Part kind="Outro" bars="4" reps="1"/>
</SongShape>
```

- `name` — what the wizard's menu shows. `style` and `drummer` (optional) are
  asset ids: when present, Create the song picks them for the whole song; when
  absent, the song keeps its own. A part's own style or drummer is never in a
  shape (it is set on the main screen).
- `<Part kind bars reps>` — `kind` is a `SectionKind` (Intro, Verse, PreChorus,
  Chorus, Bridge, Outro, Breakdown, Interlude, Transition, StopTime, DrumSolo,
  Generic); `bars` and `reps` are 1..64. At most 128 parts.
- How the parts link (same settings, same notes, independent) is a choice made
  in the wizard, not part of the shape.
- `shapes.xml` in the data folder (`<ShapePicks lastUsed=".."><Star id=".."/></ShapePicks>`)
  keeps the starred shapes and the one used last; it is per computer, not per project.

## 5) OUTPUT LAYOUT — `<OutputLayoutDef>` (assets-xml/layouts/, and yours in `user/layouts/`)

Where a layer's pads play among the plug-in's 16 stereo outputs, and each
output's effects. Loader: `src/dp_model/src/output_layout.cpp`. The Outputs
window writes this format (*Save layout as…*); the project stores a retouched
layout in the same form (`dp_layoutedit_d`, `dp_layoutedit_p`).

```xml
<OutputLayoutDef schemaVersion="1" id="y0jjasd1" displayName="Acoustic kit, studio" layer="Drums"
                 description="Kick, snare, toms, hi-hat and cymbals apart, a shared room on output 6.">
  <ForKit catalogId="4qkz8w2d"/>
  <Output number="1" name="Kick" compressor="0.5"/>
  <Output number="2" name="Snare" compressor="0.4" reverbType="Plate" reverbSize="0.35" reverbLevel="0.2"
          midiChannel="2"/>
  <Output number="6" name="Room"/>
  <SharedReverb type="Room" size="0.6" level="1" output="6"/>
  <Route family="Kick" output="1" shared="0.1"/>
  <Route family="Snare" output="2" shared="0.25"/>
  <Route family="Other" output="5" shared="0.2"/>
  <Pad piece="SideStick" output="4"/>
</OutputLayoutDef>
```

- Root: `id`, `displayName` (the picker's text), `description` (optional),
  `layer` = `Drums`, `Percussion` or absent (either layer; the picker of a layer
  shows only the layouts for it and those for either).
- **Output numbers count from the layer's first output** (drums 1, percussion 9
  by default, set in the window): `number="2"` on a layer starting at 9 is the
  plug-in's output 10. A number past output 16 plays on 16.
- `<ForKit catalogId>` (any number): the catalogue kits it is made for, by the
  catalogue id an installed kit keeps (`KitDef` origin). The picker stars the
  layout for those kits; it is never chosen by itself.
- `<Output number [name] [volumeDb] [compressor] [reverbType] [reverbSize]
  [reverbLevel] [room] [midiChannel]>` — an output's own settings (absent: the
  main output strip's). `number` 1..16 (one line a number, the last wins);
  `volumeDb` −30..+6 (default 0; −30 is silence); `compressor` 0..1 (0);
  `reverbType` Plate | Room | Hall | Gated (Room); `reverbSize` 0..1 (0.4);
  `reverbLevel` 0..1 (0, no reverb); `room` 0..1 (1): how much of its pads'
  shared sends reaches the shared reverb; `midiChannel` 1..16, 0 or absent =
  the layer's channel.
- `<SharedReverb [type] [size] [level] [output]>` (at most one; absent: none) —
  a reverb all the layer's outputs can send to, its return added to `output`
  (1..16, default 1) before that output's effects. `type` Room, `size` 0.6,
  `level` 1 by default.
- `<Route family output [shared]>` — every pad of a family on `output`;
  `shared` 0..1 is its send into the shared reverb (× its output's `room`).
  Families: `Kick` (kicks), `Snare` (snares, rimshot, side stick, brush sweep),
  `Toms` (toms and rototoms), `HiHat`, `Cymbals` (rides, crashes, china,
  splash), `HandDrums` (the 4 hand-drum slots, congas, bongo, timbale),
  `Percussion` (the 8 percussion slots, cowbell, tambourine, triangle, shakers,
  claves, guiro, agogo, wood block, hand clap), `Other` (the rest, and any
  family with no line of its own).
- `<Pad piece output [shared]>` — one pad on its own output; it wins over its
  family's line.
- **Where a pad plays**: its `<Pad>` line, else its family's `<Route>`, else
  `Other`'s, else output 1 with no shared send.
- **Not in the file**: a pad's send to its output's reverb (each mixer card's
  *Rev*, saved with the project), so a layout never changes how wet a kit is.
- An unknown `family` or `piece` leaves the line out; a value out of range is
  held at its limit; a `schemaVersion` above 1 refuses the file.
- Every kit of the shipped catalogue (`assets-xml/catalog/`) must have a layout
  that names it in a `<ForKit>`: a test fails otherwise.

---

## Engine behaviours NOT visible in the format (already done)

A reader of the XML cannot see these, but the compose engine enforces them —
do NOT assume they are missing:

1. **Limb physics / conflict resolution.** After composition,
   `resolvePlayability` (dp_compose) enforces **at most one strike per limb per
   tick** (per piece on `Percussion`) (highest priority wins, the rest are dropped), and spreads co-tick
   strikes on different limbs by ≥1 ms. A probabilistic Lane set cannot produce
   "the right hand hits hat AND ride on the same tick" — the resolver removes it.
   Timing jitter (Feel, pocket vary) never pulls a limb's stroke more than
   15 ms per grid tick closer to that limb's previous stroke, across bar lines
   too (`limitLimbJitter`), so humanising never makes a lurching double kick.
   A fill that plays always strikes its first beat.
6. **A voice the style lacks is substituted, not dropped** (no
   hi-hat → the ride, no ride → the lowest tom). A routed stroke (Redirection,
   the fill's snare focus) goes to its family, then hat ↔ ride → lowest tom,
   snare → highest tom, tom → snare, crash → ride. A tom pattern, a TomRedirect
   and a drummer's fill toms land on the style's nearest tom, or do not play.
   An ornament defined by its piece (snare ghosts, snare crash, chimes, hat
   ending, open hat intro) is dropped when the style lacks that piece.
2. **Swing / shuffle.** `applyShuffle` pushes a binary grid's off-beats toward
   the triplet at play time (8th or 16th shuffle, depth-controlled). Jazz/blues
   shuffle feel does not need fake micro-timing; ternary content uses a ternary
   `subdivision` (12/24) instead.
3. **Fill dynamics.** The engine applies a **fill power profile**
   (Constant / Straight / RampDown / RampDownHard / RampUp …) = crescendo /
   decrescendo over the bar, plus `tomDirection` (tom trajectory) and
   `startCrash`/`endCrash` (entry/exit accent) from the persona's FillDefaults
  (or the part's Fill tab).
4. **Power, reduction and escalation.** Below 60% power `Reduction` thins the
   groove step by step (cross-stick, then ghosts/open hats, then snare to kick,
   then hats only; `curve` sets how long the drummer holds on). From 60% up the
   whole groove plays, and the drummer's `energy` raises its accents, ghosts and
   the style's optional hits. A section's `densityScale` > 1 also makes the
   style's optional hits and busier lane variants more likely.
5. **Intro.** From the drummer's `IntroDefaults` (or the part's override): the
   first Intro bar is the count-in (no fill), the other Intro bars are the
   groove or a ride body, the last Intro bar plays the `pickup` gesture on the
   last pulse (no fill), and the next part opens on a crash (plus a kick if the
   style has one). Pulses follow the HOST meter: quarters in x/4, dotted
   quarters in 6/8 · 9/8 · 12/8, beat groups in odd x/8 (7/8 = 2+2+3). The roll,
   hit and flam use the snare, else side stick, high-mid tom or floor tom; a
   Toms pickup with no toms rolls, an OpenHat with no open hat hits the snare —
   never a voice the style lacks. A Soundless drummer plays none of this.
6. **Simplify.** The global (automatable) or per-part Simplify takes notes out
   of the composed groove, never changing a velocity: ghosts, toms and
   ornaments first, then open hats and 16ths, then kicks and the timekeeper's
   eighths. The kick and crash on the downbeat, and the snare and timekeeper on
   the pulses, always stay. A fill (and its `simplify` dial) steps down with it:
   at most 2 beats from 0.25, 1 beat and a single tom from 0.5 (no S/T
   emphasis), density x (1 - simplify), tomFocus x (1 - simplify), snareFocus at
   least the simplify (a percussionist keeps its whole figure). Fills stop above
   0.85 (the landing crash stays). A
   locked part ignores it.
7. **Ending.** From the last part's drummer `OutroDefaults` (or the part's
   override), stepped down by Simplify, inside the song's last `bars` bars; the
   song's last bar takes a one-beat fill (a percussionist's own figure; no fill
   in a Big ending's bars, whose roll stands for it, nor before a Fade).
   An Intro's groove is at least 0.5 simplified (no ghost, tom, ornament, open
   hat, 16th or off-beat kick). A fill that may sound (density above 0) always
   plays its first beat, even when its sparse roll drew nothing.

## Future improvement (noted, not a bug)

- **Hand alternation / lead hand (R-L-R-L).** The model has rudiment profiles
  and a `Rudiment` element declaring the limb pair, but there is no systematic
  alternation rule giving fast repeated figures a natural strong/weak-hand
  velocity+timbre asymmetry. This is an EXPRESSIVITY refinement, not a
  correctness gap (nothing impossible is produced today). Candidate for a future
  pass; would live in the compose engine, not the XML format.
