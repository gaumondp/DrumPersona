# Drummers & Styles

What ships in v1 — **41 personas** (34 drummers and 7 percussionists), **89
styles** and **11 percussion styles**. A **style** is
the song's groove (what a genre plays); a **persona** is how a drummer plays it
(feel, fills, choices). The two are independent: any drummer plays any style.

In the plug-in the pickers show each entry as **"Name — short description"**
(e.g. *Grid — Quantised machine feel*, *Standard — Drums only, 12 pads*) and are
grouped into sections: **styles by family**, **drummers by category**
(Inspired / Generic / Percussionists). The selected value is still the asset id.

Meter follows the DAW: the composed bar uses the host's time signature, and
every style plays in every supported meter, re-laid on the host bar's groups
(see [Time signatures](#time-signatures) below and the manual, section 10).

Shipped drummers are first-name only by design — DrumPersona names a playing
school, never a real person.

To create your own drummer, style, kit or bridge, see
[`DEVELOPER_GUIDE.md`](DEVELOPER_GUIDE.md). To change the look of the plug-in,
see [`THEME.md`](THEME.md).

## Asset ids & sharing

Every drummer and style carries a **private short id** (an 8-character code)
stored inside its file — this is its real identity, not the file name. You never
see it: the pickers show the display name. DrumPersona **generates a fresh unique
id** whenever you create or import a drummer/style, so you can **share a file
with another user** (just send the `.xml`) without two assets ever colliding,
even if you both named yours the same. The shipped drummers and styles keep a
**fixed id forever** — "Marge" has the same id on every install. If a saved
project can no longer find a referenced id (a file was deleted or replaced), that
project must be revised to point at an asset that exists.

## Table of contents

- [Drummers (personas)](#drummers-personas)
  - [Time signatures](#time-signatures)
  - [Generic — playing-school archetypes](#generic--playing-school-archetypes)
  - [Inspired — a nod to a playing school](#inspired--a-nod-to-a-playing-school)
  - [Percussionists](#percussionists)
  - [How far each drummer escalates (energy)](#how-far-each-drummer-escalates-energy)
  - [Who reaches for the bigger kit](#who-reaches-for-the-bigger-kit)
- [Kits for each drummer](#kits-for-each-drummer)
- [Styles](#styles)

## Drummers (personas)

### Time signatures

The supported time signatures are the same for every drummer, every
percussionist and every style:

| Beat unit | Beats per bar | Examples |
|---|---|---|
| half note (x/2) | 1 to 16 | 2/2, 3/2 |
| quarter note (x/4) | 1 to 16 | 3/4, 4/4, 5/4, 7/4, 11/4 |
| eighth note (x/8) | 1 to 32 | 6/8, 7/8, 9/8, 12/8, 13/8, 21/8 |
| sixteenth note (x/16) | 1 to 32 | 7/16, 15/16, 17/16, 29/16 |

**No drummer or percussionist is limited to some of them**: none refuses 5/4,
7/8 or 15/16, and none plays a 4/4 bar squeezed into them. Every pair of a style
and a player is checked in 2/4, 3/4, 5/4, 7/4, 6/8, 7/8, 9/8, 11/8, 13/8, 15/16
and 17/16: a drummer keeps the style's fills, its snare and a kick that moves,
a percussionist its percussion lanes. A signature
outside the table plays a sober kick, snare and hi-hat on the beats.

What changes with the meter is the **style**, not the player: a style written
for one meter (its *home meter*: 4/4 unless noted in [Styles](#styles)) plays its own
bars there, and is re-laid by role in any other. So does a percussion style:
*Tabla Thekas* and *Talas (Carnatic)* have their own cycles in the meters
listed for them, and play their figures re-laid in any other meter. Ravik's
*Teental* mood spreads its 16 beats over four bars of 4/4.

### Generic — playing-school archetypes

| Drummer | Playing school |
|---------|----------------|
| Bolt | Punk / garage — driving 8ths, ahead of the beat<br>*Grunge, Hardcore D-Beat, Punk, Ska* |
| Cleo | Syncopated funk — deep pocket, ghost notes, chattering hi-hat<br>*Modern Funk, Gospel Shout, New Orleans Second Line, Neo-Soul* |
| Dash | Arena rock power — on the beat, big tom fills<br>*8th Rock, Arena Rock, Glam Stomp, Clave Tom Beat* |
| Epic | Grand prog — galloping kicks, rolls and flams, crashes, big crescendo tom fills (moods: a fuller gallop, bigger fills, the double kick, more crashes, the ride bell)<br>*Metal Gallop, Ride Rock* |
| Funky | Funk-rock — hard backbeat and rimshots, a syncopated kick, accented sixteenths, fills that run long through the toms (moods: a busier kick, a chatty hi-hat, beat 3 left empty, bigger fills, open hats, rimshots)<br>*Nu Metal, Soft Rock 16ths* |
| Hans | Cinematic — low toms in ensemble, slow crescendos, big lone hits and the space around them; tom builds into the next scene (moods: Swell, waves that rise then end on one hit; War drums, the floor tom on every beat; Ticking, a dry rim pulse; Braams, the hits alone; Mallets; No cymbals)<br>*Cinematic Toms* |
| Grid | Machine — perfectly quantised (lower timing bound)<br>*80s Synth Pop, Disco, House, Techno* |
| Marge | Laid-back pop/rock — behind the beat, solid backbeat<br>*Basic Rock, Indie, Motown Backbeat, Power Ballad 12/8* |
| Nyx | Linear / neo-soul — hands step aside for kick and snare, dense ghosts<br>*Modern Funk, Neo-Soul, Soul Ballad* |
| Proggy | Precision prog — linear hand figures, ghost notes, small throw-ins, surgical fills, tight time (moods: fully linear, the hat leading into the backbeat, more ghosts, the ride bell, a gallop)<br>*Odd 7/8, Prog 11/8, Prog 5/4, Prog 5/8* |
| Psy | Psychedelic and light — space grooves under 100 BPM, floor-tom figures, ringing cymbals; often on mallets or brushes (moods: Space, Mallets, Brushes, Tribal, Build, Drive; half time in a breakdown or a bridge)<br>*Space Groove, Psych 6/8, Psychedelic Toms, Post-Rock Build* |
| Rex | Double-pedal metal — fast double kick (upper power bound)<br>*Metal Blast Beat, Modern Metal, Groove Metal, Metal Gallop* |
| Rio | Latin / Afro-Cuban — clave, cross-stick, independence<br>*Bossa Nova, Mambo, Samba, Songo* |
| Simply | Simple, song-serving — steady backbeat, almost no fills (moods: the hi-hat off the backbeat, a looser time, open-hat ends, the ride, the cross-stick)<br>*80s Synth Pop, Glam Stomp, Motorik, Power Ballad 12/8* |
| Soundless | Mute placeholder — plays nothing at any power; a silent starting point or a loaded-but-quiet engine |
| Sue | Blues shuffle — triplet feel, warm ghosts<br>*Blues Rock, Rockabilly, Blues Shuffle, Ghost-Note Shuffle* |
| Wes | Soft jazz swing — ride-led, light kick; the brush player<br>*Brush Swing, Brush Ballad, Brush Waltz, Bossa (brush)* |
| Wilde | The wild one — maximum variance (upper timing bound)<br>*Disco, Grunge, Pop-Punk Two-Beat, Arena Rock* |

`Grid` and `Wilde` are the two poles of the timing/power continuum, and make
good test references.

### Inspired — a nod to a playing school

| Drummer | Playing school |
|---------|----------------|
| Boris | Atmospheric post-punk — linear, tom-dominated, 4-bar cycles<br>*Gloom Waltz, Jangle Drive, Open-Hat Rush, Post-Punk* |
| Buddy | Big-band swing — blistering single-stroke rolls<br>*Bebop, Jazz Swing* |
| Clyde | Funk foundation — pioneering linear feel, incessant ghosts<br>*Gospel Shout, New Orleans Second Line, Boom Bap, Breakbeat* |
| Dada | Motorik anchor — repeats 2-bar asymmetric cells (5/4, seven-beat cycles) with machine-like rigour, economy and silence; barely escalates. Moods: ghost notes on the snare and the toms, an electro-disco four on the floor, the groove on the floor tom, the ride; its breakdown keeps the kick alone<br>*Motorik, 80s Synth Pop* |
| Dan | Tribal prog-metal — a floor-tom figure under the groove, kicks on the riff, ghosts on the snare and the toms, 3-bar cycles<br>*Djent, Post-Rock Build, Groove Metal, Stoner Doom* |
| Elvin | Spiritual jazz / triplets — rolling oceanic feel<br>*Afro 12/8 Bell, Hemiola 6/8, Bebop, 3 Over 4* |
| Jerry | Art-rock, toms as seasoning — a tom figure each bar, tom-led fills; the hat line, then the snare, move onto toms only at the top of the power (moods: the groove on the floor tom, rolling toms, No cymbals: not one cymbal, the time on the toms and the cowbell)<br>*Psychedelic Toms, Post-Rock Build* |
| Jojo | Live drum & bass — ultra-fast hand-played 16ths<br>*Breakbeat, Drum & Bass, Jungle* |
| Kai | Explosive classic rock — cascading toms, crash-heavy<br>*Arena Rock, Hard Rock, Surf Rock, Ride Rock* |
| Manu | World / jazz-fusion — melodic toms, airy groove<br>*Afro 12/8 Bell, Afrobeat, Highlife, Samba* |
| Quest | Live neo-soul / hip-hop — deeply behind the beat<br>*Boom Bap, Neo-Soul, Trap* |
| Sess | Iconic studio session — linear, swampy pocket<br>*Ghost-Note Shuffle, Motown Backbeat, Soft Rock 16ths, Half-Time Shuffle* |
| Søren | Thrash metal — ahead of the beat, galloping kicks, crashes, rimshots, half-time breakdown<br>*Groove Metal, Metal Gallop, Nu Metal, Stoner Doom* |
| Stew | Reggae-rock with a chatty hi-hat — sixteenth slips and openings, cross-stick<br>*Calypso, Reggae, Rocksteady, Ska* |
| Terry | Prog virtuoso on a huge melodic kit — 4-bar ostinato cycles (mood *Ostinato*: the feet in 3/4 across the bars)<br>*4 Over 3, Hemiola 6/8, Prog 11/8, 3 Over 4* |
| Tony | Modern jazz, conversational — light rapid ride, bell accents, comping<br>*Bebop, Fusion, Jazz Swing, Jazz Waltz* |
| Vinnie | Complex fusion / improvisation — mostly linear, odd groupings, varied fills (mood *Cross*: the time hand in quarter-note triplets against the beat)<br>*3 Over 4, Fusion, Math Rock, Triplet Half Time* |

### Percussionists

A percussionist plays only percussion, in any style: choose it on the
percussion layer, beside the drummer in the same instance, with its own kit and
MIDI channel ([manual, section 4](MANUAL.md#4-percussion-and-running-several-instances)).
The percussionist brings its **manner** (its feel, moods and fills); the
**percussion style**, chosen under the style picker, brings the **rhythm**. The
drum style stays the one it plays along with: its lanes follow that style's
kick, backbeat and hi-hat. With no percussion style chosen, the first one that
stars the percussionist plays.

| Percussionist | Its manner |
|---------------|---------------|
| Bia | Brazilian — a swinging hand, the pandeiro's lift on the last sixteenth of each beat<br>*Samba and Bossa* |
| Mira | Loose and ornate — the time breathes, the velocities sing, Power brings in every optional stroke<br>*Bembé Bell, Djembé Ensemble, Euclidean Layers* |
| Nour | Middle-Eastern — the darbuka close to the beat, the riq a hair ahead; on a kit with no darbuka it plays the congas<br>*Maqsum and Baladi* |
| Percu | Afro-Cuban — steady, a little loose, lively velocities<br>*Afro-Cuban Son, Bembé Bell* |
| Ravik | North Indian tabla — the dayan on hand drum 1, the bayan on hand drum 2, the sam and the tali a little louder; tihai fills (mood: Teental, its 16 matras over four bars); the South Indian talas on the mridangam too<br>*Tabla Thekas*, *Talas (Carnatic)* |
| Spanol | Flamenco — tight time and no ornament, as for a dancer; on a kit with no cajón it plays the congas<br>*Flamenco Cajón and Palmas* |
| Teo | Tight and simple — on the grid, even velocities, the style's core strokes and little more<br>*Cajón Pop, Pop Conga and Shaker, Djembé Ensemble, Euclidean Layers* |

| Percussion style | Family | What it plays |
|------------------|--------|---------------|
| Afro-Cuban Son | Afro-Cuban | son clave and its bell; maracas on the hi-hat, low conga on the kick, slaps on the backbeat, bongo off the beat |
| Bembé Bell | Afro-Cuban | the 12/8 bell (seven strokes over twelve eighths), shaker, congas; its first half in 6/8, its cinquillo cousin in 4/4 |
| Cajón Pop | Modern | the cajón as a small kit: bass on the kick, slap on the backbeat, the edge between, a shaker |
| Djembé Ensemble | West African | two djembés (hand drums 1 and 2), a dun-dun (hand drum 3) and an iron bell |
| Euclidean Layers | Euclidean | rhythms by rule: shaker 5 over 16, bongo tresillo, bell 7 over 16, claves 5 over 16, conga on the kick |
| Pop Conga and Shaker | Modern | congas on the kick and the backbeat, shaker on the hi-hat, tambourine on the accents |
| Tabla Thekas | North Indian | keherwa in 4/4 (its dugun, double speed, now and then), teental over 16/4 (a bar now and then in dugun, tigun on a triplet grid, chaugun on a sixteenth grid), keherwa on the quarters over 8/4, dadra in 6/8 and 3/4, rupak in 7/8; tihai fills |
| Flamenco Cajón and Palmas | Flamenco | cajón and palmas: tangos and rumba in 4/4, bulería in 12/8, 6/8 and 3/4 |
| Maqsum and Baladi | Middle Eastern | darbuka: maqsum, baladi, saidi, malfuf in 4/4, karsilama in 9/8, samai in 10/8; a riq-like tambourine |
| Samba and Bossa | Brazilian | pandeiro, ganzá, surdo, agogô, tamborim, bossa clave, baião triangle |
| Talas (Carnatic) | South Indian | the mridangam on the tabla's hand drums: adi tala in 4/4, rupaka in 3/4 and 6/8, misra chapu in 7/8, khanda chapu in 5/8; the thoppi opens every anga; mora fills |

### How far each drummer escalates (energy)

Above 60% Power every drummer plays its whole groove; from there its
**energy** (0–1) decides how much *more* it plays as it gets louder — more of
its accents (crashes, open hats, kick pushes, tom runs), more ghosts, the
style's optional hits — never a voice its style or kit lacks.

| Energy | Drummers |
|--------|----------|
| 0 (only louder) | Grid, Soundless |
| 0.1 | Dada |
| 0.15–0.25 | Simply, Marge, Wes, Proggy, Sess, Teo |
| 0.3–0.4 | Boris, Nyx, Sue, Terry, Clyde, Quest, Stew, Rio, Psy |
| 0.45 | Ravik |
| 0.5–0.6 | Cleo, Jerry, Manu, Bolt, Elvin, Jojo, Tony, Nour, Spanol, Dan, Funky |
| 0.7–0.8 | Dash, Rex, Vinnie, Buddy, Percu, Bia, Epic, Søren, Mira |
| 0.95–1 | Wilde, Kai |

### Who reaches for the bigger kit

A piece beyond the style's groove plays only when the kit has it, the style
tolerates it (its reach) and the drummer wants it.
The crash and the hi-hat foot are every drummer's, in every style that does not
refuse them (Bossa (brush) refuses the crash); the ride bell comes with the ride:

| Habit | Drummers (strongest first) |
|-------|----------------------------|
| Double kick (2nd kick on kick runs) | Rex, Wilde, Terry, Kai, Dan, Proggy, Vinnie, Epic, Søren |
| Ride bell | Tony, Elvin, Vinnie, Wes, Terry, Proggy, Epic, Buddy, Nyx, Cleo, Wilde |
| Tambourine layer | Dash, Sess, Marge |
| Chatty hi-hat (sixteenth slips, quick openings) | Stew, Cleo |
| Linear (the hat steps aside for kick and snare) | Clyde, Nyx, Sess, Boris, Vinnie, Proggy |
| Cycle (the groove repeats a cell through the part) | Dada (2 bars), Dan (3 bars), Boris, Terry (4 bars) |
| Every tom the style tolerates, above 60% | the drummers with a tom pattern: Boris, Dan, Terry, Kai, Wilde, Jerry, Manu, Percu |

## Kits for each drummer

The suggested kits are there to make a start simple: a free sampled kit from
the Kit Library sounds inside DrumPersona as soon as it is installed, with
nothing else to set up. You are never tied to them. Every pad also sends
MIDI (the mixer's **MIDI** switch), so you can play DrumPersona through any
drum sampler or hardware module of your own on a MIDI track. Choose the
bridge that matches its note map (**General MIDI (channel 10)** by default),
and turn a pad's **Int** off when only the external sound should play
([manual, section 1](MANUAL.md#1-signal-flow-from-drumpersona-to-sound)).

The kit menu opens on **For <drummer>**, the kits that suit the drummer you
picked, among those you installed and those of the Kit Library:

- A **percussionist** is suited by the kits that play most of what it plays,
  first one whose pads carry the instrument it is written for (Nour's
  darbuka, Spanol's cajón).
- A **drum-set drummer** is suited by the kits made for the style families of
  the styles that suggest it, each style counting once: Tony, mostly jazz,
  gets the bop kits first.
- A kit not installed opens the Kit Library with that kit checked. A kit you
  import from your own `.sf2` or `.sfz` is weighed by its pads for a
  percussionist; it has no style family, so it is not suggested to a drum-set
  drummer.

Before you install anything, the suggestions are those below (catalogue
revision 2). The last column is the shipped kit the drummer's author picked:
it comes after the others in the menu, and keeps the **★**, until a kit you
installed suits the drummer better. Most of them are MIDI-only note maps, for
an external sampler.

| Drummer | Suggested kits (Kit Library) | Shipped kit |
|---------|------------------------------|-------------|
| Bia | GeneralUser GS 2.0.3, MuseScore General 0.2 | Percussion (Latin / hand) |
| Bolt | Salamander Drumkit, ColomboADK, MuldjordKit | Standard |
| Boris | Salamander Drumkit, MuldjordKit, ColomboADK | Standard |
| Buddy | Blonde Bop, Blonde Bop HR | Jazz Minimal |
| Cleo | Black Pearl, GeneralUser GS 2.0.3, MuseScore General 0.2 | Standard |
| Clyde | Black Pearl, GeneralUser GS 2.0.3, MuseScore General 0.2 | Standard |
| Dada | Red Zeppelin, Black Pearl, Salamander Drumkit | Compact |
| Dan | MuldjordKit, Salamander Drumkit, ColomboADK | Prog Rock |
| Dash | Black Pearl, Red Zeppelin, ColomboADK | Rock Big |
| Elvin | Salamander Drumkit, Blonde Bop, Blonde Bop HR | Jazz Minimal |
| Epic | Black Pearl, Red Zeppelin, Salamander Drumkit | Prog Rock |
| Funky | Black Pearl, Red Zeppelin, Salamander Drumkit | Standard |
| Grid | GeneralUser GS 2.0.3, MuseScore General 0.2, Red Zeppelin | — |
| Hans | Red Zeppelin - Deep toms (a variant installed with Red Zeppelin) | eKit-Persona-2 Deep (FM, shipped) |
| Jerry | Black Pearl, Black Pearl - Skins only (no cymbal), Salamander Drumkit, MuldjordKit | Standard, eKit-Persona-1 Skins |
| Jojo | GeneralUser GS 2.0.3, MuseScore General 0.2 | Standard |
| Kai | Black Pearl, Red Zeppelin, Salamander Drumkit | Rock Big |
| Manu | Black Pearl, Salamander Drumkit, Red Zeppelin | Standard |
| Marge | Black Pearl, Red Zeppelin, Salamander Drumkit | Standard |
| Mira | Buskmans Holiday, GeneralUser GS 2.0.3, MuseScore General 0.2 | — |
| Nour | World Percussion, Buskmans Holiday, Tabla | Percussion (Latin / hand) |
| Nyx | Black Pearl, GeneralUser GS 2.0.3, MuseScore General 0.2 | Standard |
| Percu | GeneralUser GS 2.0.3, MuseScore General 0.2, Buskmans Holiday | Percussion (Latin / hand) |
| Proggy | Salamander Drumkit, MuldjordKit, Red Zeppelin | Prog Rock |
| Psy | Black Pearl, Black Pearl 5pc (rototoms), Salamander Drumkit | — |
| Quest | GeneralUser GS 2.0.3, MuseScore General 0.2, Black Pearl | Standard |
| Ravik | Tabla, World Percussion, Buskmans Holiday | — |
| Teo | Buskmans Holiday, World Percussion, GeneralUser GS 2.0.3 | — |
| Rex | MuldjordKit | Metal |
| Rio | Blonde Bop, Blonde Bop HR, Black Pearl | Standard |
| Søren | MuldjordKit, Red Zeppelin, GeneralUser GS 2.0.3 | Metal |
| Sess | Black Pearl, Red Zeppelin, ColomboADK | Standard |
| Simply | Red Zeppelin, Black Pearl, Salamander Drumkit | Basic |
| Soundless | — (it plays nothing) | — |
| Spanol | Buskmans Holiday, World Percussion | eKit-Persona-1 (FM, shipped) |
| Stew | Black Pearl | Standard |
| Sue | Black Pearl, Red Zeppelin, Blonde Bop | Standard |
| Terry | Salamander Drumkit, Red Zeppelin, MuldjordKit | Prog Rock |
| Tony | Blonde Bop, Blonde Bop HR, Red Zeppelin | Jazz Minimal |
| Vinnie | Salamander Drumkit, Red Zeppelin, MuldjordKit | Prog Rock |
| Wes | Blonde Bop, Blonde Bop HR, Black Pearl | Jazz Minimal |
| Wilde | Red Zeppelin, Salamander Drumkit, MuldjordKit | Rock Big |

The GeneralUser and MuseScore banks hold a whole General MIDI kit, Latin
percussion included (agogô, cabasa, triangle, wood block), which is why they
suit Bia and Percu. A kit's style families are kept in the catalogue
(`drumpersona-kits-index.xml`, `families="..."`), so a new kit or a corrected
family reaches the suggestions after **Check for new kits** in the Kit Library,
without a new DrumPersona.

## Styles

89 styles in thirteen families; rock is grouped by era. Odd and compound meters
carry a beat grouping; everything else is 4/4 unless noted.

- **Rock 50s-60s** — Rockabilly, Surf Rock, Train Beat, 8th Rock (with a
  tambourine), Clave Tom Beat (the floor tom on the 3-2 clave), Psychedelic Toms
  (the ride in eighths, the toms rolling between the backbeats), Space Groove (slow,
  the backbeat on 3, the floor tom answering), Psych 6/8 (the floor tom rolling
  under the second half of the bar)
- **Rock 70s** — Basic Rock, Hard Rock, Punk, Ride Rock (the hand on the ride),
  Half-Time Rock (the backbeat on 3), Motorik (krautrock's driving, unchanging
  bar), Soft Rock 16ths (sixteenths on the hi-hat, a light kick), Glam Stomp (two
  kicks, then the snare doubled by claps, no hi-hat)
- **Rock 80s & New Wave** — Arena Rock, Post-Punk, Gloom Waltz (3/4), 80s Synth
  Pop (machine sixteenths, the clap with the snare on 2 and 4; best with Grid),
  Hardcore D-Beat (the snare on every off-beat eighth under the d-beat kick),
  Power Ballad 12/8 (3+3+3+3, a huge backbeat on the 4th and 10th eighths)
- **Rock 90s-today** — Grunge, Indie, Tribal Toms, Wash Ballad, Jangle Drive,
  Open-Hat Rush, Snare Bounce, Pop-Punk Two-Beat (kick on every beat, snare on
  every "and"), Post-Rock Build (the floor tom drives, Power brings the
  backbeat in). The Post-Punk styles of these two families use hit-position
  statistics from drum MIDI transcriptions (no note sequence is stored); all
  suggest Boris.
- **Blues & Roots** — Blues Shuffle, Blues Rock, Half-Time Shuffle,
  Ghost-Note Shuffle
- **Soul, Funk & Gospel** — Motown Backbeat, Neo-Soul, Soul Ballad (6/8),
  Modern Funk, New Orleans Second Line, Gospel Shout
- **Jazz & Fusion** — Jazz Swing, Bebop, Jazz Waltz (3/4), Fusion; with brushes: Brush Swing, Brush Ballad,
  Brush Waltz (3/4)
- **Latin & Brazilian** — Mambo, Songo, Bossa Nova, Bossa (brush), Samba
- **Caribbean & African** — Reggae, Rocksteady, Ska, Calypso, Afrobeat, Highlife
- **Electronic & Hip-Hop** — Disco, House, Techno, Breakbeat, Drum & Bass,
  Jungle, Boom Bap, Trap
- **Metal** — Modern Metal, Metal Blast Beat, Metal Gallop (one eighth then two
  sixteenths on the kick), Thrash Skank (kick and ride on the beat, the snare on
  every "and"), Groove Metal (half time, kick bursts in sixteenth pairs), Nu Metal (half
  time, a hip-hop kick off the beats), Stoner Doom (slow half time, the ride bell
  on the downbeat), Djent (a 3+3+3+3+4 kick cell against the bar)
- **Prog** — Odd 7/8 (2+2+3), Prog 5/4 (3+2), Prog 7/4 (4+3), Prog 9/8 (2+2+2+3),
  Math Rock (7/8, 3+2+2), Prog 5/8 (3+2), Prog 6/8 Pastoral (3+3, the ride on
  every eighth), Prog 11/8 (3+3+3+2), Cinematic Toms (low toms in ensemble, a
  half-time snare on 3, no cymbal in the groove)
- **Polyrhythms** — 3 Over 4 (4/4, the ride in half-note triplets over the four
  beats of the hi-hat foot), Triplet Half Time (4/4, quarter-note triplets over a
  backbeat on 3), 4 Over 3 (3/4, dotted eighths), Hemiola 6/8 (three quarter notes
  over two dotted quarters), Afro 12/8 Bell (the bell line, six quarter notes on the
  hi-hat foot over four dotted-quarter beats). Each suggests Vinnie or Terry; see
  `docs/POLYRHYTHMS.md`.

A family holds at least four styles: a sub-menu of one or two is clutter (a test
keeps it so). In the menu the family holding the current style is in bold.

### Patterns, options and swing

42 styles offer named **patterns** (a reggae's *One drop*, *Rockers*, *Steppers*; a
blues shuffle's *Lope*, *Driving*, *Walk*): the kick, snare and hi-hat of one
pattern play together, a part draws one and keeps it through its bars, or you pick
it in the Part setup tab. 21 offer **options**, off until a part turns them up: the
hi-hat's time on the floor tom or the ride, no hat on beats 1 and 3, open hats on the
off-beats, a clap for the snare. Reggae, Rocksteady, House, the Second Line, Blues Rock, Boom Bap and Neo-Soul carry
their own **swing**, applied at the song's tempo; a part may play it straight (Pocket
tab). Formats: `docs/ASSET_XML_FORMATS.md`.

Several use statistics from the Groove MIDI Dataset (see the manual's credits): Ride
Rock, Soft Rock 16ths and Half-Time Rock among them. Some take their skeleton from
public-domain drum patterns of Wikimedia Commons (the d-beat, the gallop, the
two-beat, the half-time rock beat). The rest are written from the genre's own
definition.

Each style suggests the drummers that suit it: a **★** leads their names in the
drummer menu, and the style's tooltip lists them. Nothing is picked for you.

### Velocity humanisation (per-lane velJitter / velProfile)

Every shipped style carries velocity humanisation on its lanes, applied by one
documented heuristic (a starting point to tune by ear). Two per-lane attributes (see `docs/ASSET_XML_FORMATS.md` for the
syntax):

- **velJitter** — random jitter width, by how irregular a human is on that
  voice: time-keeping hands (hats, ride, shakers) `0.25`, snare family `0.15`,
  kick `0.10`, everything else `0.15`.
- **velProfile** — a gentle accent on strong beats: downbeat `1.0`, other
  beat-group starts `0.95`, off cells `0.85`. Strong cells come from the beat
  grouping on odd meters, else from an even division of the bar.

This is a per-style default; the drummer's own `powerVary` (Feel) adds a second,
global layer of velocity variation on top at playback.

### Commutable kick motifs (lane variants)

Every style carries **variants**: named alternate patterns the engine switches
between (weighted; see `docs/ASSET_XML_FORMATS.md` for the `<Variant>` syntax). The
kick motifs are **public-domain genre knowledge** (four-on-the-floor, two-step,
tumbao, baião, half-time, ghost-note shuffle, one drop, etc.) authored to fit each
style's meter and cell grid. Each style keeps a base-like variant as the
heaviest-weighted option so it still sounds like itself; busier variants are
lighter-weighted. A style with named patterns (above) switches all its lanes together;
one without lets each lane draw its own.

Tom-led styles that already had a floor-tom lane (Surf Rock, Indie, Post-Punk)
also carry **tom lane variants** (gallop vs quarter-note vs continuous roll,
etc.) so the tom part itself switches bar to bar. On the drummer side, a
`TomPattern` may carry **AltPattern** motifs (e.g. Jerry's *Tom rolls* mood cascades
between a descending, rising and tribal tom line) — the persona sibling of lane
variants, for the multi-piece melodic tom line that cannot fit one lane.
