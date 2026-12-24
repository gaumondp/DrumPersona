# DrumPersona — User Manual

The complete guide to DrumPersona: what every control does and how the pieces
fit together. For first steps, read [`TUTORIAL.md`](TUTORIAL.md) first; for the
definition of any term or abbreviation (RF, TF, GM, CC…), see
[`GLOSSARY.md`](GLOSSARY.md). This manual assumes you have the plug-in loaded.

DrumPersona is a **rule-based drum performance engine**. You do not arrange
loops — you choose *what* genre plays (a **style**) and *how* a drummer plays it
(a **persona**), and the engine composes a non-repeating, human-feeling
performance. It **emits MIDI** (Musical Instrument Digital Interface) that you
route to your own drum sampler for sound; four kits also play an **internal FM
sound**, and a SoundFont you import plays its own samples (section 1,
[The internal sound](#the-internal-sound-fm)). To install or remove DrumPersona,
see the **Download** section of the [`README`](../README.md) and
[`FILES_AND_REMOVAL.md`](FILES_AND_REMOVAL.md).

> **No samples shipped.** DrumPersona ships **no audio samples**. For a realistic
> acoustic kit, import a SoundFont (`.sf2`) you have, or hear it through a
> third-party drum instrument you already own (Steven Slate Drums, Superior
> Drummer, or any General-MIDI drum kit): think of it as the drummer, not the
> drum kit. Its own sound is FM synthesis, as a Yamaha DX7 makes it.

## Table of contents

- [What DrumPersona ships](#what-drumpersona-ships)
- [1. Signal flow: from DrumPersona to sound](#1-signal-flow-from-drumpersona-to-sound)
  - [The internal sound (FM)](#the-internal-sound-fm)
  - [The outputs](#the-outputs)
- [2. The top bar: style, drummer, kit, bridge](#2-the-top-bar-style-drummer-kit-bridge)
- [3. Power, Timing and the host](#3-power-timing-and-the-host)
- [4. Percussion and running several instances](#4-percussion-and-running-several-instances)
- [5. What the drummer reaches for: kit, style and Power](#5-what-the-drummer-reaches-for-kit-style-and-power)
- [6. The song structure editor](#6-the-song-structure-editor)
- [7. Linked parts (shared groups)](#7-linked-parts-shared-groups)
- [8. Locking a part](#8-locking-a-part)
- [9. Per-part performance: meter, pocket, habits](#9-per-part-performance-meter-pocket-habits)
- [10. Time signatures](#10-time-signatures)
- [11. Intros and endings](#11-intros-and-endings)
- [12. Fills](#12-fills)
- [13. Memorisation: what re-composes](#13-memorisation-what-re-composes)
- [14. The drummer (persona) editor](#14-the-drummer-persona-editor)
- [15. The Bar Lab](#15-the-bar-lab)
- [16. The pad strip and the kit editor](#16-the-pad-strip-and-the-kit-editor)
- [17. The rhythm visualizer](#17-the-rhythm-visualizer)
- [18. Importing a groove from MIDI](#18-importing-a-groove-from-midi)
- [19. Exporting a `.mid`](#19-exporting-a-mid)
- [20. The analysis report (JSON)](#20-the-analysis-report-json)
- [21. User files, saving and themes](#21-user-files-saving-and-themes)
- [22. Hi-hat openness and the bridge](#22-hi-hat-openness-and-the-bridge)
- [23. Troubleshooting](#23-troubleshooting)
- [Documents](#documents)

## What DrumPersona ships

- **89 styles** across rock by era (50s-60s, 70s, 80s & new wave, 90s-today), metal, prog, blues, funk, jazz, soul, hip-hop, electronic,
  Brazilian, Afro-Cuban, Caribbean, metal, odd-meter prog and polyrhythms (their own guide: `docs/POLYRHYTHMS.md`).
- **41 personas**: 34 drummers — from a dead-steady machine (Grid) to a wild one
  (Wilde), plus playing-school personas — and 7 percussionists, with 11
  percussion styles (section 4).
- **Rule-based composition**, never a loop library: grooves are generated with
  a human 1/f micro-timing feel and a limb-playability resolver (no part a real
  drummer could not play).
- **Bar Lab**: each bar of the song note by note as it plays, with a playhead
  line, and your own notes kept over every recompose (section 15).
- **Any style in any meter** — simple, compound and asymmetric (5/4, 7/8, 9/8,
  15/16…), x/2 and x/4 up to 16 beats, x/8 and x/16 up to 32; every style
  re-laid on the bar's groups, following the host's meter changes bar by bar.
- **9 MIDI kits** (Basic, Standard, Rock Big, Prog Rock, Metal, Jazz Minimal, Percussion, Full GM, Compact), all strict
  General MIDI, **2 FM sound kits** (eKit-Persona-1 and eKit-Persona-2) and two of their variants (eKit-Persona-1
  Skins: every cymbal on the skins; eKit-Persona-2 Deep: the toms tuned down) with the import of DX7 sound banks (`.syx`)
  and of SoundFont drum kits (`.sf2`), and **bridges** that remap to external samplers (General MIDI
  channel 10 plus seven product presets shipped: Superior Drummer 3, Steven
  Slate Drums 5.5, Addictive Drums 2, BFD, MT-Power DrumKit 2, Decent Sampler
  and DrumGizmo).
- **MIDI out + `.mid` export**, note-off and choke-group correct.
- **16 stereo outputs** for the internal sound, each with its compressor, reverb,
  volume and MIDI channel, and **7 output layouts** that spread a kit over them.
- **Editable drummer personas** (drummer editor, or measured from your MIDI).
- **A kit library**: free sampled kits to install, on a click (section 1, *The
  Kit Library*).
- **An English, French and Spanish interface.**
- **Stable, safe data**: your edits live separately from shipped content and are
  never overwritten by an update; writes are atomic; a deleted file goes to a
  trash folder.

## 1. Signal flow: from DrumPersona to sound

DrumPersona produces MIDI; a **sampler** produces sound. The chain is:

```
DrumPersona  →  (MIDI)  →  Bridge remap  →  your drum sampler  →  audio
```

1. The **engine** composes each bar from the chosen style + persona.
2. The **kit** gives each drum piece its internal General-MIDI note.
3. The **bridge** remaps those notes to what your sampler expects, sets the
   channel, and applies choke groups and hi-hat CC (Control Change) messages.
4. Your DAW (Digital Audio Workstation — your host, e.g. Reaper or Logic) routes
   DrumPersona's MIDI output into the sampler track.

In Reaper: put DrumPersona on one track, set your sampler track's input to
"MIDI → DrumPersona track", and arm/monitor it. Any General-MIDI drum
instrument works; the **General MIDI (channel 10)** bridge is the safe default.

### The internal sound (FM)

The kits **eKit-Persona-1** (FM electronic: a deep kick, a cracking noise snare,
metallic hats) and **eKit-Persona-2** (FM tuned percussion: a short kick,
singing toms, darker metal) play their own sound as well as their MIDI. The
engine is a six-operator FM synthesizer compatible with the Yamaha DX7, on the
same core as the free Dexed synthesizer, so a DX7 sound plays here as it does
there. Every other kit is MIDI only.

**The mixer** (the *Mixer* view of the pads) gives each pad a card:

- **Int** and **MIDI**: whether the pad plays the internal sound, emits MIDI, or both.
- **Level**, **Pan**, **Rev** (how much goes to the reverb of its output; at 0,
  the default, the pad is dry whatever that reverb is set to), **Out** (the
  output it plays on) and **Room** (how much goes to the layout's shared room,
  when there is one), then **Tune**, **Decay** and **Tone** over the sound (50
  is the sound as it is). Double-click a slider for its default. Cymbals start
  at −7.5 dB and hi-hats at −3 dB, so the drums sit on top of them; every other
  pad starts at 0 dB.
- **Solo** and **Mute**, to listen; the MIDI is never changed.
- A card is **greyed** when the song never strikes its pad (the style, drummer
  and kit in effect, over the whole song structure); its controls still work.
- **Sound ▾** opens a menu:
  - *Edit sound…* opens the sound window: every DX7 parameter of the pad's sound.
    A shipped sound is never changed: your first change makes your own copy.
  - *Change sound* plays another sound, picked by kind (every snare together).
  - *Reset pad settings* puts the card back as it starts; *Reset pad settings
    and sound* also gives the pad the kit's own sound again. Nothing undoes
    them; your sounds stay in your list.
  - **Reset all…**, at the top of the Mixer, does the same for every pad of the
    kit at once: *Reset all pad settings…* or *Reset all pad settings and
    sounds…*, after asking.

**The main output** is the strip at the top of the Mixer. Its effects are those
of every output that no output layout gives settings of its own (see *The
outputs* below), output 1 included:

- **No effect** leaves the effects to your host: no compressor and no reverb on
  the internal sound. The volume and the velocities stay.
- **Compressor** evens out the loud hits of the internal sound (0 for none);
  **Reverb** (Plate, Room, Hall, Gated), its **Size** (how long it rings; for
  Gated, how long its gate stays open after a hit, 80 ms to 0.5 s) and its
  **Reverb level** (each pad's *Rev* says how much of it the pad sends);
  **Volume**, the level of the internal sound (double-click for 0 dB).
- **Velocity min** and **Velocity max** (0–100%, defaults 0 and 100) bound how
  hard the kit is played, given as the Power that would play it: below Min the
  hits are as hard as at Min, above Max as soft as at Max. The drummer still
  chooses its notes with the real Power (its Part power and ramp included), so
  only the force of the hits changes. They act on the internal sound and on the
  MIDI sent, on every part but a locked one, which keeps its notes as they were
  locked. Both are host-automatable; if they cross, Max wins.

  A typical use, with the internal sound: a quiet song at Power 25% plays the
  sparse, cross-stick groove you want, but its soft hits pick the thin, dull
  layers of a SoundFont (or the darker side of an FM sound) and get lost in the
  mix. **Velocity min** at 55% keeps that sparse groove and plays it with full,
  clear hits. The pad *Level* cannot do this: it changes how loud a sound is,
  not which layer or brightness the velocity picks. With an external sampler
  you can also do it there, with its velocity curve.

### The outputs

The internal sound plays on **16 stereo outputs**. Out of the box everything
is summed on output 1, the one every host plays, so nothing needs routing. To
mix the kit in the host (a track for the kick, one for the snare…), spread the
pads over the outputs.

**The Outputs window.** In the Mixer view, **Outputs…** (at the top of the
Mixer, beside *Reset all…*) opens it.

- **Per layer** (Drums, and Percussion when a percussionist plays):
  - **Layout**: where the layer's pads play and each output's effects (see
    *Output layouts* below). *All on output 1* is the default. A ★ marks the
    layouts made for the layer's kit: it is a suggestion, nothing changes until
    you pick one.
  - **First output**: where the layout's output 1 lands, 1 to 16 (drums 1,
    percussion 9, so the two layers do not share outputs).
  - **Save layout**, **Save layout as…**, **Revert**, **Delete**, as for kits.
    *(modified)* shows when you changed the layout: the project keeps the
    changes either way; *Save layout as…* makes them a layout of your own for
    other projects. A shipped layout is never overwritten.
  - **Shared room**: a reverb all the layer's outputs can send to, its sound
    returning on one output (a "room" track in the host). Turn it on, pick its
    type (Plate, Room, Hall, Gated), the output it returns on, its **Size** (how long
    it rings) and its **Level**.
- **Mix all to output 1** (on by default, kept with the project): every output
  is summed on output 1. Turn it off to have each output on its own plug-in
  output.
- **One row per output in use**: its number, its name (double-click to rename),
  its pads as chips, its volume with a meter under it, its effects in short
  (Comp, Reverb, Room, MIDI), and **M** (mute) and **S** (solo), to listen
  (not saved).
  - **Move a pad**: drag its chip to another row, or right-click it → *Move to
    output*. A mixer card's **Out** does the same.
  - **A new output**: drop a chip on the dotted line of the free outputs (the
    pad gets the first free one), or click that line → *Add output N* for an
    empty one. Right-click a row with no pad → *Remove this output*.
  - **Its effects**: click the row's number. It unfolds **Compressor**,
    **Reverb type**, **Reverb size**, **Reverb level**, **Pads' send**,
    **Shared room** and **MIDI channel**.

**Adding reverb to a pad or an output.** A reverb is heard only through what
the pads send to it, and a pad sends nothing at first. Two settings are needed:

1. The output's reverb: unfold its row, set **Reverb type**, **Reverb size**
   and a **Reverb level** above 0 (for output 1 with no layout, the main
   output strip's *Reverb* and *Reverb level*).
2. What the pads send: **Pads' send** in the same panel sets the *Rev* of every
   pad on that output at once; a pad's own **Rev** on its mixer card sets one.

For the shared room: turn it on under the layer's layout, then give the pads a
**Room** send on their cards; each output's **Shared room** (in its unfolded
row, 100 by default) scales what its pads send to it. *No effect* in the main
output strip silences every reverb and compressor, the outputs' included.

**Routing the outputs in the host** (Reaper as the example):

1. In the Outputs window, turn **Mix all to output 1** off.
2. On DrumPersona's track, open the routing (the *Route* button) and raise the
   track's channel count to cover the outputs you use: two channels per output
   (output 2 is channels 3/4, output 3 is 5/6…; 32 for all 16).
3. Create a track per output and send it DrumPersona's channel pair (in the
   new track's *Route*, a receive from DrumPersona's track, its channels 3/4
   for output 2). A channel pair nothing receives is not heard: Reaper turns
   every output of the plug-in on, so a pad moved to an unrouted output is
   silent until you route it.

An output the host has not turned on plays on output 1, so nothing is lost
while you route. A layer's **Mute**, **Solo** and volume act on all its outputs.

**A MIDI channel per output.** **MIDI channel** in an unfolded row sends the
MIDI of that output's pads on that channel (*The layer's*, the default, keeps
the layer's own). A sampler that takes its kick on channel 1 and its snare on
channel 2, say, gets them both from one instance. The `.mid` export follows the
same channels.

**When both layers play on one output** (the percussion's first output set
low, say), the output has one set of effects: those of the layout that names
it, the drums' if both do.

**Output layouts.** A layout is a small file: the outputs it names with their
effects and MIDI channel, which family of pads (kick, snare, toms, hi-hat,
cymbals, hand drums, percussion, other) or which single pad plays on which
output, and an optional shared room. Seven ship with DrumPersona, one made for
every kit of the catalogue (*Acoustic kit, studio*, *Jazz kit, room*, *General
MIDI kit*, and for the percussion *Hands and percussion* and *Tabla, dayan and
bayan*), and two for any kit: *Kick, snare, kit* and *Each family apart*. The
picker shows only the layouts made for the layer (drums or percussion) and
those made for either. Yours, saved with *Save layout as…*, go to
`user/layouts/` (format: `docs/ASSET_XML_FORMATS.md`). A project that names a
layout this computer lacks plays every pad on output 1 and keeps the layout's
name until you pick another.

**Importing DX7 sounds.** In the sound window, **Import .syx…** reads a DX7
system-exclusive file: a 32-voice bank (a "cartridge", 4 KB) or a single voice.
Each voice joins your sounds under its DX7 name, sorted by the kind its name
suggests (a "BD" a kick, a "HH" a hi-hat, anything else Percussion); no pad
changes until you pick one (*Change sound*, or the sound list of the window). A
value a damaged file sets out of its DX7 range is held in range. A DX7 voice is
made for a keyboard: a hit plays it at the **Note** of the *Voice* box (60 at
first), which you can move.

**Where to find DX7 banks.** DrumPersona ships none of them: each bank keeps
the licence its author gave it, so check it before you share or sell anything
made with it. Places that collect them:

- [Dexed](https://github.com/asb2m10/dexed): its built-in cartridges (the SynprezFM compilation).
- [DX7 patches by WouterVanNifterick](https://github.com/WouterVanNifterick/DX7/tree/master/Patches): a large collection, with a percussion folder.
- [The MiniDexed sysex library](https://github.com/probonopd/MiniDexed/discussions/456): about 2,300 banks, named by pack.
- [Musical Artifacts](https://musical-artifacts.com/artifacts?formats=syx): `.syx` files, each with its stated licence.
- [Yamaha Black Boxes](https://yamahablackboxes.com/collection/yamaha-dx7-synthesizer/patches/): the original Yamaha cartridges and more.
- [Coffeeshopped DX7 drum sounds](https://coffeeshopped.com/2020/03/yamaha-dx7-patches-drum-sounds): a free bank of drum voices.

**The kit picker** files the kits by what they are, whatever their file's
format: *Drum samples* and *Percussion samples* (the sampled kits you installed
or imported, SoundFont or SFZ, one sub-menu per file), *FM* (the internal
sound's kits), *My kits* (the kits you made by editing one), and *MIDI only*.
After a line come the two ways to get more kits: **Install ready-to-go kits
from GitHub…** and **Import .sf2 or .sfz from your disk…**. A group with no kit
is not shown.

**SoundFont kits (.sf2).** A SoundFont 2 file holds sampled drum kits, as many
free sampled kits are published. With **Edit kit** on, **Import .sf2 / .sfz…** (or
**Import .sf2 or .sfz from your disk…** at the end of the kit picker) copies
the file into your library (a project keeps playing if the original moves) and
makes a kit of your own for each drum kit in it (from its first drum bank of 128,
127 and 120, so a kit the file copies in two banks comes once; a file with none
there gives one kit per preset). Each kit has a pad for each General MIDI note
that has a sample in the file, and only those: where the file has no sample (no
china, say), the drummer's automatic stand-in plays instead (a crash for the
missing china). The first kit is loaded at once; the others are
in the kit picker under *Drum samples* (*Percussion samples* for a
kit of percussion only), in a sub-menu named after the file, so two files that
both have a *Standard* kit stay apart. The
sound is the file's own: DrumPersona plays each hit as a sampler plays its MIDI
(TinySoundFont reads the file). Loading such a kit the first time takes a moment:
each hit is prepared then, not while you play. On the mixer card, *Decay* only
shortens a sample, it never lengthens one.

**SFZ kits (.sfz).** An SFZ kit is a text file (`.sfz`) beside its samples
(WAV, FLAC, AIFF or Ogg Vorbis): most free sampled kits of good quality are
published this way, with several recordings of each hit. The same import takes
it: pick the `.sfz`, and DrumPersona copies it with the files it uses, in their
folders (a kit may reach up to two folders above its `.sfz`, as a `Programs`
folder beside a `Samples` one), and makes one kit of your own, under *Drum
samples* in the kit picker (*Percussion samples* for a kit of percussion
only), beside the SoundFont kits: the picker files a kit by what it holds, not
by its file's format. It plays what the file says:

- **velocity layers**: a soft hit plays the soft recording, not the loud one
  turned down, and its level follows the file's velocity curve (`amp_veltrack`);
- **round robins**: two hits in a row play two recordings, in turn
  (`seq_length`, `seq_position`) or at random (`lorand`, `hirand`), so a fast
  roll does not sound like a machine gun;
- **choke groups**: the file's `group` and `off_by` become the kit's choke
  groups (see *Choke groups*), with the fade it asks (`off_mode`, `off_time`);
- the level (`volume`, `amplitude`), the start and end of each sample
  (`offset`, `end`), its pitch (`pitch_keycenter`, `tune`, `transpose`) and a
  controller a region waits for (`locc`, `hicc`, such as a hi-hat pedal).

What the file asks that DrumPersona does not play (a filter, an effect, a
microphone mixer) is never guessed at: the message after the import counts it,
and its tooltip lists it. A sample the file names but that is not there is
listed too, and its pad is left out. Stereo samples are played in mono, as every
pad is; pan a pad on its mixer card.

DrumPersona ships no SoundFont and no SFZ kit. Each keeps its author's licence,
so check it before you share or sell anything made with it.

**The Kit Library.** **Kit Library…** (in the kit toolbar, with **Edit kit**
on) or **Install ready-to-go kits from GitHub…** (near the end of the kit picker, before
**Import .sf2 or .sfz from your disk…**) opens the list of the free kits of the
DrumPersona catalogue, by name and size, in three parts: *Available drum kits*,
*Available percussion*, and *Installed* (a kit whose file changed since you installed it
shows *New version* and can be installed again). Check the kits you want, then
**Install selected**: DrumPersona shows each licence once, with its author and
the author's page, and installs nothing until you accept. Each file is downloaded, checked against the
size and SHA-256 the catalogue gives (an SFZ kit comes as a `.zip` of its `.sfz`
and its samples, unpacked only when every file in it stays inside its folder),
then imported as **Import .sf2 / .sfz…** does,
with the catalogue's key map when a kit does not use the General MIDI keys, and
only the presets the catalogue names when a file has many variants (MuseScore
General: its eight main kits, not Standard 1 to 7 and the rest). When kits
were installed, the progress bar stays full and green until the next job. The
kit keeps where it came from (catalogue id, author, licence, source page).
Installing a new version makes new kits and leaves the old ones, so a project
that uses them keeps playing. A kit whose file is the same but whose map the
catalogue changed (new pads, a stroke with brushes) shows *Map updated*:
installing it downloads nothing, adds the new pads to the kit you have, under
the same kit, and leaves the pads you changed, muted or took out as they are.
To **uninstall**, check kits under *Installed*:
the button becomes **Uninstall selected**, and after you confirm, the kits made
from them, their sounds and their SoundFont files go to the trash of your user
folder (a project that used one plays the default kit). Install and uninstall
one after the other: with kits of both kinds checked, the button says so and
does nothing. When something fails, the window says what
happened and what to do in a sentence; **Report a problem** opens a new issue
on GitHub filled in with the kit's name and id, the kind of failure, what GitHub
answered, the DrumPersona version and the system (never a path, a user name or
an address). **Close** closes the window and stops a download in progress.

*When DrumPersona uses the network.* Never at start-up, when a project loads,
when the window opens, or in the background: the window opens on the catalogue
built into the plug-in, plus the last one read online, kept on disk. Only two
buttons reach the network, and only these addresses, always over HTTPS:

- **Check for new kits** reads
  `https://raw.githubusercontent.com/gaumondp/drumpersona-kits/kits/drumpersona-kits-index.xml`.
- **Install selected** downloads each checked kit from
  `https://github.com/gaumondp/drumpersona-kits/releases/download/…`, which
  GitHub redirects to `release-assets.githubusercontent.com` (or
  `objects.githubusercontent.com`). A redirect anywhere else is refused.

If your DAW does not let plug-ins reach the Internet, download the kit from the
[catalogue page](https://github.com/gaumondp/drumpersona-kits), then use
**Import .sf2 / .sfz…**.

Other places that publish drum kits with their licence stated:

- [drumpersona-kits](https://github.com/gaumondp/drumpersona-kits/releases): the catalogue's files, kept unchanged (and in a General MIDI version where the licence allows it), each with its licence and key map.
- [AVL Drumkits](https://www.bandshed.net/avldrumkits/): acoustic kits, CC-BY-SA 3.0.
- [GeneralUser GS](https://schristiancollins.com/generaluser.php): a General MIDI SoundFont with drum kits in bank 128.
- [Musical Artifacts](https://musical-artifacts.com/artifacts?formats=sf2&tags=drums): `.sf2` drum files, each with its stated licence.

## 2. The top bar: style, drummer, kit, bridge

The window has three sections, each on a card of its own colour (the theme
sets them, see `docs/THEME.md`): **Global controls**, **Parts** and **Pads**.
Click a section's title bar or its arrow to fold it to its title, and again to
open it; the sections below move up. The project keeps which ones are folded
(and the host asks to save it, as it does for any change); a new instance opens
with all three open.

A folded section keeps a summary in the middle of its title bar, so you can
still see where you are:

- **Global controls** — the style, the drummer and the kit, by name.
- **Parts** — one letter per part: the first letter of its name (Intro I,
  Verse V, Chorus C, Drum Solo S; two letters where two parts would share one,
  such as Bridge B and Breakdown Br), in the order of the arrangement. Under
  each letter, a dot per repeat. While the song plays, the letter of the part
  that plays and the dot of the repeat it is on light up in the theme's accent
  colour (with a glow); the repeats already played are a little
  brighter than those to come. Dots wrap in rows of eight, three rows in view at
  most: with more repeats the rows scroll with the playback, keeping the lit dot
  in view, and a small **+9** says how many are out of sight below. The bar is as
  tall as its fullest part needs.
- **Pads** — only the **Rhythm visualizer** button.

Four choices drive the whole performance:

- **Style** — the genre groove (Basic Rock, Blues Shuffle, Bossa Nova, Odd 7/8…).
  It sets the base rhythm, the time signature, and the fill rules.
- **Drummer** — the persona: how a player inflects the style (ghosts, cross-stick,
  fills, pocket). Any drummer plays any style. A **★** before a drummer's name marks a
  drummer the current style suggests, and the style's tooltip lists them; nothing is
  picked for you. In the style, drummer and kit menus, the
  folder holding the current choice is titled in **bold**. The kit menu opens on
  **Suggested kits**: up to three kits that suit the drummer you picked, among the
  kits you installed and those of the Kit Library. A percussionist is suited by
  the kits that play most of what it plays, first one whose pads carry the
  instrument it is written for (Nour's darbuka, Spanol's cajón); a drum-set
  drummer by the kits made for the families of the styles that suggest it (a
  jazz drummer, a bop kit). A kit marked *not installed* opens the Kit Library
  with that kit checked: **Install selected**, and it is yours. When no kit you
  have suits the drummer, the kit its author picked comes last. A **★** marks
  the best of the kits you have; it follows the drummer you pick. The drummer
  menu names that kit after each drummer (*Dada — Motorik anchor · ★ Compact*),
  and the drummer's tooltip lists the kits that suit it. The **Drummer ▾** menu beside it holds
  *Rename…* (a name of your own, on this computer only) and the custom
  drummers: *New custom drummer…*, *Edit custom drummer…* and *New drummer
  from MIDI…* (section 14). The three creators wait while the host plays.
- **Mood** (under the drummer) — the drummer's way of playing the whole song:
  *Normal* (the drummer as it is), or one of its **moods**, its other ways of
  playing. Each shipped drummer and percussionist (but Grid and Soundless) has one
  to three, named for what they change: *Ride time* (the hand on the ride from
  the first bar), *Floor tom groove*, *Ghost notes*, *Big fills*, *Cross-stick*,
  Spanol's *Palmas only*… A drummer without
  one shows *Normal*, greyed. On top of the song's mood, a drummer may also have
  its own way of playing a kind of part (its chorus, its bridge): that **section
  mood** plays by itself in every part of that kind. A part may choose its own
  mood, or drop its section mood (Part setup tab, section 6). The Accents dial
  (section 3) is the other way to make the drummer play more or less.
- **Kit** — which physical drums the pieces map to (Standard, Rock Big, Prog
  Rock, Metal, Jazz Minimal, a bare-bones Basic kit, a Latin/hand **Percussion** kit, and a
  minimal **Compact** kit — one rack tom, and the cowbell played as a hand clap), all strict
  General MIDI. A kit is labelled by what it holds: a **drums-only** kit shows a
  `· drums` badge, a **percussion-only** kit a `· perc` badge, and a kit with
  both (the common case) shows no badge. The drum kits are drums-only; the
  Percussion kit is percussion-only — so a drum groove through the Percussion kit
  drops the kick/snare/hats it has no pieces for, which is how one instance plays
  only percussion (see section 4).
- **MIDI and reports** — the button names the **MIDI map** in use (the bridge
  to your sampler) and opens a menu: *MIDI map* (pick another, also while the
  host plays), *Import from MIDI…* (section 18), *Export .mid…* (section 19)
  and *Export analysis (JSON)…* (the report to attach to a support ticket,
  section 20). General MIDI (channel 10) is the
  default map; shipped product presets cover Superior Drummer 3, Steven Slate Drums
  5.5, Addictive Drums 2, BFD, MT-Power DrumKit 2, Decent Sampler and DrumGizmo.
  Most target a product's GM preset, so they are thin maps — if your sampler uses
  a non-GM layout, copy the bridge to your user folder and edit its `note_map`.

The style, drummer, kit and MIDI map are the *global* selection. Any part of the song can override the
style and drummer individually (section 6).

## 3. Power, Timing and the host

- **Power** (0–100%) is the intensity dial. It is not just volume: it drives the
  drummer's *decisions* — cross-stick and reduced rhythms at low power, rimshots
  and ride/crash at high power — and makes fills ~20% louder than the groove.
  Power is a host-automatable parameter, so you can draw it as an automation lane
  (a chorus lift, a breakdown dip).
  Below 60% the drummer simplifies step by step (cross-stick, fewer ghosts and
  open hats, then snare to kick, finally hats only); from 60% up it plays its
  whole groove, and above that it **plays out**: more of its accents, ghosts and
  the style's optional hits, as far as its **energy** allows. A song-serving
  drummer mostly just gets louder; an explosive one fills its kit — but never
  with a voice its style or kit does not have.
- **How hard the kit is played** can be bounded apart from Power: *Velocity
  min* and *Velocity max*, in the Mixer's main output (section 1).
- **Timing** (−100 to +100%) shifts every hit off the beat by up to ±20 ms:
  negative rushes (on top of the beat), positive lays back. Host-automatable.
- **The mouse wheel scrolls, it never changes a value by accident.** Over any
  dial, fader or number (the mixer cards included) the wheel scrolls the panel.
  To set a value, drag it, use the arrow keys or type it in its box; or hold
  **Cmd** (Ctrl on Windows) while turning the wheel. Each control's tip says so.
- **Accents** (0–200%, default 100%) — how busy and ornamented the drummer
  plays (crashes, open hats, kick pushes, tom runs), independent of how loud:
  0% plays the bare groove, 200% doubles the drummer's accents. A part can set
  its own in its Habits tab. A composition setting saved with the project, not
  an automation target.
- **Simplify** (0–100%, default 0) — the more you simplify, the simpler the
  drummer plays. At the top only the essentials remain: the kick and crash on
  the downbeat, and the snare and the timekeeper (hi-hat or ride) on the beats
  the bar is felt in (quarters in 4/4, dotted quarters in 6/8, the groups of
  7/8). On the way up the ghosts, toms and ornaments go first (by 25%), then the
  open hats and the 16ths (by 50%), then the kicks and the timekeeper's eighths
  between the beats; a note still played at 80% is also played at 50%. A
  percussionist keeps its strokes on the beats. Fills get simpler with it: two
  beats at most from 25%, one beat and one tom from 50%, with half the strokes
  and the snare taking over from the toms, and none above 85% (the landing
  crash stays). The same goes for a fill's own *Simple* dial. The Intro's pickup and the song's ending step down
  too (section 11). **Simplify only takes notes away: it never plays a
  note softer.** How hard the drummer hits stays with Power; to play softly,
  lower Power. Simplify is **host-automatable** (a sparse verse, a full chorus),
  and the percussion has its own dial. A part can set its own value in its
  Habits tab: it then wins over the global dial and its automation (*Reset to
  drummer* follows the global dial again). A locked part ignores Simplify.
- **The tempo shapes the playing**, like a real drummer's hands. Up to about
  200 BPM nothing changes; faster, each limb keeps only what it can sustain: 16th
  hi-hats become 8ths, fast single kicks thin out, the beats always stay
  (doubles, rolls and flams rebound and stay). The feel never pushes two strokes
  of one hand or foot closer than it can play. Exports follow the tempo heard.
- **The host is the clock.** DrumPersona follows the DAW's transport, tempo and
  time signature; there is no internal clock in v1 (see section 9 for meters).
  **Tempo and meter changes** inside a song (a 7/8 bridge, a slower outro) are
  followed bar by bar: each bar starts where the host's bar starts and plays in
  that bar's meter. No plugin format sends the whole tempo/meter map, only the
  position of the moment, so DrumPersona **learns the map as the song plays**:
  - **CLAP** sends the bar number: exact from the first play.
  - **VST3** sends where the bar starts but not its number. Playing from the
    start is exact; *jumping* past a meter change before the song has once
    played through it may count the bars as if the whole song were in the
    current meter, so parts can land a few bars off until that first pass.
  - A host that sends no bar position at all (some hosts under some formats)
    is treated as one meter from bar 1.
  The map is the instance's memory of the song: an edited change is re-learned
  the next time it plays.
- **Percussion** (0–100%, default 50) sets how much hand/Latin percussion joins
  the drums — congas, bongos, claves, maracas, etc. 0 plays none of it; 100 plays
  all of it, while **staying realistic** (the playability resolver still limits a single
  player to four limbs — see section 4). Like Power, it is host-automatable, so
  you can swell the percussion into a chorus and pull it back in a verse.

## 4. Percussion and running several instances

DrumPersona ships a Latin/hand **Percussion** kit (congas, bongos, timbales,
maracas, cabasa, claves, guiro, agogô, wood block, cowbell, tambourine, hand
clap) — all standard General-MIDI notes, so every shipped bridge plays them with
no extra mapping. The **Percu** persona is tuned for that kit, and a few
world-leaning drummers (e.g. Jerry, Manu) add tasteful percussion colour you can
dial back with *Percussion*.

One player has four limbs. A drum-kit persona that is already playing a full
groove cannot *also* play a busy conga-plus-shaker part — the playability
resolver keeps it realistic, so *Percussion* on a drum instance
adds only what a drummer could actually reach.

A style may also write a small **percussion section** beside the drummer: the
Mambo's claves, congas and maracas are played by percussionists, not by the
drummer's hands, so none of them takes a stroke from the cowbell or the side
stick (or from each other).

### Drums and percussion in one instance

An instance has two players, two **layers**: the **drums** and the
**percussion**. Each has its own player, kit, mood, MIDI channel (the drums on
their MIDI map's, 10 in General MIDI; the percussion on 11, its *MIDI channel*
picker), Power, Density (the percussion's *Percussion* dial), Timing, Accents
and volume. Both share the parts, the drum style (the percussion's lanes follow
its kick, backbeat and hi-hat), the tempo and the triggers.

- **Global controls** has a column per layer. The percussion starts folded and
  empty: a strip with **+**, which opens it and its *Percussionist* picker. One
  column open takes the width; both open share it. The panel icon folds a
  column into a strip that keeps its **M** (Mute), **S** (Solo) and power
  link; folding is the view, never a mute. Folding both folds Global controls;
  its title bar then reads one line a layer. The *Soundless* drummer leaves the
  percussion alone.
- **Mute** silences a layer, its MIDI and its sound (a host parameter, kept
  with the project). **Solo** is for listening: while a layer is soloed, the
  other is silent. Mute wins over Solo.
- **The power link** (the chain): linked, as in a new project, the percussion
  follows the drums' Power and part powers, plus its own **offset** (the small
  slider under its Power); its Power dial shows the value it follows ("85
  linked") and the host's automation of *Percussion power* is ignored. Click
  the chain to unlink: each layer has its own Power, automation and part
  powers, starting from what it played linked.
- **The edited layer.** A click in a column (its M, S, link and fold aside), on
  **Drums | Perc** beside the part name or above the pads, or on a part's
  **Perc** dot makes that layer the edited one: the pads, the mixer, the kit
  editor, the rhythm visualizer and the part tabs (Pocket, Fill, Accents) show
  it; its column is framed in its colour. The Habits tab's other habits are the
  drummer's.
- **Per part**: in Part setup, *Plays in this part* (the Perc dot is full while
  it plays), the part's percussionist and its part power (unlinked only).
- **Outputs**: each layer has its own output layout and first output (drums 1,
  percussion 9); with *Mix all to output 1* (the default) both play on output 1.
  The Outputs window, the reverbs and the routing in the host: section 1, *The
  outputs*. *Export .mid* writes both layers, each on its channel; with a
  percussion, *drums only* and *percussion only* write one.

For more players (two drummers, a second percussionist) or a percussion that
follows a different structure, run **DrumPersona several times**, one track
each: every instance keeps its own style, players, kits, structure and
settings. To give the second one the same song, duplicate the drum track in the
host (lock its parts first if they must keep their notes), then turn the copy
into the other player.

**Percussionists: Percu, Bia, Nour and Spanol.** They are percussionists, not drummers, and the drummer menu lists them under *Percussionists*.
A percussionist brings its **manner** (its feel, moods and fills); the
**Percussion style** picker, under the *Style* picker when a percussionist is
the drummer, brings the **rhythm**: one list, each entry the style and its
family (*Tabla Thekas — North Indian*). The drum *Style* stays the one it plays
along with: the percussion lanes follow its kick, backbeat and hi-hat. The
styles that suit the percussionist carry a star; with none chosen, the first of
them plays, and the project keeps your choice. A part may play its own: its
*Percussion style* in the Part setup tab (its linked parts follow it; *- inherit
-* plays the song's). Two more percussionists are
manners only, for any percussion style: **Mira**, loose and ornate, and **Teo**,
tight and simple. **Ravik** plays the North Indian tabla (*Tabla Thekas*, best
on the Tabla kit): the keherwa in 4/4, the dadra in 6/8 and 3/4, the rupak in
7/8; its *Teental* mood (or a part's *Phrase over the bar* of 16/4) spreads the
teental's 16 matras over four bars of 4/4, now and then a bar at two, three or
four times its speed (dugun, tigun, chaugun: the tigun on a drum style in
triplets, the chaugun on one in sixteenths). He plays the South Indian talas
too, on the mridangam (*Talas (Carnatic)*, on the same hand drums): the adi tala
in 4/4, the rupaka in 3/4 and 6/8, the misra chapu in 7/8, the khanda chapu in
5/8, a mora as the fill. The tabla's fills are tihais, a phrase played
three times whose landing is the next sam. The percussion styles also include *Bembé Bell*, *Djembé
Ensemble*, *Euclidean Layers*, *Cajón Pop* and *Pop Conga and Shaker*. The four
cultural percussionists' shipped styles:
**Percu** plays Afro-Cuban percussion (*Afro-Cuban Son*): son or rumba clave, the conga tumbao,
maracas, the bongo martillo and its bell. **Bia** plays Brazilian percussion (*Samba and Bossa*):
pandeiro (tambourine), ganzá (shaker), agogô, the tamborim's telecoteco (wood
block), a bossa clave and the baião triangle. **Nour** plays (*Maqsum and Baladi*) the darbuka on hand
drum 1 (the doum in the middle of the head, the tek on the rim, the light ka):
one Middle-Eastern rhythm a bar in 4/4 (maqsum, baladi, saidi, malfuf), a
karsilama in 9/8 and a samai in 10/8, with a riq-like tambourine. **Spanol**
plays flamenco (*Flamenco Cajón and Palmas*): the cajón on hand drum 1 (its bass and its slap) and the palmas,
loud on the accents and muffled between them; the tangos or the rumba in 4/4,
the bulería in 12/8 (accents on 12, 3, 6, 8 and 10, counted from the bar line),
an accent at the head of each half in 6/8 and 3/4, in tight time; each phrase
ends on a cajón remate. All four play in **every** style, and
only percussion: they leave the kick, snare, hi-hat, toms and cymbals to the
drummer, fills and endings included. A percussionist keeps its signature lines
(Percu's clave, Bia's pandeiro and agogô, Nour's darbuka rhythm, Spanol's compás) and locks the
rest on the style's groove: its shaker or tambourine follows the style's hi-hat
or ride, a low drum its kick, a slap or tek its backbeat, a bongo or triangle
the off-beats, so it plays differently in a rock, a reggae or a funk song. A
percussion part the style writes itself wins over the player's own (the Mambo's
clave, congas, maracas and cowbell).
**Power** shapes it like a drummer: at low power only its core strokes play (the
clave, the conga slaps); towards full power the in-between strokes and busier
patterns come in. Each pattern has variants picked bar to bar, and a fill bar
ends on a percussion roll (congas into a timbale hit; tamborim and pandeiro into
an agogô call; a tek roll into two doums). Through a kit with none of its pieces (a drums-only kit) it has
nothing to play. *Percussion* still sets how much of it joins in.

**Percussion slots.** Besides the General MIDI pieces, every kit has room for
**four hand drums** (each with four sounds: bass, open, slap, mute) and **eight
percussions** (each with a main and an alternate sound). A slot is a role, not
an instrument: the kit says what plays it, and its pad shows that name (a
World Percussion kit from the Kit library puts its darbuka on hand drum 1, its
cajón on hand drum 2, its shakers on percussions 1 to 4). Their default notes
are above General MIDI (96 to 127). A sound the kit lacks plays the nearest one
of the same drum (slap, then open, then bass; mute, then slap, open, bass; open
or bass, the other), else the same on the drum numbered below; a percussion's
alternate sound falls to its main one. A kit with no hand drum at all plays
them on General MIDI: hand drum 1 on the congas, 2 on the bongo, 3 on the
timbale, 4 on the low conga. **Show percussion**, at the top of the pads,
adds the slots' pads after the drum pads (in the pads, the mixer and the pad
list); they play whether shown or not, and the project keeps the choice.

## 5. What the drummer reaches for: kit, style and Power

Adding a second kick or two more toms to a kit does not make every drummer
play them. Three things decide together, and all three must agree:

1. **The kit** says what *exists*. A piece the kit lacks is never played: the
   drummer's stroke lands on its nearest stand-in (a missing high tom on the
   next tom down, a missing 2nd kick on the kick), or is dropped when there is
   none (section 16).
2. **The style** says what its genre *tolerates*. Beyond its own groove and
   fill pieces, a style lists a **reach**: the extra pieces a player of that
   genre may use when the music lifts. Metal and prog reach for the 2nd kick and
   the china; basic rock never does, so **Basic Rock or Jazz at 100% never turn
   into metal**, whoever plays them and whatever the kit holds.
   Two gestures belong to every drummer instead, in every style: the **crash**
   that marks a section (the fill's start and end crash, the cymbal accent,
   the song's final hit) and the **hi-hat foot**. A reggae or a funk groove
   has no crash in its pattern, yet its drummer still crashes into the chorus.
   A style may refuse one of them when the genre never plays it: Bossa (brush)
   has no stick crash. The **ride bell** is part of the ride: a style that
   rides the ride lets its drummer ring the bell. And when the groove has no
   hi-hat at all (a ride-led blues), a drummer's hat opening rings the ride
   bell, and its power-hand foot keeps time on the hi-hat stand.
3. **The drummer, scaled by Power**, says *how much* they want it. Each drummer
   has accent doses (in its drummer file): how often they crash, open the hat, push a
   kick, run down the toms, **double-kick**, ring the **ride bell**, add a
   **tambourine** layer or let the hi-hat **chatter** (soft sixteenths slipped
   between its eighths). At 60% and below the doses play as written; above,
   an energetic drummer multiplies them (up to four times at 100%), a
   song-serving one barely does. The **Accents** dial scales all of them.

What each style tolerates beyond its grooves, by family:

| Styles | Extra toms | 2nd kick | Cymbals | Percussion |
|---|---|---|---|---|
| Modern Metal, Metal Blast Beat | all six | yes | ride, 2nd crash, china, splash | — |
| Prog 5/4, Prog 9/8, Odd 7/8, Math Rock | all six | yes | 2nd crash, splash, ride bell | triangle |
| Fusion | all six | — | 2nd crash, splash, ride bell | triangle |
| Hard Rock | high and low-mid | — | 2nd crash, china | — |
| Arena Rock | low-mid, low floor | — | ride, 2nd crash | tambourine |
| Basic Rock, Eighth Rock | low-mid | — | 2nd crash | — |
| Grunge | low-mid | — | ride, 2nd crash | — |
| Punk, Indie, Blues Rock | — | — | 2nd crash | — |
| Post-Punk, Surf Rock | some | — | — | — |
| Jazz Swing, Bebop, Jazz Waltz, Modern Funk | — | — | ride bell, splash | — |
| Brush Swing, Brush Ballad, Brush Waltz | — | — | ride (brushed) | — |
| Neo Soul | — | — | ride bell | — |
| Motown, Soul Ballad, Gospel Shout | — | — | (gospel: 2nd crash) | tambourine, triangle |

How the new habits play:

- **Double kick.** The drummer adds no note: a run of kicks on consecutive
  16ths is shared between two feet, every second stroke on the 2nd kick. Rex
  (metal) does it on most runs at 100% and on about three runs in four at 70%;
  Wilde, Terry, Kai, Dan, Proggy, Epic, Søren and Vinnie less. On a kit without a 2nd kick the
  same run plays on the one kick.
- **Toms.** Up to 60% a drummer with a tom pattern (Tom, Boris, Terry, Kai,
  Wilde and a few others) plays their own toms.
  Above, their fills widen to the rest of the toms the style tolerates, all of
  them at 100%, then land on the kit's toms: a prog song at 100% on a four-tom
  kit uses all four, on a six-tom kit all six.
- **Which cymbal.** An accent crash is picked among the cymbals the style
  tolerates: the crash most often, the second crash and the china more as the
  Power rises, the splash more at low Power. A style that tolerates only one
  crash keeps it.
- **Ride bell.** A drummer with a ride-bell dose (the jazz and fusion players)
  rings the bell on a beat now and then, two a bar at most.
- **Tambourine layer.** Dash, Sess and Marge add a tambourine on the off-beats
  their left hand leaves free, where the style tolerates it.

So when a piece stays silent, check the three in order: is it in the kit (and
not muted), does the style tolerate it, and does this drummer want it at this
Power?

## 6. The song structure editor

The table of the *Parts* section is your arrangement: an ordered list of **parts**,
played top to bottom, from the first part to the last. Each row is one part,
kept to its structure; the columns are named above the rows:

- **Part** — the kind (the list is below, in *The part kinds*). It drives the
  row tint and the drummer's per-section behaviour, and choosing one sets the
  kind's starting values.
- **Bars** and **Repeats** — the part's length is bars × repeats. Each is a
  `− value +` stepper.
- **Link** — tie this part to an earlier part of the same kind ("with 2") to
  form a shared **linked group** (full behaviour, including what unlinking
  does, in [section 7](#7-linked-parts-shared-groups)). The list offers only
  the earlier parts of the part's kind. Every member of a group shows the
  group's letter: the first one reads *A (lead)*, the others *A — with 2*.
  Same-kind parts link by default; **New part options ▾**, beside **+ Add
  part**, chooses how new parts link: *linked, same settings* (the default), *linked, same
  settings and notes*, or *independent*. The choice is kept with the project.
- **Lock** — the padlock keeps the part's notes as they are now
  ([section 8](#8-locking-a-part)).
- **Order** — move the part up or down.
- **⋮** (left of the part's number) — the part's menu:
  - **New take**: other notes, the same settings (a locked part keeps its
    notes; a part that plays its lead's notes follows the lead's takes);
  - **New take for all linked parts**: every part of its link group at once;
  - **Takes ▸**: the part's last ten takes, oldest first, each with the time
    it was made (hh:mm:ss today, the date before it on another day); the one
    playing is ticked, and any of them plays again. The takes are saved with
    the project, so you can compare tomorrow the takes you made today. Past
    ten, the oldest goes (never the one playing). Each part keeps its own:
    three takes of the Intro, then four of a Verse, and the second Intro is
    still one click away;
  - **Same notes as part N** (a linked part): play the lead's notes too, not
    only its settings;
  - **Unlink from part N**, and **Remove this part**.
- **Undo** — after you add, remove, move, retype or link a part, or pick a
  take, a note on the line under **+ Add part** (beside **Bar Lab** and **Song
  wizard…**) says when and what changed, with an **Undo** button that brings the
  song back as it was just before. The **▾**
  beside it lists the last five such edits, newest first: picking one goes
  back to the song as it was before it, taking it back with every edit after
  it. A setting you change in the meantime (a part power, Half time…) empties
  the list, so Undo never loses that setting. The list lasts while the
  plug-in is open: it is not saved with the project (the takes are).

### The part kinds

The kind of a part always matters, whichever it is:

- **The drummer plays each kind its own way.** Most drummers have a way of
  playing a Chorus (louder, busier), an Intro (softer, as a rule), a Bridge or a Drum
  Solo: their *section moods* (section 2). A part plays its kind's, on top of
  the song's mood. Of the 37 shipped drummers, 30 have one for the Chorus, 28
  for the Intro, 27 for the Bridge, 22 for the Pre-Chorus, 16 for the Drum
  Solo, 15 for the Outro, 2 for the Breakdown and 1 for the Verse: a Verse is
  most often the drummer as written, the base groove the other sections move
  from.
- **Parts of the same kind link** by default: the three Choruses share their
  settings (section 7).
- **The row takes the kind's colour**, and the folded Parts bar its letter.

On top of that, some kinds play differently, and some start with values of
their own when you choose them (yours to change afterwards in the Part setup
tab):

| Kind | What it is | How it plays | Starting values |
|---|---|---|---|
| **Intro** | The opening of the song. | A count-in, a groove or a ride intro, a gesture into the song ([section 11](#11-intros-and-endings)); only an Intro has these settings. | 4 bars |
| **Verse** | The verses: the drummer's base groove. | The drummer as written (or its Verse mood, for the one drummer that has one). | 4 bars |
| **Pre-Chorus**, **Chorus**, **Bridge**, **Outro** | The sections of a song. | With the drummer's mood for that section. | 4 bars |
| **Drum Solo** | A section that is all drums. | With the drummer's Drum Solo mood (denser, as a rule). | 4 bars |
| **Breakdown** | A stripped-down section. | Softer, with the drummer's Breakdown mood when it has one. | 4 bars, part power −15 % |
| **Interlude** | A contrasting passage between sections. | In half time, a little softer. | 4 bars, Half time, part power −10 % |
| **Transition** | A short passage whose fill leads into the next part. | Like a Verse, short. | 2 bars |
| **Stop-time** | The band hits each downbeat together. | The kick and a crash on the downbeat of each bar (the voices the style has), the rest of the bar silent; its last bar may still fill into the next part. | 1 bar |
| **Other** | Any part that is none of these. | The drummer as written. | 4 bars |

A value you changed yourself stays when you pick another kind: only the
values the old kind set, and you left as they were, take the new kind's.

Everything else about a part lives in the **Part panel**, on the right: four
tabs, *Part setup*, *Pocket*, *Habits* and *Fill*. They act on the **selected** part, the
one framed in the accent colour: part 1 when the editor opens, the row you
click, and the part playing while the host plays. Their header names it the
way its row does, with its colour: "3. Chorus".

- **Part setup** — this part's *Style* and *Drummer* (instead of the global
  ones), its *Mood* (*as the song*, *Normal*, or one of its drummer's) and
  *Section mood* (the drummer's own way of playing this kind of part, on top;
  section 2), *Use the 2nd kick and snare*, *Half time*, *Phrase over the bar*, *Part power* and *Power at the end* (section 9), the *Trigger note* (an
  incoming MIDI note that jumps playback to this part at the next bar
  boundary — play your arrangement live from a pad controller), the linked
  group's *Colour*, the Intro choices (on an Intro part only, section 11) and the per-part MIDI
  import and export. A song plays on one grid, the global style's: a part can
  take any style on that grid (a straight 16th style in a straight song). To
  swing one part of a straight song, use its **Shuffle** (Pocket tab) rather
  than a triplet style.
- **Pocket**, **Habits** — section 9. **Fill** — section 12.

**The song ends on a final hit**: on the downbeat after the last part, the
drummer plays a kick and a crash together, then stops. It is the last part's
drummer and style; when that part's fill is set never to crash (*End crash* at
0, section 12), the song ends on the kick alone. The `.mid` export and the
analysis JSON end on the same hit.

Everything in the table and the tabs is saved with the DAW project. Moving,
adding or removing a part never re-composes the others (section 13). Links
follow their parts: moving or removing a part keeps every group on the same
parts (the first member left in a group becomes its head).

### The Song wizard

**Song wizard…**, on the line under the part rows, beside **Bar Lab**, builds the
whole song at once in its own window. It is greyed while the host plays. Nothing changes in the
project until you click **Create the song**; Cancel (or Escape) leaves it as
it was.

1. **Start from** — a song shape: the one you used last, yours, then the
   examples (Pop song, Rock song, Ballad, Build-up, Jazz song, 12-bar blues,
   Progressive epic, Empty), each group with its starred shapes first. *Start
   from the current song* takes the song's parts as they are; *Clear the parts
   below* empties the list. ☆ stars the shape; ⋯ renames or deletes one of
   yours (the examples cannot be changed). *Save as a shape…* keeps the parts,
   the style and the drummer as a shape of your own.
2. **The song, to scale** — a strip with each part as wide as its bars, and
   where the song ends: its last bar and about how long it lasts, at the tempo
   and meter the host played last (before it ever played: 120 BPM, in the style's meter).
3. **Style of the song**, **Drummer of the song** — every part plays them. A
   shape may name its own (the Jazz song brings Jazz Swing and its drummer).
   A part's own style or drummer is set afterwards, on the main screen.
4. **The parts** — click a part to select it. Drag it to move it; the
   **←** and **→** keys move the selected part, **+** and **-** change its
   bars, **Delete** removes it. A right-click moves it earlier or later, or
   removes it. Each part's tooltip says its kind, its place, its bars and when
   it starts.
5. **Selected part** — the selected part's kind, bars and repeats: type a
   number (2 to 8 bars in one step) or use − and +. A new kind changes the
   bars only if you left them as the old kind set them. The row is greyed
   until you select a part.
6. **Add a part** — click a kind to add it at the end, drag it between two
   parts to put it there, or type its letter: **I**ntro, **V**erse,
   **P**re-Chorus, **C**horus, **B**ridge, **O**utro, **T**ransition, Drum
   **S**olo.
7. **Parts of the same kind** — how they link: one of three radio buttons
   (same settings, same notes, or independent;
   [section 7](#7-linked-parts-shared-groups)); hover one for what it
   does. Beside them, two more radios choose what Create the
   song does with the song's parts. Above those two, the note counts the parts of the song in the project as it is
   (and how many are locked): the wizard's parts are not in it before Create
   the song. **Replace them** replaces those parts; **Add at the end** keeps
   them and adds the new ones after. Each button says how many parts the song
   will have.

**Create the song** is one edit for **Undo**: one click brings back the parts,
the style and the drummer as they were.

## 7. Linked parts (shared groups)

**Link** ties a part to an earlier part of the same type to form a **linked
group**, and a linked group is treated as **one and the same part**: all of its
performance settings are **shared** — Style, Drummer, Half time, Phrase over the bar, Part power, Colour, Trigger,
RF/TF and the per-part Pocket/Habits/Fill. (Kind, Bars, Repeats, the Lock and *Use the
2nd kick and snare* stay per row — only the *performance* is shared. A locked
member keeps its notes while the rest of its group follows your edits.)

- **Editing is bidirectional.** Change the drummer, colour, fill — anything — on
  **any** member and the **whole group** changes, in both directions. Tuning the
  second Chorus changes the first (and every other linked Chorus). There is no
  "master" row to find; the linked Choruses move as one.
- **Unlinking keeps what you had.** When you remove a part's link it does **not**
  reset to defaults: DrumPersona first **copies the group's current settings
  onto that part**, then cuts the link. The part becomes **independent** with the
  exact performance it was playing, and from then on editing it affects **only
  that part** — the rest of the former group is untouched.
- **Same notes, or only the same settings.** A linked part normally plays its
  own notes with the group's settings, so the second Chorus varies like a real
  drummer would. A part linked *with the same notes* plays the first one's
  notes bar for bar (and loops them when it is longer): a copy.
- **Changing a part's kind** takes it out of its group. The parts that
  followed it, and are of another kind, leave too, keeping what they played.

## 8. Locking a part

Click a part's **padlock** to keep the notes it plays **now**: the part is
frozen as composed at the current Power, Accents and host meter, and nothing
re-composes it until you unlock it. Use it to protect a part you like while
you try other styles, drummers or settings on the rest of the song.

- A locked part **ignores** the global style and drummer, its own style and
  drummer override, *Half time*, *Part power*, the Accents, the **Power** (an automated Power no longer
  changes it), and its Pocket, Habits and Fill tabs. Those are greyed, and the
  tab header reads "(locked)". Its Bars, Repeats and Link are greyed too: the
  frozen notes have that length.
- What happens **after** composition still applies: the **kit** (a muted pad
  is still silent, a redirect still moves), *Use the 2nd kick and snare*, the
  **MIDI map**, **Timing** and Percussion.
- The lock is saved with the project, notes included.
- If the host plays the part in **another time signature** than the one it was
  locked in, the frozen bars do not fit: the part composes normally there.
  Lock it again in the new meter.
- Unlocking gives the part back to the drummer: it re-composes from its
  settings (the same notes as before the lock if nothing changed).

## 9. Per-part performance: meter, pocket, habits

Each part can feel different from its neighbours.

- **Meter follows the DAW.** The bar is the time signature the host reports at
  that point, and **every style plays in every meter DrumPersona supports**: a
  style written in 4/4 grooves in 9/8, a 7/8 one in 11/8 or 5/4 (section 10).
  There is no per-part meter in v1.
- **Pocket tab** — the part's feel, without editing the drummer: *Pocket ms*
  (−50 to +50 ms, ahead or behind the beat), *Timing vary* and *Power vary*
  (random human fluctuation, the same on every replay), and *Shuffle* (off, 8th,
  16th, or *the style's*, the default) to swing the off-beats. A swung style (a reggae,
  a house) carries its own swing, at the song's tempo; choose *off* to play it straight.
- **Pattern and style options** (Part setup tab, when the style has them) — a style can
  offer several **patterns**: the kick, snare and hat of one pattern play together (a
  reggae's *One drop*, *Rockers* or *Steppers*). By default each part draws one and keeps
  it through its bars, so two verses may differ; pick a pattern to fix it. A style may
  also offer **options**, off until you turn them up (0--100 %): the hi-hat's time on
  the floor tom or the ride, no hat on beats 1 and 3, open hats on the off-beats. Both
  are shared by a link group.
- **Habits tab** — the part's playing habits, again without a new drummer: snare
  ghosts, rolling tom pattern, hi-hat *Zone* (which part of the bar the hat
  plays), this part's *Accents*, flams, cross-stick and rimshot thresholds.
- **Part power** (Part setup tab, −50 to +50 %) — this part plays louder or
  softer than the Power dial: the offset is added to the dial (and to its
  automation) while the part plays, held within 0–100 %, and moves the
  drummer's choices with it — a chorus lifts without drawing automation. The
  song's final hit takes the last part's. Double-click the slider for 0. Its
  box shows the offset and, after the arrow, the power the part plays at with
  the dial where it is now: *+20 → 80 %* with Power at 60. *Power at the end*
  shows its own the same way.
- **Power at the end** (Part setup tab, under Part power) — a ramp: the part's
  power goes in a straight line from Part power on its first bar to this on
  its last, repeats included, so a pre-chorus can build over eight bars or a
  breakdown fade out without drawing automation. Like Part power it is more
  than volume: at each bar the drummer plays what the Power dial would give
  there, more notes as it rises, fewer as it falls. Until you move it, it
  shows Part power and follows it (no ramp); double-click it to come back to
  that. The song's final hit lands at the end of the ramp. Linked parts share
  it, each over its own bars.
- **Half time** (Part setup tab) — the kick and snare of the bar's first half
  spread over the whole bar, so the backbeat lands on 3 and the groove feels
  half as fast while the tempo stays: a bridge or a breakdown. The hands keep
  their pattern, and a fill still plays as usual. Linked parts share it, and a
  locked part keeps its notes.
- **Phrase over the bar** (Part setup tab) — the groove runs in another meter
  across the bars, one figure after the other from the part's first bar, the way
  a drummer lays a 2/4 figure over a looper's 5/4 bar: the figure comes back on
  the bar line only now and then (2/4 over 5/4: every 2 bars). The host's bar,
  the loop and the fill that ends the part stay where they are, and the `.mid`
  keeps the host's meter. *None*, or 2/4, 3/4, 4/4, 5/4, 3/8, 5/8, 7/8, 9/8,
  3/16, 5/16 or 7/16. The box under it picks the limbs that play the phrase:
  *All limbs*, *Feet only* (a 3/4 kick under 4/4 hands) or *Hands only*; the others
  keep the bar. The figure starts again on the bar after a fill. Linked parts share
  it, and a locked part keeps its notes. Polyrhythms have their own guide:
  `docs/POLYRHYTHMS.md`.
- **Use the 2nd kick and snare** (Part setup tab) — the part plays every kick
  on the **2nd kick** and every snare stroke (snare, rimshot, side stick,
  ghosts) on the **2nd snare**: a lighter kick and snare for a verse, a fat
  one for a chorus. Each drum only when the kit has it: on a kit without a
  2nd snare the snare strokes stay as they were. The double kick goes on the
  2nd kick with both feet. The 2nd snare is one sound, so its rimshots and
  side sticks sound like its plain strokes. The Full GM kit has both drums;
  add them to another kit with the kit editor (section 16).

Every timing offset is **played**: live, in the exported `.mid` and in the
analysis export alike. A flam is a soft grace note a fixed 25 ms before its
stroke; a ghost note is a soft copy (~45%) of the next snare stroke. These
settings are folded into the composed performance, so changing them re-composes
once and then holds.

## 10. Time signatures

These are the supported time signatures. Put any of them in the DAW, change it
from bar to bar if you like: every style, every drummer and every percussionist
play it. No drummer is limited to some of them (none refuses 5/4 or 7/8): what
changes with the meter is how the style is laid on the bar, below.

| Beat unit | Beats per bar | Examples |
|---|---|---|
| half note (x/2) | 1 to 16 | 2/2, 3/2 |
| quarter note (x/4) | 1 to 16 | 3/4, 4/4, 5/4, 7/4, 11/4 |
| eighth note (x/8) | 1 to 32 | 6/8, 7/8, 9/8, 12/8, 13/8, 21/8 |
| sixteenth note (x/16) | 1 to 32 | 7/16, 15/16, 17/16, 29/16 |

A signature outside the table (a 1/1, a 3/32, a 20/4) still never plays
silence: DrumPersona keeps a sober kick, snare and hi-hat on the beats until
the host comes back to a signature in the table.

### How a style travels to another meter

A style is written in one meter, its *home meter*: 4/4 for most, 3/4 for Jazz
Waltz, 6/8 for Soul Ballad, 7/8 for Odd 7/8 and Math Rock, 5/4 for Prog 5/4,
9/8 for Prog 9/8. In any other, DrumPersona does not squeeze the home bar in: it reads what each
voice does on each **place** of the home bar, then plays the same thing on the
same place of the new bar. A place is three things:

1. **Which group of the bar.** The bar is cut into groups (below). The first
   group is the bar's start; then the groups take turns as the **answer** (where
   the backbeat lands) and the **lift** (the half-bar push).
2. **Where in the group.** Its first pulse, its second, its third.
3. **Where inside the pulse.** On it, or on one of the sixteenths or triplets
   between pulses.

So a 4/4 rock beat in 9/8 (3+3+3) plays its kick on the first group and its
lift, its snare on the answer, and keeps its eighth hats; a 7/8 groove in 11/8
keeps its closing group of three. A style whose backbeat sits on beat 3 (a one
drop, a half-time feel) keeps it on the half bar in 6/8 or 2/4. A bar of only
two groups has no lift group: the lift's beat becomes the pickup on the last
pulse (6/8 rock's kick on six). Variations,
accents, the drummer's habits and the fills come along: the fill covers whole
groups, at least one quarter note's worth (one group in x/8, two in x/16).

### How DrumPersona groups the bar

- **x/2 and x/4** — every beat is a group, except an odd count of beats, which is
  felt as twos closing on a three: 5/4 = 2+3, 7/4 = 2+2+3.
- **x/8 and x/16** — the pulses are short, so they are grouped:
  - a count divisible by three is felt in threes: 6/8 = 3+3, 9/8 = 3+3+3,
    12/8 = 3+3+3+3, 15/16 = 3+3+3+3+3;
  - any other count in twos closing on a three: 5/8 = 2+3, 7/8 = 2+2+3,
    11/8 = 2+2+2+2+3, 17/16 = 2+2+2+2+2+2+2+3;
  - up to three pulses, a single group.
- **The style's own grouping wins** when it fits the bar: Prog 9/8 is written
  2+2+2+3, so a 9/8 bar keeps that feel with it instead of 3+3+3.

The rhythm visualizer rings the first corner of each group (section 17), so you
can see the grouping the drummer is playing.

## 11. Intros and endings

An **Intro** part opens the song the way a drummer does. Each drummer has its
own habit; the *Intro* section of the **Part setup** tab overrides it for one
part (*drummer's* = follow the drummer again).

- **Count-in** — the first Intro bar counts the band in: *Sticks* (clicked
  sticks), *Hi-hat* (closed hat) or *none* (the groove from the first bar). One
  stroke per pulse of the host meter: quarters in 4/4 or 5/4, one per beat
  group in x/8 and x/16 (6/8 = 3+3, 7/8 = 2+2+3, section 10). A count-in bar
  takes no fill. Every shipped drummer counts in on the sticks. A kit with no
  sticks pad clicks them on the rimshot, else on the snare.
- **Intro body** — the other Intro bars: the *Groove*, or *Ride* (ride time
  without the snare backbeat; a style without a ride keeps its hi-hat). Either
  way the Intro plays sober: at least 50% Simplify, so no ghost notes, toms,
  ornaments, open hats, 16ths or off-beat kicks; the kicks on the beats, the
  backbeat and the eighths remain.
- **Into the song** — the gesture on the last pulse of the Intro (that bar takes
  no fill), then a crash on the next part's first beat: *Roll* (a crescendo
  snare roll), *Snare hit*, *Flam*, *Down the toms* (one stroke a step, high to
  low), *Open hi-hat* (on the last eighth) or *none* (no gesture, no crash).
  The drummers do not all pick the same one. A simpler song gets a simpler
  gesture: from 25% Simplify a roll becomes a flam and the toms an open hi-hat,
  from 50% both become a snare hit, from 85% nothing. Sparse fills (a fill
  *Density* below 60%) step it down the same way.

### Endings

The song's last part ends it the way the drummer does (each has its own: a dry
stop, a big ending, a fade over two bars, a kick and crash…); the *Ending* and *Ending length* boxes of
the **Part setup** tab (shown on the last part only) override it. The ending
plays inside the song's last bars (*Ending length*, 1 to 4 bars), then the final
hit lands on the downbeat after them. Nothing follows it.

- *Kick* — the groove, a one-beat fill, then a kick.
- *Kick and crash* (the default) — the same, ending on a kick and a crash.
- *Dry stop* — the same, ending on a kick and the snare together, no cymbal.
- *Big ending* — a crash on the downbeat of each ending bar and a tom roll that
  grows over them (the last bar rolls from its second beat), then a last kick
  and crash.
- *Fade out* — the ending bars play softer and simpler, with no fill and no
  final hit.

*Ending length* shapes the big ending and the fade; the other endings always
play the groove and a one-beat fill. A percussionist ends on its own figure (a
tihai, for example) instead of the one-beat fill. Simplify steps the ending down: a big ending
becomes a kick and crash from 50% (or with a fill *Density* below 60%), and
everything but a fade becomes a single kick from 90%. The percussion ends the
way the drums do.

The sticks sound on **note 31** (GM2 / GS "Sticks"). A sampler without a sticks
sound there stays silent on the count-in: map note 31 to a sound it has in your
bridge (section 22), or pick the *Hi-hat* count-in. Through a kit, a kit with
no sticks pad plays the count-in on its rimshot (or snare) instead.

## 12. Fills

A **fill** breaks the groove, usually at a part boundary. DrumPersona places
fills automatically from the style's fill rules and the part structure:

- A **transition fill** lands on the last bar(s) of a part (into the next part).
- A **repetition fill** lands at a part's internal repeat boundary.
- Per part, **TF** and **RF** force or suppress each kind independently.

> **A crash dial does not create a fill.** *End crash* (and *Start crash*,
> *Kick cymbal*…) are shaped **inside a fill** — they decide whether an already
> placed fill ends (or starts) on a crash cymbal, as a probability (0 = never,
> 1 = always). They never add a fill where there is none. So **where a crash can
> sound is decided by RF/TF, not by the crash dials**: a crash only appears on a
> bar that actually gets a fill. If you hear no crash with *End crash* at 1.00,
> the bar simply has no fill there — turn **RF on** for that part to get a fill
> (and its end crash) at each internal repeat, not only at the part's last bar.
> Conversely, *End crash* at 0 removes the crash but **leaves the fill**; it is
> not the same as suppressing the fill (TF/RF = force off).
>
> By default **TF is on** (a fill into the next part) and **RF is off** (no fill
> at internal repeats). The drummer's default *End crash* also applies when a
> part inherits the fill — e.g. a part left on the global drummer can still end
> its transition fill on a crash even though you never set one on that part.

Fill character is shaped by **dials**: density, tom, snare and hat focus,
ghosts, S/T emphasis, shuffle, uniformity, snare-crash, tom range and direction,
length, the end cymbal, the open-hat lead-in and its opening, and **Stop**. These are **composition settings, not host-automatable
parameters** — you set them and the affected bars re-compose (memorisation,
section 13), the same way the style and drummer are not automation targets. Each
part can carry its **own** fill dials (its contextual Fill panel) or inherit the
global ones. The **Power mode** (Fill tab > Structure: +20%, Straight, Ramp down, Ramp
down hard, Ramp up, Accented) sets how the fill's loudness moves across its
length; each drummer has its own default.
A fill lasts its **Length** in beats, the groove playing the beats before it:
two beats unless the drummer says otherwise (the prog and fusion drummers fill
the whole bar, a percussionist plays its whole figure). Its end crash lands on
the next bar's downbeat, the first beat of the next part, on the **End cymbal**:
the style's crash (*Any crash*), or Crash 1, Crash 2, a China or a Splash when the
style lets the drummer play it (else the style's crash).

The two kinds of fill have their own length and shape. *Length beats* and *Fill
type* are a **transition** fill's, into the next part; *Repeat length* and
*Repeat type* a **repetition** fill's, inside the part. A repetition fill is a
*Groove* fill unless the drummer says otherwise: the hi-hat goes on under it, as
in most drummers' fills between two phrases. *Hat focus* leans the fill on the
hi-hat, as *Tom focus* and *Snare focus* lean it on theirs. *Open hat in* is the
chance the hi-hat opens into the fill; *Hat opening* how: at 0, its last stroke
before the fill opens; at 100, it opens over the whole beat before (half open,
then open).
A **Fill Stop** cuts the tail of the fill to silence before the downbeat for a
dramatic break. The fill's sticking is coloured by the persona's preferred
**rudiment**.

> **Why the fill dials are not automatable (by design).** The composition
> "engine" — style, drummer and the fill dials, global or per part — is a *set
> and re-compose* model, not a live automation target: changing a dial
> re-composes the affected bars once, it does not draw a curve the DAW plays
> back bar by bar. Only **Power**, **Percussion**, **Timing**, **Simplify** and
> **Velocity min / max** are host-automatable, because they modulate an
> already-composed performance (Simplify only takes notes away from it). This
> keeps the memorised groove stable.

## 13. Memorisation: what re-composes

DrumPersona does **not** re-roll the performance on every pass. Each bar is
composed from a seed that belongs to its part (the part's own identity and the
bar's place inside it), so a section replays identically each loop and every
replay of the song is the same — only changing a setting (style, drummer,
power, a per-part control…) re-composes the affected bars. Adding, removing,
moving or repeating *other* parts does not change a part's notes, and the
seeds are saved with the project. What a part's neighbours bring stays
musical: right after an Intro, a part's first bar still lands the Intro's
roll with a crash. This is what makes the groove stable while you work. To
keep a part as it is even when its settings change, lock it (section 8). To
hear other notes with the same settings, pick **New take** in the part's
**⋮** menu; **Takes ▸** brings any of its last ten back.

## 14. The drummer (persona) editor

Open the editor to inspect and build drummers:

- **Inspect** a drummer to see its personality — its elements (bias, redirection,
  power-hand, cross-stick, rimshot, reduction, ghosts, tom-groove, rudiment,
  feel, **linear** — the hat steps aside where the kick or snare strikes —
  and **cycle** — the groove repeats a cell of a few bars through the part)
  and its editable **Description** and preferred time signatures.
- **Build a new drummer**: copy a base, borrow another drummer's per-section
  habits, rename, and **Save as a user drummer**. It writes to your user folder
  and appears in the Drummer menu immediately (hot-swap). A software update never
  overwrites your saved drummer.

Editing is locked while the transport is playing.

A drummer's **feel** places each piece a little ahead of or behind the beat. Some
drummers reach further on the off-beats than on the beat itself: the backbeat
sits where they put it, and the eighths and syncopated sixteenths between lean
further back (Quest, Sess, Clyde) or further ahead (Stew). That is what makes a
laid-back groove breathe instead of the whole drum moving as one block.

When the music lifts, many drummers move the hi-hat hand to the ride or a crash
(the **lead hand**). Their left foot then keeps time on the hi-hat: quarters for
most rock and pop players, the backbeat (2 and 4) for the swing players (Buddy,
Elvin, Tony). The Fill tab's *HH foot* offers the same backbeat under a fill.
Every style keeps time on the hi-hat or the ride, never on a crash: the crash
ride of a metal or punk chorus is the drummer's lead hand (Rex moves to the
crash in a chorus, and keeps the hi-hat in a verse).

### Two ways to make a drummer play differently

There are two separate paths, and choosing the right one keeps your drummer list
short:

- **A custom drummer is permanent and reusable.** Build one in this editor, name
  it, and save it: it becomes an asset you can reuse across parts, songs and
  projects. Use this for a personality you want to keep — "my laid-back jazz
  cat", "the heavy rock guy".
- **A per-part tweak is just for this song.** When you only want one section to
  play a little differently (say, denser ghosts on one chorus), adjust it
  directly on that part instead — the change lives in the song, not in your
  drummer library. Use this for a local, one-off touch you do *not* want to turn
  into a whole new drummer.

Rule of thumb: if you would reuse it, make a drummer; if it is "just here, just
now", tweak the part. This avoids ending up with dozens of near-identical
drummers. Between the two, a drummer's **moods** (section 2) are its other ways
of playing, kept in the drummer itself: pick one for the song or for a part.

### Renaming a drummer

Any drummer can carry a name of your own: a shipped one (inspired or generic)
or one you made. Select it in the **Drummer** picker, then **Drummer ▾ › Rename…**.

- **A shipped drummer keeps its file.** Your name is stored in `names.xml` in
  your user data folder (section 21), next to the drummer's private id. Only
  what you see changes: every picker and the part override list
  show your name, and the drummer's tooltip recalls the shipped one ("shipped as
  Proggy"). How it plays does not change.
- **Projects follow the id, not the name.** A saved project keeps working after
  a rename, and on another computer it shows that computer's names. The song
  report and the analysis JSON keep the shipped name, so a report you share
  reads the same everywhere.
- **Back to the shipped name**: open **Rename…**, empty the field and confirm (or
  type the shipped name again).
- **A drummer you made** is your own file: **Rename…** writes the new name in it,
  so a copy you share carries it. It always needs a name.
- Two drummers can not show the same name (case aside); a name is at most 60
  characters.

## 15. The Bar Lab

The **Bar Lab** button, on the line under the part rows (beside **Song wizard…**),
opens a window that shows each bar of the song note by note, exactly as it plays
(the same notes a `.mid` export writes). While the host plays, a **playhead
line** moves over the bars, as in a DAW (digital audio workstation).

- **The grid** has one row per piece: the everyday pieces (crash, hi-hat, hi-hat
  foot, snare, kick), the kit's toms, and every piece the bar plays. *More
  pieces* shows every pad of the kit. A row is named after the kit's pad.
  The columns are the steps of the bar in the meter the host gives it; the
  column **→1** on the right holds the crash a fill lands on, on the next bar's
  downbeat.
- **A note** is a block whose height is its velocity: grey for the groove,
  amber for an accent of the drummer, violet for the fill (its beats are
  shaded). The hand's hi-hat is one row: a full dot closed, half a dot half
  open, a ring open; the foot is a triangle on its own row.
- **The strip at the bottom** is the whole song, one box per bar, under its
  part's name and in its part's colour. Click a bar to see it; a padlock marks
  a locked part. While the host plays, the part that plays is lit (its name
  band and its bars) and its playing bar is lit most.
- **The top bar**: ◀ ▶ (or the arrow keys) step from bar to bar; the chip says
  the part, the bar in the part and the bar in the song; *Drums* and
  *Percussion* choose the player; *Recompose* gives the bar's part a new take;
  *Follow* turns the page as the song plays: the view stays while the playhead
  is in the bars it shows (one bar, or the 2 to 4 you chose), and moves to the
  bar that plays when the playhead leaves them, from part to part, and back to
  the start when the song loops (choosing a bar turns it off; the playhead line
  and the lit parts show with Follow off too).
- **The inspector** on the right has three cards that fold: *Selection* (the
  note you clicked: its piece, velocity and where it comes from), *Bar* (its
  meter, whether it is a fill bar, a repeat, a locked part) and *Legend*. The
  ▶ button folds the whole inspector to a narrow rail.

### Editing a bar

Your notes are played over what the drummer composes: they stay when the part
is recomposed, when the Power or a setting changes, and when parts are added
or moved around their part. They are saved with the project, the drums' and
the percussion's apart.

- **Double-click** an empty cell to add a note (velocity 100), a note that plays
  to keep its row **silent** there (a red cross), a cross to give the drummer's
  note back.
- **The wheel** over a note changes its velocity by 4; with **Ctrl** (Cmd on a
  Mac) over the hi-hat it opens one step: closed, half open, open.
- **Delete** keeps the picked note's row silent.
- The *Selection* card has the picked note's **velocity**, **Silence** and
  **Composed** (your edit taken back). With the inspector folded, the same
  controls sit under the grid.
- The *Bar* card chooses where your edits go: **Bar** (this bar), **Repeats**
  (this bar of the part, on every repeat) or **Part** (every bar of the part);
  the closer one wins a cell. **Clear edits** takes back the edits of that
  choice; **Export .mid** writes the bar as it plays.
- **↶ ↷** (Cmd+Z, Cmd+Shift+Z) undo and redo your note edits. A dot in the strip
  marks a bar with edits.

### Many notes, bars and rows at once

- **Pick several notes**: Shift-click (or Cmd-click) adds a note to the pick;
  a drag from an empty cell picks every note it covers. The velocity, the wheel,
  *Silence* and *Composed* then act on every picked note, in one undo step.
- **Copy and Paste** (in the *Selection* card, or Cmd+C, Cmd+V) copy the picked
  notes and paste them from the picked note's step, on the same rows; what
  falls past the bar is left out.
- **Copy bar** and **Paste bar** (in the *Bar* card) make the bars of your
  choice (bar, repeats, part) play the copied bar note for note. **Freeze bar**
  keeps a bar as it plays now: recomposing no longer changes it.
- **Click a row's name** for its menu: *Silence the row* or *Give the row back*
  in this bar, its part or the whole song; *Copy the row*, *Paste the row*.
- **Drag across 2 to 4 bars of the strip** to see them side by side; edits go to
  the bar they are made in. A click on one bar shows that bar alone.

A note keeps to its usual hand; when that hand already plays there, the other
hand takes it, and when both play, the drummer's stroke of its hand gives way.
A note on a piece the kit does not have plays its stand-in.

## 16. The pad strip and the kit editor

The strip at the bottom of the window shows one pad per piece (43; the pads of the
percussion slots join them with *Show percussion*, section 4), laid out in a
fixed order: a given drum always sits in the same slot, so switching kits only
changes which pads are live — nothing shifts. A pad the kit does not play (e.g.
Kick 2 on the Standard kit) is drawn pale. **Snare2** is a second
snare for *Use the 2nd kick and snare* (section 9): General MIDI has no second
snare, so it starts on note 40 (Electric Snare), the note the rimshot uses too;
give it its own note with *Change note...* if your sampler has a second snare.
The last pads are the **half-open hi-hat**, **Ride 2**, **Rototom 1 to 4** and the
**Brush sweep**. A kit without one plays its nearest piece instead (the open hat,
the ride, the highest toms); a brush sweep with no pad of its own is not played.
A pad may also sound its **brush** and **mallet** strokes apart, on a note and a
sound of their own (a brushed snare, a tom struck with a mallet); a pad without
them plays the stroke as its plain stroke (the brush styles are written soft). The brush styles (Brush Swing,
Brush Ballad, Brush Waltz, Bossa (brush)) play every hand stroke on the drums and
cymbals with brushes, fills included, and sweep the snare with the left hand. Click a live pad to audition it: it
plays what the song would play, so a muted pad stays silent and a redirected pad
sounds its target.

### Changing the kit

The **Edit kit** switch above the pads turns the kit editor on. It is available
only while the host is stopped, and it turns itself off when the host starts.
Switched off, the window is as it always was. Switched on, a toolbar appears
and a click on a pad opens its menu:

- **Add to kit** — the pad plays, on its General MIDI note.
- **Remove from kit** — the pad leaves the kit and the drummer uses the nearest
  instrument instead: no hi-hat, the ride; no ride either, the lowest tom; a
  missing tom, the nearest tom.
- **Mute** — the pad is silent for the whole song: nothing in playback, in an
  exported `.mid` or in the analysis JSON.
- **Redirect to...** — its hits are played on another pad of the kit. Pads of the
  same family come first (a second kick to the kick, a tom to another tom), then
  the other pads. The result is always playable: two strokes of one limb never land
  on the same instant.
- **Change note...** — the MIDI note the pad sends (0-127) and an optional label,
  for example to reach an instrument that General MIDI does not have. The pad
  keeps its role: a tom sent to a taiko note is still played like a tom.
- **Choke group** — the groups this pad is in (tick or untick one), **New group
  with this pad**, and **Choke groups...**, the window below.

#### Choke groups

A choke group is a set of pads that cut each other's sound, as a hand damps a
drum: a hit of one pad fades out the other pads of the group that still ring. A
closed hi-hat that stops the open one is the usual case; a flat palm on a bayan
that stops its open ring is another. The groups belong to the **kit**: they are
saved with it (and with the project's retouches) and work whatever bridge you
choose. They act on the kit's **internal sound**; a sampler that plays the MIDI
keeps its own choke settings. When both a kit group and a bridge group cut a pad,
the kit's fade is the one heard.

**Choke groups...** (in the kit toolbar, or in a pad's menu) lists the kit's
groups. For each one:

- the **pads** button lists its pads; click it to add or take out a pad;
- **Cut by** — which pads stop the group's pads: *any pad of the group* (each
  cuts the others), or only the pads you tick. A group holding the open hi-hat,
  cut by the closed and the pedal hi-hat, stops the open one when the others
  play and never the other way. A kit imported from an SFZ file gets its groups
  this way from the file's `group` and `off_by`;
- **Cuts itself** — a hit also stops the last hit of its own pad, as a player
  stops a drum before striking it again. Off, two hits of one pad ring together;
- **Fade** — how long a cut sound takes to fade out, 1 to 500 ms (5 ms by
  default, the speed of a hi-hat; 30 to 60 ms sounds like a palm on a hand drum).
  Double-click it for 5 ms;
- **Delete** removes the group.

**Add a group...** starts a group with one pad of the kit; a kit holds up to 32
groups.

A pad shows its state: muted pads are hatched with *muted*, redirected pads have
a dashed outline and the target, a removed pad shows the pad that stands in for it,
and a pad on a changed note shows the note. A *modified* mark by the title says the
kit differs from the one loaded. A pad you add only plays when the style or the
drummer asks for it: the kit decides what *can* be played, never what the drummer
*wants* to play.

The retouches are saved **in the project**. To keep them for later, **Save as new
kit...** makes a kit of your own (listed with the others), **Save** writes over
a kit of yours, **Revert to kit** drops the changes and **Delete this kit** moves
one of yours to the trash. A kit that came with DrumPersona is never overwritten.
Choosing another kit while the current one has changes asks first. **List...**
shows the pads as a list you can use with the keyboard (Return opens the pad's
menu).

### Prefs

**Prefs...** (top right) holds the preferences that are
not part of the music:

- **Language** — English, French or Spanish.
- **Theme** — one of the seven built-in themes, or one of your own (section 21).
  Green, Amber and Blue are flat dark consoles; Marble Green, Marble Blue and Marble
  Amber put a worn texture on the frame round the cards (Marble Blue 45 turns its
  streaks on the diagonal). All of them have machined dials with a shadow, number
  displays, shaded card edges and raised fold arrows, in one accent colour.
- **Middle C** and **Note names** — how MIDI notes are named in the note list:
  which octave number note 60 gets (C3 or C4), and letters (C D E), solfege
  (Do Re Mi), both, or automatic (follows the language).
- **Build stamp** (bottom left) — which build of DrumPersona is loaded; click it
  to copy it into a bug report.

You can keep them **for all your projects (global)**, on this computer, or
**only in this project**, where they take priority over the global ones. OK
applies them to the open window at once.

> While the host plays, anything that would rebuild the song is greyed — the song
> structure, the Part panel, the style and drummer menus, *Edit kit*, the drummer
> editor, the import and the exports. Power, Percussion, Timing, Accents, the kit
> menu (a new kit plays from the next bars; a kit with changes not saved asks
> first), the MIDI map, the theme, the language, Prefs and the pad audition stay live. Hover a greyed
> control to be told why.

## 17. The rhythm visualizer

The **Rhythm visualizer** button, right of the *Pads (kit)* title, opens a floating
window that shows the bar that is sounding, one pad per card. It is read-only: it
shows what the drummer composed, it never changes it.

- **The shape is the bar.** A card's polygon has one corner per beat of the host's
  time signature: a triangle in 3/4, a square in 4/4, a pentagon in 5/4, a heptagon
  in 7/8. Two beats make a plain line. Corner 1 is at the top and the beats go
  clockwise. The signature always follows the DAW, so the shape changes when the
  host changes meter.
- **Hits.** A filled dot is a hit, placed where it falls in the bar. Small dots
  along the sides are the subdivisions that pad can use (eighths, sixteenths,
  triplets...); a kick on the beats has none, a busy hi-hat has several per side.
- **Beat groups.** In a grouped meter, a ring around a corner marks where a beat
  group starts: 5/4 as 2+3 rings corners 1 and 3, 7/8 as 2+2+3 rings 1, 3 and 5,
  9/8 as 3+3+3 rings 1, 4 and 7. These are the groups the drummer plays on
  (section 10).
- **The playhead.** While the host plays, a small outline polygon goes round. A hit
  it has just crossed turns blue with a thick ring (the thick ring, not the colour
  alone, is the cue).
- **Which pads.** Every pad that a style of the song can play, through your kit's
  routing (muted, redirected and stand-in pads included), in the kit's order. The
  list only changes when you change the kit, a style or the song structure. A pad
  with no hit in the current bar is drawn pale at the same size, so nothing moves
  from bar to bar.
- **Stopped.** The last bar that sounded stays on screen, without the playhead.
  Before the first play, the cards are pale and the window says *Play to see the
  hits*.
- **The window.** Resize it as you like: every card always shows. Cards sit four to a
  row; when the window is too short for that, they shrink into more columns, live as
  you drag. Only a window too small for readable cards scrolls vertically. Its size and place are remembered while the plug-in stays open (not
  between sessions). Closing it only hides it.

## 18. Importing a groove from MIDI

*Import from MIDI…* turns a drum MIDI clip into one or
more user **Style** assets. It reads a Standard MIDI File (format 0/1/2,
multi-track), keeps the note-ons in the General-MIDI drum range (35–81), and
quantises them to a sixteenth-note grid in the file's time signature.

- A single-meter clip → one style.
- A clip that changes meter → one style per same-meter section, each on its own
  grid (a 7/8 section gets a 7/8 grid).
- Nothing is overwritten (a name clash gets a `-2`, `-3`… suffix).
- A clip with no GM drums, an unreadable file, or SMPTE timing is reported and
  nothing is written.

Imported styles appear in the Style selector **immediately** — DrumPersona
reloads its library after a successful import, no restart needed.

## 19. Exporting a `.mid`

*Export .mid…* writes the song exactly as it plays — fills, per-part settings,
Pocket, Habits, Timing, bar edits and every millisecond of feel — to a Standard
MIDI File (960 ticks per quarter) on the bridge's channel. The file carries the
song's **tempo and time signature changes** (one Set Tempo and one Time
Signature event at each change, as the SMF 1.0 standard asks), and each bar has
its own length — so a song with a 7/8 bridge lines up bar for bar in any
sequencer. These changes come from the map learned while playing (section 3):
**play the song once before exporting it**; a song never played exports in the
meter and tempo of the moment. *Export this part…* (Part setup tab) writes only
the selected part. If the bridge enables hi-hat openness (section 22), the export
also writes the CC #4 openness just before each hat note. Drop the `.mid` into
any sequencer: it lines up with what you heard.

## 20. The analysis report (JSON)

**What it is for.** When the drummer plays something that sounds wrong, this
file shows *why*, note by note. Attach it to a support ticket on
[GitHub](https://github.com/gaumondp/drumpersona/issues): it lets the
developers replay your song exactly, find the bug and improve the drummers.
Say in the ticket which bar sounds wrong.

**How.** *Export analysis (JSON)…* in **MIDI and reports**. Play the song once
first, so the meter and tempo changes are known (as for the `.mid`).

**What it contains** — the same bars you hear and the `.mid` holds:

- **Where it was made** (`environment`): the date and time, the operating
  system, the processor, the memory (RAM), the host (DAW) and its version, the
  plug-in format (VST3, AU or CLAP), version and build.
- **The song**: the global style (its id, name and family) and drummer, the kit
  it plays through (its name, id and whether it was modified), Power, Velocity
  min and max, Timing, Percussion, the number of parts and bars.
- **Each part**: its style (id, name and family) and drummer (and whether they are inherited), its
  fill triggers (`auto`, `on`, `off`) and main fill settings, half time, lock.
- **Each bar**: its meter, tempo and grid, whether it is a fill, and every
  note — which drum, which limb, how hard, and how many milliseconds off the
  grid. Then the song's final hit.

Nothing personal is written: no file path, no user name, no project name. The
file is plain text: open it to see exactly what you share. Its settings keep the
engine's own scale (0 to 1, where the screen shows 0 to 100), at most 3
decimals. For the curious: `tools/analyze_song_json.py` summarises one.

## 21. User files, saving and themes

(Where your files are on each system, and how to remove DrumPersona by hand: [`FILES_AND_REMOVAL.md`](FILES_AND_REMOVAL.md).)

**What your DAW project keeps.** Your parts (their kinds, lengths, links,
settings and takes), the style, the drummer and its mood, the kit and its
retouches, the MIDI map, the Accents and the mixer are DrumPersona's state, which every host stores in
the project the standard way of each format (the plug-in state of AU, VST3
and CLAP). They come back when you reopen the project, in any host. When you
change the song, DrumPersona tells the host the project changed (the call each
format has for it), within about a second, so the host offers to save it. If
you close the project without saving, those changes are gone, as any other
unsaved change. DrumPersona's own Undo list (section 6) lives only while the
plug-in is open; your host's Undo covers the host's own edits and the
automatable parameters (Power, Percussion, Timing, Velocity min / max).

Shipped assets and your own files live in **separate** locations; a user file
whose `id` matches a shipped one **wins** (an overlay) and the shipped original
is never touched by an update.

Every asset file is **XML** — a plain-text format you can open in any editor. There is **no binary blob, no hidden database**: a style,
a drummer, a kit and a bridge are each a readable text file whose fields say in
words what they do. That is deliberate, and part of DrumPersona's open approach:
you can **read** exactly what a shipped asset does, **copy** one as the starting
point for your own, **diff** two versions, or **share** a file with someone else
— nothing is locked away. If you can read a config file, you can read (and
remix) a DrumPersona asset. (The syntax tips, when you hand-edit one, are in
[`DEVELOPER_GUIDE.md`](DEVELOPER_GUIDE.md).)

- **Personas** save from the drummer editor; **styles** from *Import from MIDI…*.
- **Kits** save from the kit editor ([section 16](#16-the-pad-strip-and-the-kit-editor));
  **bridges** are edited by hand as a user copy (reloaded when you save it, no
  restart). A kit that came with DrumPersona is embedded in the plug-in and can
  not be overwritten from it; do not replace shipped files by hand either — copy
  one and give the copy its own id.
- **Themes** — seven come with the plug-in (Green, Amber and Blue, flat; the same
  three in Marble, with a texture on the frame, and Marble Blue 45). Your own are `.xml` files in the `themes` folder, chosen in
  **Prefs...** with the built-in ones; your own texture pictures go in
  `themes/surfaces`. See [`THEME.md`](THEME.md).
- **Language** — chosen in **Prefs...**: English, French or Spanish, applied at
  once to the open window.
- **Drummer names** — the names you gave with **Rename…** (section 14) live in
  `names.xml`, for every project on this computer. A copy that can not be read
  is moved to the trash folder, never overwritten.
- A user file bigger than 1 MiB is not read (a preset someone sent cannot fill
  the memory); it does not appear in the lists. A MIDI file to import may be up
  to 5 MB, far more than a whole drum song.
- **Tooltips** — hover any control for a short explanation of what it does.

## 22. Hi-hat openness and the bridge

Some samplers accept a **continuous hi-hat openness** controller. When a bridge
sets `hihat_use_cc`, DrumPersona sends a **CC #4** value just before each hat
note (pedal = shut, closed = slightly open, open = open), so the sampler plays
the matching sound. The shipped Steven Slate Drums 5.5 bridge
enables it; the General MIDI bridge leaves it off. This works both in live
playback and in the exported `.mid`.

## 23. Troubleshooting

- **No sound.** Only the FM kits and the kits you import from a SoundFont make a sound of their own; any other kit emits MIDI only. Check the MIDI routing into your
  sampler and that the sampler is on the right channel (the GM bridge uses
  channel 10).
- **Nothing plays past a point.** The song ends after its last part (it does not
  loop back to the first): add parts or repeats to cover the whole DAW song.
- **A part does not change when I change a setting.** It is locked: its padlock
  is lit and its tab header reads "(locked)" (section 8). Unlock it.
- **A part plays only a plain kick, snare and hi-hat.** The host's time
  signature is outside the supported range (section 10): DrumPersona keeps the
  beat until the host comes back to a supported one.
- **A hand-edited `.xml` won't load.** The plug-in loads the rest and reports
  the problem. Field reference is in
  [`DEVELOPER_GUIDE.md`](DEVELOPER_GUIDE.md).
- **Controls are greyed.** The host is playing; stop the transport to change the
  song, the style, the drummer, to edit the kit or to export (section 16 lists what stays
  live). Or the selected part is locked, which greys its tabs (section 8). Hover
  a greyed control: it says which.
- **A kit is missing when the project opens.** The kit the project was saved with
  is gone (a deleted kit of yours, or a project from another computer). The
  Standard kit is used instead, with the project's retouches that still apply,
  and a message tells you.
- **Kick 2 or a tom is silent.** The kit may mute it or not play it; with the kit
  editor on, look at the pad (section 16). The song also only plays a piece the
  style or the drummer asks for.
- **I hear no reverb.** The pads send nothing to a reverb at first: raise their
  *Rev* (or *Pads' send* in the output's unfolded row, in the Outputs window),
  and check that the output's *Reverb level* is above 0 and *No effect* is off
  (section 1, *The outputs*).
- **A pad is silent since I moved it to another output.** *Mix all to output 1*
  is off and the host does not route that output: turn it back on, or route the
  output's channel pair to a track (section 1, *The outputs*).
- **Simplify does not make the drums softer.** By design: it only takes notes
  away. Lower **Power** to play softly (section 3).
- **One part ignores the Simplify dial or its automation.** The part has its own
  Simplify (its Habits tab; *Reset to drummer* follows the global dial again),
  or it is locked (section 8).
- **The song stops on a single kick, or the Intro has no roll.** Simplify is high
  (or the fills are sparse): the ending and the Intro's gesture step down with it
  (section 11).

### Credits

Several styles use statistics from the
[Groove MIDI Dataset](https://magenta.withgoogle.com/datasets/groove) (Google LLC,
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), read with
`tools/groove_stats.py`: how often each piece strikes each cell of the bar, and how far
the off-beats swing. No recording is copied or shipped. Thanks to the ten drummers who
played it.

## Documents

The rest of the documentation set:

- [`TUTORIAL.md`](TUTORIAL.md) — a five-minute first run and two worked examples.
- [`GLOSSARY.md`](GLOSSARY.md) — every acronym and interface term defined.
- [`DRUMMERS_AND_STYLES.md`](DRUMMERS_AND_STYLES.md) — the shipped drummers and
  styles catalogue.
- [`POLYRHYTHMS.md`](POLYRHYTHMS.md) — the polyrhythm styles, the drummers who
  play them, and what a DAW can and cannot do.
- [`DEVELOPER_GUIDE.md`](DEVELOPER_GUIDE.md) — author your own styles, drummers,
  kits and bridges by editing XML.
- [`ASSET_XML_FORMATS.md`](ASSET_XML_FORMATS.md) — every field of those XML files.
- [`THEME.md`](THEME.md) — the built-in themes, and how to make your own.
- [`FILES_AND_REMOVAL.md`](FILES_AND_REMOVAL.md) — where the files are, per system, and how to remove DrumPersona by hand.
- [`BUILD.md`](BUILD.md) — compile, bundle and install for a DAW.
- [`ARCHITECTURE.md`](ARCHITECTURE.md) — how the engine is built.
- [`LIMITATIONS.md`](LIMITATIONS.md) — what DrumPersona does not do, or does narrowly, by design.
- [`../README.md`](../README.md) — the project overview.
- [`../CONTRIBUTING.md`](../CONTRIBUTING.md) — how to contribute.
