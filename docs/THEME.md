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
- [The Metal material](#the-metal-material)
- [Colour syntax](#colour-syntax)
- [Writing a readable theme](#writing-a-readable-theme)

## Built-in themes

Five themes come with the plug-in. A theme is a **palette** and a **material**:
the picker shows both, as "name - material".

| Theme | Material | Look |
|---|---|---|
| Dark - Simple | Simple | Flat, slate blue-grey. The default. |
| Light - Simple | Simple | Flat, pale. |
| Graphite - Metal | Metal | Dark brushed graphite, blue value rings. |
| Aluminum - Metal | Metal | Light brushed aluminium, blue value rings. |
| Cyber Analog - Metal | Metal | Dark brown metal, orange glow on everything lit. |

**Simple** is flat: plain colours, the lightest to draw and the simplest to read.
**Metal** draws the controls as if machined (see [The Metal material](#the-metal-material)).
Both are drawn by the plug-in itself: no image is needed, so a theme file stays
a few lines of text and the window scales cleanly at any size.

The built-in names are reserved: a file using one of them is skipped. To make
your own, copy the example below and give it another `name`.

## Where themes live

The plug-in creates its data folder on first launch: macOS
`~/Library/Application Support/DrumPersona/`, Windows `%LOCALAPPDATA%\DrumPersona\`, Linux
`~/.local/share/DrumPersona/` (the whole list is in [`FILES_AND_REMOVAL.md`](FILES_AND_REMOVAL.md)).

```
DrumPersona/
  themes/            <- drop your *.xml themes here
  user/
    styles/ personas/ kits/ bridges/
  README.md
```

Every `*.xml` in `themes/` whose root element is `<ThemeDef>` becomes a theme.
The theme's **`name`** attribute is what appears in Prefs. Reopen the plug-in
window after adding or editing a file. A theme file bigger than 1 MiB is not
read.

## Choosing a theme

**Prefs... > Theme** lists the five built-in themes, then your own
alphabetically, each as "name - material". The stored choice is the plain name.
OK re-themes the window at once; the choice is kept for all your projects or
only in this one, like the other preferences.

## Format

A theme is a single `<ThemeDef>` element. Every field is optional: an unset
field falls back to the built-in dark default, so a partial theme only overrides
what it names. Surfaces/accent/text are attributes; per-section tints are
`<SectionColor>` children. A file without `style` is a Simple theme, so a theme
written before the Metal material existed keeps its flat look.

```xml
<ThemeDef schemaVersion="1" name="My Theme" light="false"
          windowBg="#0f172a" panelBg="#1e293b" text="#f8fafc"
          widgetBg="#334155" widgetHovered="#475569" widgetActive="#64748b"
          padColor="#c98a52" padColorOn="#ffb066" accent="#3b82f6"
          defaultPartColor="#4a4a55" fontSize="14.0">
  <SectionColor kind="Intro"     color="#2f9c9c"/>
  <SectionColor kind="Verse"     color="#55915f"/>
  <SectionColor kind="Chorus"    color="#b05f88"/>
  <!-- Intro Verse PreChorus Chorus Bridge Outro DrumSolo Breakdown Interlude Transition StopTime Generic -->
</ThemeDef>
```

For the Metal material, add two attributes to the same element:

```xml
<ThemeDef schemaVersion="1" name="My Metal" style="Metal" glow="#ff7a1a"
          accent="#ff7a1a" windowBg="#1a1210" panelBg="#2a1d17" text="#f2e3d3"
          widgetBg="#3b2a21" widgetHovered="#4b362a" widgetActive="#7a5640"/>
```

## Fields and defaults

| Attribute | Meaning | Default |
|---|---|---|
| `name` | Label in Prefs > Theme (the built-in names are reserved) | `Dark` |
| `light` | `true` for a light theme: the section tints default to the light set, and a Metal theme's value wells are drawn only a little darker than the card instead of nearly black | `false` |
| `style` | The material: `Simple` (flat) or `Metal`. Anything else reads as `Simple` | `Simple` |
| `glow` | Metal only: the colour of the halo round the dials' value ring, a lit switch, and the lit letter and dot of the folded Parts bar | none (no halo on the ring; the accent on a switch) |
| `windowBg` | Whole plug-in surface | `#0f172a` (slate-900) |
| `panelBg` | Menus, combos, tooltips, and the plate under the part tabs | `#1e293b` (slate-800) |
| `text` | Primary text | `#f8fafc` (slate-50) |
| `widgetBg` | Button/row background at rest; the body of a Metal dial | `#334155` (slate-700) |
| `widgetHovered` | (reserved) hovered widget | `#475569` (slate-600) |
| `widgetActive` | Borders / pressed widget; the empty part of a dial's ring | `#64748b` (slate-500) |
| `accent` | Playing-row highlight, lit pad, selection, the dials' value ring, the lit letter and repeat dot of the folded Parts bar | `#3b82f6` (blue-500) |
| `defaultPartColor` | Section tint when a kind has no `<SectionColor>` | `#4a4a55` |
| `padColor` | Pad background at rest (a Metal mixer card is this colour, a little paler) | falls back to `widgetBg` |
| `padColorOn` | Pad background when lit/struck | falls back to `accent` |
| `hitLight` | The light left of a pad's name in the mixer, lit on each hit | `#22c55e` (green-500) |
| `globalBg`, `partsBg`, `padsBg` | The card behind the Global controls, Parts and Pads sections | between `windowBg` and `panelBg`; `partsBg` nearer `panelBg`, so Parts stands apart |
| `fontSize` | Base UI font size (points) | `14.0` |

`<SectionColor kind="..." color="#RRGGBB"/>` sets the per-type row tint. Valid
`kind` values: `Intro`, `Verse`, `PreChorus`, `Chorus`, `Bridge`, `Outro`,
`DrumSolo`, `Breakdown`, `Interlude`, `Transition`, `StopTime`, `Generic`.

## The Metal material

`style="Metal"` changes how things are drawn, not where they are. Your colours
are the palette; the material adds light and grain on top of them.

| Part | Simple | Metal |
|---|---|---|
| The three section cards | A flat rounded card | Brushed: a fine horizontal grain, a light edge on top, a dark one below |
| The plate under the part tabs, the pads and the mixer cards | Flat | Brushed at 45 degrees, rising to the right ("/") |
| Dials | A flat ring and thumb | A bevelled body of turned metal (fine rings, a fixed sheen), a pointer, and the value ring; with `glow`, a halo on the ring |
| The numbers under the dials | Plain | An inset well |
| Part tabs | Tabs side by side | Tabs apart, round at the top, the front one joined to its plate (this is true of every theme) |
| Section fold arrows | A flat arrow | A small raised plate with the arrow engraved |
| Switches | A track and a knob | The same, and a lit switch glows |

What the material does **not** do:

- It never puts texture under text. Every word stays on a flat colour, so the
  contrast you get from your `text` and surface colours is the contrast you see.
  The grain is a few percent of brightness, seeded: the same on every paint and
  every machine.
- It does not need your colours to be metallic. `Graphite`, `Aluminum` and
  `Cyber Analog` are a palette each; any palette works with the material.
- It does not change layout or sizes, so a Metal window has the same room as a
  Simple one.

## Colour syntax

`#RRGGBB` or `#RRGGBBAA` (the `#` is optional). A malformed colour falls back to
the field's default rather than failing the whole theme.

## Writing a readable theme

The built-in themes are checked by tests that measure the pixels, not only the
colours. Do the same by eye for your own:

- `text` against `windowBg`, `panelBg`, `widgetBg` and each card colour: at
  least **4.5 : 1** (WCAG 2.x, normal text).
- `accent` against `panelBg`: at least **3 : 1**, since the value ring and the
  lit letter of the folded Parts bar are made of it.
- A **light** Metal theme: set `light="true"`, otherwise the value wells are
  drawn nearly black and the dark numbers on them cannot be read.
- Give `partsBg` a different colour from `globalBg`, so the Parts card stands
  apart. Leave both unset to get that from `windowBg` and `panelBg`.
