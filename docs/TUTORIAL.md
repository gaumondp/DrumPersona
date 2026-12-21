# DrumPersona — Tutorial

A five-minute first run, then **two complete worked examples**. DrumPersona
composes the drums as MIDI (Musical Instrument Digital Interface: the notes)
that you route to a drum sampler; four of its kits also make a sound of their
own, so you can hear it at once. To install it, see the **Download** section of
the [`README`](../README.md). For what any control or abbreviation means, see
[`GLOSSARY.md`](GLOSSARY.md); for the full reference, see [`MANUAL.md`](MANUAL.md).

## 1. Load it and route the MIDI

1. Add DrumPersona on an instrument track in your DAW (Digital Audio
   Workstation — your host, e.g. Reaper or Logic).
2. Route its **MIDI output** to the track that holds your drum sampler
   (Steven Slate Drums, Superior Drummer, or any General-MIDI drum kit). In
   Reaper: set the sampler track's input to the DrumPersona track's MIDI output.
3. Leave the **MIDI map** on **General MIDI (channel 10)** unless your sampler
   needs a specific one (several sampler presets are shipped).

To listen without a sampler, pick the **eKit-Persona-1** kit instead: it plays
its own FM sound (frequency modulation, as a Yamaha DX7 makes it), no routing
needed.

## 2. Pick a style and a drummer

- **Style** = the song's groove (what a genre plays): Basic Rock, Blues Shuffle,
  Bossa Nova, Odd 7/8, …
- **Drummer (persona)** = how a drummer plays it: Marge (laid-back), Grid (a
  metronome), Wilde (wild), Rex (double-kick metal), …

The two are independent — any drummer plays any style. Each style suggests the
drummers that suit it: a **★** leads their names in the drummer menu.

## 3. Set the power — the DAW is the clock

- **Power** (0–100%) scales intensity and the drummer's playing decisions
  (cross-stick at low power, ride/crash at high power). Automate it in the DAW.
- DrumPersona **follows the DAW**: its transport, tempo and time signature.
  There is no internal clock: to play a bar in 7/8, put a 7/8 time signature
  in the DAW at that bar.

## 4. Build a song by parts

In the *Parts* section, add **parts** (Intro, Verse, Chorus, Bridge, Outro…) with
**+ Add part**, or build a whole song at once with **Song wizard…**: pick a
shape such as *Pop song*, then **Create the song**. Each row holds the part's
**Bars**, **Repeats**, **Link** and **Lock**; click a row to show its settings in
the **Part panel** on the right (tabs *Part setup*, *Pocket*, *Habits*, *Fill*).
The parts play top to bottom; the song ends after the last one.

## 5. Shape it

- The **drummer editor** (**Drummer ▾ › Edit custom drummer…**) tweaks feel, ghosts,
  redirection and rudiments, and saves your own drummer — an update never
  overwrites it.
- The **Bar Lab** button, under the part rows, opens each bar of the song note
  by note as it plays, with a line that follows the playhead and the part that
  plays lit; double-click a cell to add or silence a note.
- The **padlock** on a row keeps a part exactly as it plays now, whatever you
  change elsewhere.
- **MIDI and reports › Export .mid…** hands the performance to any sequencer.

That's it — pick a style, pick a drummer, press play.

---

## Worked example A — a straight pop/rock song

Goal: an intro, a verse and a chorus that lifts.

1. **Route and select.** Load DrumPersona, route its MIDI to your sampler
   (section 1). Set **Style = Basic Rock**, **Drummer = Marge** (laid-back),
   **Kit = Rock Big**, **MIDI map = General MIDI (channel 10)**.
2. **Build the structure.** In the *Parts* section, make three parts:
   - `Intro` — 2 bars, 1 repeat
   - `Verse` — 4 bars, 2 repeats
   - `Chorus` — 4 bars, 1 repeat
3. **Lift the chorus with Power.** Draw a **Power** automation lane in your DAW:
   ~45% through the verse, ~80% on the chorus. The drummer opens the hat and
   reaches for crashes as power rises — no note editing needed.
4. **Shape the hand-off.** Click the `Verse` row; in its **Fill** tab, turn the
   transition fill on so it rolls into the chorus, and leave the repetition fill
   off so the verse body stays clean.
5. **Humanise.** In the `Verse` row's **Pocket** tab, set **Pocket ms = +8** so
   the verse sits a touch behind the beat; leave the chorus at 0 for urgency.
6. **Keep the verse you like.** Once the verse sounds right, click its
   **padlock**. Now try another drummer for the chorus (its **Part setup** tab):
   the verse does not move.
7. **Export.** *Export .mid…* writes the song to a `.mid` you can drop into any
   sequencer.

## Worked example B — a heavy piece with a 7/8 breakdown

Goal: a verse in 4/4 that drops into a 7/8 breakdown, with the double kick.

1. **Select.** **Style = Modern Metal**, **Drummer = Rex** (double kick),
   **Kit = Metal** (it has a second kick), **MIDI map = General MIDI**.
2. **Build the structure.**
   - `Verse` — 4 bars, 2 repeats. Its style stays the global Modern Metal (4/4).
   - `Breakdown` — 2 bars, 1 repeat. In its **Part setup** tab, set
     **Style = Odd 7/8**.
3. **Set the meter in the DAW.** Put a **7/8** time signature in the DAW where
   the breakdown starts, and back to **4/4** after it. Odd 7/8 composes in 7/8;
   a style that cannot would play a sober groove on the 2+2+3 grouping instead.
4. **Let it hit.** Raise **Power** towards 100% on the verse: Rex shares his kick
   runs between both feet, and only metal and odd-meter styles let him.
5. **A lighter breakdown (optional).** In the breakdown's **Part setup** tab,
   tick **Use the 2nd kick and snare**: it plays on the second kick (and on a
   second snare, if you add one to the kit).
6. **Drive it from a pad (optional).** Set the breakdown's **Trigger note** (Part
   setup); hitting that note on your controller jumps playback to the breakdown
   at the next bar boundary — useful for live arrangement.
7. **Export.** *Export .mid…* captures the whole arrangement — the 4/4 verse and
   the 7/8 breakdown, with their meters — in one `.mid`.
