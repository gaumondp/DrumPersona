# Theme

How to change the look of the DrumPersona plug-in: pick one of the built-in
themes, or hand-edit a theme file of your own. There is **no theme editor
inside the plug-in** in v1 — you write an XML file, the plug-in reads it when
the window opens, and you pick the active one in **Prefs... > Theme**.

## Contents

- [Built-in themes](#built-in-themes)
- [Where themes live](#where-themes-live)
- [Choosing a theme](#choosing-a-theme)
- [Format](#format)
- [Fields and defaults](#fields-and-defaults)
- [What every theme draws](#what-every-theme-draws)
- [Textures](#textures)
- [Colour syntax](#colour-syntax)
- [Writing a readable theme](#writing-a-readable-theme)

## Built-in themes

Seven themes come with the plug-in: three colours, then the same three with a
texture on the frame.

| Theme | Look |
|---|---|
| Green | A dark, flat console with a green accent. The default. |
| Amber | The same, in amber. |
| Blue | The same, in blue. |
| Marble Green | Green, with the marble (worn, streaked) texture on the frame. |
| Marble Blue | Blue, with the marble texture. |
| Marble Amber | Amber, with the marble texture. |
| Marble Blue 45 | Marble Blue with the streaks turned 45 degrees (`angle="45"`). |

In every theme the accent is the one colour of everything lit, on the drums and on
the percussion alike (the percussion column is told apart by its frame). The
**frame** is the window sheet: the header, the margins and the gaps between the
cards. In the Marble themes the texture is on the frame only; the cards, the
panels and the controls stay flat on top of it.

The built-in names are reserved: a file using one of them is skipped. To make
your own, copy the example below and give it another `name`.

## Where themes live

The plug-in creates its data folder on first launch: macOS
`~/Library/Application Support/DrumPersona/`, Windows `%LOCALAPPDATA%\DrumPersona\`, Linux
`~/.local/share/DrumPersona/` (the whole list is in [`FILES_AND_REMOVAL.md`](FILES_AND_REMOVAL.md)).

```
DrumPersona/
  themes/            <- drop your *.xml themes here
    surfaces/        <- and your texture pictures (png or jpg) here
  user/
    styles/ personas/ kits/ bridges/
  README.md
```

Every `*.xml` in `themes/` whose root element is `<ThemeDef>` becomes a theme.
The theme's **`name`** attribute is what appears in Prefs. Reopen the plug-in
window after adding or editing a file. A theme file bigger than 1 MiB is not
read.

## Choosing a theme

**Prefs... > Theme** lists the seven built-in themes, then your own
alphabetically, each by its name.
OK re-themes the window at once; the choice is kept for all your projects or
only in this one, like the other preferences.

## Format

A theme is a single `<ThemeDef>` element. Every field is optional: an unset
field falls back to the Green theme's, so a partial theme only overrides what it
names. Surfaces, accent and text are attributes; per-section tints are
`<SectionColor>` children and textures are `<Surface>` children.

```xml
<ThemeDef schemaVersion="1" name="My Theme"
          windowBg="#17181b" panelBg="#25282c" text="#cfd3d8"
          widgetBg="#121416" widgetHovered="#23272b" widgetActive="#3a3f46"
          padColor="#c98a52" padColorOn="#ffb066" accent="#e8732a"
          percussionAccent="#e8732a" glow="#ffb066"
          defaultPartColor="#4a4a55" fontSize="14.0">
  <SectionColor kind="Intro"     color="#2f9c9c"/>
  <SectionColor kind="Verse"     color="#55915f"/>
  <SectionColor kind="Chorus"    color="#b05f88"/>
  <!-- Intro Verse PreChorus Chorus Bridge Outro DrumSolo Breakdown Interlude Transition StopTime Generic -->
</ThemeDef>
```

## Fields and defaults

| Attribute | Meaning | Default |
|---|---|---|
| `name` | Label in Prefs > Theme (the built-in names are reserved) | `Green` |
| `glow` | The colour of the numbers under the dials, and of the halo round the dials' value ring, a lit switch, and the lit letter and dot of the folded Parts bar | none: the numbers take the accent, and there is no halo |
| `windowBg` | Whole plug-in surface | `#17181b` |
| `panelBg` | Menus, combos, tooltips, and the plate under the part tabs | `#25282c` |
| `text` | Primary text | `#cfd3d8` |
| `widgetBg` | Button/row background at rest | `#121416` |
| `widgetHovered` | (reserved) hovered widget | `#23272b` |
| `widgetActive` | Borders / pressed widget; the empty part of a dial's ring | `#3a3f46` |
| `accent` | Playing-row highlight, lit pad, selection, the dials' value ring, Mute and Solo when on, the song tools, the scroll bars, the lit letter and repeat dot of the folded Parts bar | `#35d07f` |
| `percussionAccent` | The percussion layer's colour (its column, dials, dock) | the accent's hue turned a third of the way round, so the two layers tell apart |
| `defaultPartColor` | Section tint when a kind has no `<SectionColor>` | `#4a4a55` |
| `padColor` | Pad background at rest (a mixer card is this colour, a little paler) | falls back to `widgetBg` |
| `padColorOn` | Pad background when lit/struck | falls back to `accent` |
| `hitLight` | The light left of a pad's name in the mixer, lit on each hit | `#22c55e` (green-500) |
| `globalBg`, `partsBg`, `padsBg` | The card behind the Global controls, Parts and Pads sections | between `windowBg` and `panelBg`; `partsBg` nearer `panelBg`, so Parts stands apart |
| `shade` | How strongly the edges of the cards, panels, pads and plates are shaded (light along the top, dark along the bottom and the right), 0 to 1 | `0.4` |
| `textureCards` | `true`: the cards, panels and plates carry the textures too. `false`: only the frame round them (the window sheet, header and gaps) is textured; the cards stay one flat colour | `true` |
| `fontSize` | Base UI font size (points) | `14.0` |

`<Surface id="..." strength="0.7"/>` names a texture (see [Textures](#textures)); a theme
takes up to two, the first laid down first. `strength`, 0 to 1, is how much of the
texture shows (default `0.8`).

`<SectionColor kind="..." color="#RRGGBB"/>` sets the per-type row tint. Valid
`kind` values: `Intro`, `Verse`, `PreChorus`, `Chorus`, `Bridge`, `Outro`,
`DrumSolo`, `Breakdown`, `Interlude`, `Transition`, `StopTime`, `Generic`. A file
that names none gets the built-in set.

## What every theme draws

The look is drawn by the plug-in itself, so a theme file stays a few lines of text
and the window scales cleanly at any size. Your colours are the palette; the plug-in
adds light and relief to the controls. This is true of every theme, yours included.

- **Dials.** A value ring round a silver knob turned from one piece of metal (fine
  rings, a fixed sheen), a pointer, and a shadow on the plate under the knob. With
  `glow`, a halo on the ring.
- **The numbers under the dials** sit on a near-black display, in the `glow` colour.
- **Section titles** (Global controls, Parts) are on a plate in relief.
- **Cards and panels** are raised: their edges are shaded by `shade`.
- **Fold arrows** are a small raised plate with the arrow engraved.
- **Part tabs** are apart, round at the top, the front one joined to its plate.
- **Switches** are a track and a knob; a lit switch glows.

It does not change layout or sizes.

## Textures

A texture gives the surfaces of the window (the background, the header, and, with
`textureCards="true"`, the cards, the panels, the pads and the plates) a material
look, and one picture serves **every colour**: the picture is only light and
shade, and the theme's own colour shows through it.

- **Naming one.** `<Surface id="surface-imperfections" strength="0.65" angle="0"/>`
  inside the `<ThemeDef>`; up to two, laid one over the other. `id` is the picture's
  file name without its extension. `strength` is 0 to 1 (default 0.8). `angle` turns
  the picture, in degrees (default 0). Add `shade="0.6"` to the `<ThemeDef>` for
  stronger shaded edges.
- **Shipped.** `surface-imperfections` (worn, streaked): the texture of the Marble
  themes.
- **Your own.** Put a `.png`, `.jpg` or `.jpeg` in the `surfaces` folder inside
  `themes/` (see [Where themes live](#where-themes-live)); its file name is its `id`.
  A file named like a shipped one replaces it. Reopen the plug-in window after
  adding or changing a picture.
- **What picture.** Grey (colour is ignored: only the brightness counts), **square**,
  **tileable** (its left edge continues its right edge, its top its bottom), from 64
  to 2048 pixels a side, at most 4 MB. 1024 pixels is sharp on a high-density screen
  (it is laid down 512 points wide). A picture that does not fit is ignored and the
  surface stays flat; a bad theme never stops the plug-in.
- **Where to find them.** The *Displacement* and *Roughness* maps of the free
  materials on [ambientCG](https://ambientcg.com) are made for this: grey, square and
  tileable, under the CC0 licence (free for any use, no credit needed). The shipped
  texture comes from there (see `ATTRIBUTION.md`).
- **How it works.** The picture's average is taken as "no change": pixels lighter than
  it lighten the colour under them, darker ones darken it. So the average colour of
  a surface is the colour you gave it, and the picture's contrast adds on top. A picture
  of strong scratches on a dark surface will pass a bright line through the text: keep
  `strength` low enough that your `text` colour still reads (the checks below).
- **Never under the controls.** The texture is the background only; menus, boxes,
  buttons and dials are drawn on top of it.

## Colour syntax

`#RRGGBB` or `#RRGGBBAA` (the `#` is optional). A malformed colour falls back to
the field's default rather than failing the whole theme.

## Writing a readable theme

The built-in themes are checked by tests that measure the pixels, not only the
colours. Do the same by eye for your own:

- `text` against `windowBg`, `panelBg`, `widgetBg` and each card colour: at
  least **4.5 : 1** (WCAG 2.x, normal text).
- `glow` (or `accent` when there is no `glow`) against the near-black display: at
  least **4.5 : 1**, since the numbers under the dials are made of it.
- With a texture: the shipped themes are tested so that at least 99 % of the pixels
  of every surface keep 4.5 : 1 with the `text` colour. For your own texture, look at
  the busiest surface and lower `strength` until the words read.
- `accent` against `panelBg`: at least **3 : 1**, since the value ring and the
  lit letter of the folded Parts bar are made of it.
- The plug-in draws every theme on dark displays and silver knobs, so a **dark**
  palette is the one that reads: a light one is not supported.
- Give `partsBg` a different colour from `globalBg`, so the Parts card stands
  apart. Leave both unset to get that from `windowBg` and `panelBg`.
