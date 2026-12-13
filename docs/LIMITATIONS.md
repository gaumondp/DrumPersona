# Limitations

What DrumPersona does not do, or does in a narrower way than you might expect. These
are design choices or known edges of v1, not defects. A bug you can reproduce belongs in
an issue on the project's repository, not here.

## Table of contents

- [Meter and tempo](#meter-and-tempo)
- [Polyrhythms](#polyrhythms)
- [Locked parts](#locked-parts)
- [The drummer's choices](#the-drummers-choices)
- [Kits and pads](#kits-and-pads)
- [Editing and files](#editing-and-files)
- [Automation](#automation)

## Meter and tempo

- **The DAW sets the meter.** DrumPersona plays the time signature the host reports;
  there is no per-part time signature. *Phrase over the bar* runs a figure of another
  meter across the bars, but the bar itself keeps the host's meter.
- **One grid per song.** The global style sets the playback grid (straight sixteenths
  or triplets). A part can override the style only with another style on the same grid.
- **One tempo shapes the whole song.** The thinning at fast tempi uses the host's
  current tempo for every bar: in a song with a big tempo change, the bars at the other
  tempo are thinned (or not) as if played at the current one.
- **Drummer patterns are written on a 4/4 sixteenth grid.** On a triplet or odd-meter
  bar, a tom-pattern step past the bar line is dropped, not mapped.

## Polyrhythms

- **No five against four**, nor any ratio that needs a grid of fives: the shipped grids
  are sixteenths and triplets.
- **A style's ratio is written for its own meter.** In another host meter the style is
  re-laid on that meter's beats: its groove survives, the exact ratio may not.
- **Cross moves the time hand only.** The kick, the snare and the fills keep the meter.

See [`POLYRHYTHMS.md`](POLYRHYTHMS.md).

## Locked parts

- **A locked part keeps the Power it was locked at.** Its notes, velocities included,
  are frozen: automating Power no longer changes it. Unlock, set the Power, lock again.
- **A locked part plays its frozen notes in its own time signature only.** In another
  host meter it composes normally; lock it again there. A part whose bars change meter
  halfway is frozen bar by bar, each in its own meter.
- **A locked part's last fill does not land its crash** on the next part's downbeat:
  the frozen notes hold the fill, not the crash that follows it.

## The drummer's choices

- **The cymbal choice is the same for every drummer**: the crash most often, the second
  crash and the china rising with Power, the splash falling. There is no per-drummer
  cymbal preference; a mood can only take the cymbals away (Jerry's *No cymbals*).
- **A double kick needs a run of kicks.** The 2nd kick shares an existing run of
  consecutive sixteenth kicks; it never writes a new one. A style or drummer that rarely
  plays two kicks in a row uses it sparingly (Terry at full Power: 13 % of his kicks).
- **Chimes sound only where the style allows a triangle.** The Chimes fill dial adds a
  triangle, and only these styles list one: Fusion, Gospel Shout, Math Rock, Odd 7/8,
  Prog 5/4, Prog 9/8 and Soul Ballad. Terry and Elvin play some Chimes by default.

## Kits and pads

- **The 2nd snare is one sound.** Its rimshots and side sticks play as plain 2nd-snare
  strokes.
- **No layering on a pad.** A pad cannot fire two notes at once (a snare plus a clap).
  The tambourine accent covers the common case, on its own limb.
- **The kit is applied after the bar is composed.** A fill that wants six toms on a kit
  with three plays its strokes on the nearest three: fewer distinct toms, the same
  rhythm. A kit tom the style does not allow (a low floor tom in Basic Rock) stays unused.
- **A pad the kit does not play is silent when clicked**, including one you just
  removed: in the song, the drummer's stand-in plays instead.

## Editing and files

- **The Bar Lab sets notes on the grid's steps only** (no timing of their own, no
  flam or drag, no beat weights steering the drummer), its undo lasts for the
  session and its clipboard while its window is open.
- **Saving from the interface covers drummers** (drummer editor), **styles** (MIDI
  import) **and kits** (kit editor). Bridges and themes are edited by hand
  ([`DEVELOPER_GUIDE.md`](DEVELOPER_GUIDE.md), [`THEME.md`](THEME.md)).
- **An overwritten user file is not backed up.** Saving replaces it in one step (never
  half-written); only a deleted drummer or kit goes to `user/trash/`.
- **The analysis JSON uses English keys and values**: it is read by tools.

## Automation

- **No MIDI learn inside the plug-in: use the DAW's.** Power, Percussion, Timing, Simplify and Velocity min / max are
  host parameters, so the DAW can automate them and map them to a controller. The
  composition settings (style, drummer, the Pocket, Habits and Fill tabs) are not
  automatable: changing one recomposes the song.
