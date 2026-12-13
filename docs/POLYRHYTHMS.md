# Polyrhythms

This guide is for players who want rhythms that cross the beat. Nothing here is needed for
ordinary playing: the Polyrhythms styles sit in their own family of the style menu, and the
settings below are off until you turn them on.

## Two ideas

- **Polyrhythm**: two even pulses inside the same bar. *Three against four* is three even
  strokes in one limb while another limb plays the four beats; the two meet only on the
  downbeat.
- **Polymeter**: a figure whose length is not the bar's. A three-beat kick figure over a
  4/4 bar starts one beat earlier in every bar and lines up with the bar line again after
  three bars.

## What your DAW can and cannot do

- **One meter at a time.** A project has one tempo and one time-signature track. Two tracks
  in two meters at once is not something a DAW timeline holds; the usual workaround is a
  loop of an odd length (three beats looping under a 4/4 song).
- **Playing a polyrhythm is never the problem**: it is only notes. *Writing* one by hand
  depends on the editor's grid. Triplets are offered almost everywhere; fives and sevens
  only where the grid accepts any division (REAPER's does).
- DrumPersona follows the meter the DAW reports, and its `.mid` export keeps that meter.
  So everything below happens **inside** the host's bar: the bar line, the loop and the fill
  that ends a part stay where the DAW puts them.

## What DrumPersona offers

### The Polyrhythms styles

Ready-made grooves, each with a fixed ratio between two limbs:

| Style | Meter | The ratio |
|-------|-------|-----------|
| 3 Over 4 | 4/4 (triplet grid) | the ride in three half-note triplets, the hi-hat foot on the four beats |
| Triplet Half Time | 4/4 (triplet grid) | the ride in six quarter-note triplets over a backbeat on 3 |
| 4 Over 3 | 3/4 | the ride in four dotted eighths, the hi-hat foot on the three beats |
| Hemiola 6/8 | 6/8 | the ride in three quarter notes over the two dotted-quarter beats of the kick |
| Afro 12/8 Bell | 12/8 | the bell line, and six quarter notes on the hi-hat foot over four dotted-quarter beats |

The triplet-grid styles set the song's grid (one grid per song): a part can override the
style only with another triplet-grid style.

### Phrase over the bar, by limb

In the **Part setup** tab, *Phrase over the bar* runs the groove in another meter across the
host's bars (polymeter). The box under it picks the limbs that play the phrase:

- *All limbs*: the whole groove.
- *Feet only*: for example a 3/4 kick under 4/4 hands.
- *Hands only*: the hands cross while the feet keep the bar.

The phrase starts again on the part's first bar and on the bar after a fill, so a fill never
lands in the middle of the figure.

### The drummers who play it naturally

Every Polyrhythms style suggests one of these two; a **★** marks them in the drummer menu.

- **Terry** builds. His mood *Ostinato* plays the feet in 3/4 across the bars (polymeter),
  over his four-bar cycles and tom melodies.
- **Vinnie** improvises. His mood *Cross* puts the time hand on even strokes against the
  beat (polyrhythm): six strokes a bar, quarter-note triplets on a triplet grid. On a
  sixteenth grid, where a bar does not split in six, he plays dotted eighths from each
  bar line instead.

Elvin and Manu also suit several of these styles (the triplet feel, the 12/8 bell).

## Limits

- A style's ratio is written for its own meter. In another host meter the style is re-laid
  on that meter's beats, so its groove survives but the exact ratio may not.
- Five against four, or any ratio that needs a grid of fives, is not offered: the grid is
  one per song and the shipped grids are straight sixteenths or triplets.
- *Cross* changes the time hand only; the kick, the snare and the fills keep the meter.
