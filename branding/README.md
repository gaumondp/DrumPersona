# Branding

The logo and the icons of DrumPersona. One source drawing, everything else made from it.

| File | What it is | Used by |
|---|---|---|
| `source/logo-v1.jpeg` | The source: dark line art on a light background. | `tools/make_brand_assets.py` |
| `icon-mac-1024.png` | The icon tile on Apple's grid (824 px body, a margin round it). | The macOS bundles (VST3, AU), through JUCE |
| `icon-1024.png` | The icon tile that fills its square. | The Windows VST3 folder and the Windows installer, through JUCE |
| `DrumPersona.icns` | The macOS icon, ten sizes (16 to 1024). | The CLAP bundle on macOS, the macOS installer |
| `DrumPersona.ico` | The Windows icon: 16, 24, 32, 48, 64, 128 and 256 px. | The Windows installer and its uninstaller |
| `linux/hicolor/NxN/apps/drumpersona.png` | The freedesktop icon sizes (16 to 512 px). | The Linux archive, when a launcher needs one |
| `../src/plugin/Resources/logo_mark.png` | The header logo: white on alpha, no background, no margin. The plug-in draws it in the theme's text colour. | The plug-in window |
| `../docs/images/logo.png`, `logo-dark.png` | The logo for the README, dark ink and white ink (GitHub's dark mode). | `README.md` |

Where the drawing comes from: `../ATTRIBUTION.md`, section "Logo".

The icon is a dark tile (the colour of the Dark theme) with the white logo: it reads on a light or
a dark desktop. The small sizes (32 px and under) use a larger logo in the tile.

## Changing the logo

1. Replace `source/logo-v1.jpeg` (dark ink on a light, even background; 1024 px or more).
2. `python3 tools/make_brand_assets.py` (needs Pillow; the `.icns` needs macOS).
3. `python3 tools/brand_lint.py .` and a build: the tests check the header logo.

Never edit a generated file by hand: the next run replaces it.
