#!/usr/bin/env python3
"""Make every logo and icon of DrumPersona from the one source drawing.

    branding/source/logo-v1.jpeg   the source: dark line art on a light background (1024 x 1024)

and writes, all derived, nothing edited by hand:

    src/plugin/Resources/logo_mark.png     the header logo of the plug-in: white on alpha, drawn in
                                           the theme's text colour; no background, no margin
    docs/images/logo.png, logo-dark.png    the README logo, dark ink and white ink (GitHub's dark mode)
    branding/icon-1024.png                 the icon tile for Windows and Linux (fills its square)
    branding/icon-mac-1024.png             the icon tile for macOS (the Apple grid: 824 px body, margin)
    branding/DrumPersona.icns              the macOS icon (from the Apple tiles, with iconutil)
    branding/DrumPersona.ico               the Windows icon: 16 24 32 48 64 128 256, PNG inside
    branding/linux/hicolor/NxN/apps/drumpersona.png   the freedesktop icon theme sizes

Needs Pillow (pip install pillow); the .icns step needs macOS (iconutil), and is skipped elsewhere
(the committed file stays as it is).

    python3 tools/make_brand_assets.py          from the repository root
"""
import io
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "branding/source/logo-v1.jpeg"

TILE = (15, 23, 42)  # the dark theme's window colour: the icon reads on a light or a dark desktop
WHITE = (255, 255, 255)
LINUX_SIZES = (16, 22, 24, 32, 48, 64, 128, 256, 512)
ICO_SIZES = (16, 24, 32, 48, 64, 128, 256)
SUPERSAMPLE = 4


def ink_alpha(source):
    """The drawing as an alpha mask (255 where the ink is) and the ink's own colour."""
    rgb = source.convert("RGB")
    grey = rgb.convert("L")
    pixels = sorted(grey.getdata())
    background = pixels[len(pixels) // 2]  # the page: most of the picture
    darkest = pixels[int(len(pixels) * 0.002)]
    solid, clear = darkest + 40, background - 12  # fully inked at or below `solid`, bare at or above `clear`
    lut = [max(0, min(255, round(255 * (clear - v) / (clear - solid)))) for v in range(256)]
    alpha = grey.point(lut)
    inked = [p for p, g in zip(rgb.getdata(), grey.getdata()) if g <= darkest + 12]
    colour = tuple(round(sum(p[i] for p in inked) / len(inked)) for i in range(3))
    return alpha, colour


def crop_tight(alpha, margin=0.02):
    """The mask cut to its drawing, with a small even margin (so it never touches the edge)."""
    box = alpha.point(lambda v: 255 if v > 20 else 0).getbbox()
    pad = round(max(box[2] - box[0], box[3] - box[1]) * margin)
    return alpha.crop((box[0] - pad, box[1] - pad, box[2] + pad, box[3] + pad))


def coloured(alpha, colour, width=None, height=None):
    """An RGBA picture of one colour with the given mask, resized with the mask alone (no halo)."""
    if width is None:
        width = round(alpha.width * height / alpha.height)
    if height is None:
        height = round(alpha.height * width / alpha.width)
    mask = alpha.resize((width, height), Image.Resampling.LANCZOS)
    out = Image.new("RGBA", (width, height), colour + (0,))
    out.putalpha(mask)
    return out


def tile(alpha, size, body, radius, mark):
    """An icon: a rounded square of `body` x `size` with the white logo `mark` x its width, centred.

    Drawn at four times the size and brought down, so the corners are smooth."""
    big = size * SUPERSAMPLE
    canvas = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    side = round(big * body)
    left = (big - side) // 2
    ImageDraw.Draw(canvas).rounded_rectangle(
        (left, left, left + side - 1, left + side - 1), radius=round(side * radius), fill=TILE + (255,))
    logo = coloured(alpha, WHITE, width=round(side * mark))
    canvas.alpha_composite(logo, ((big - logo.width) // 2, (big - logo.height) // 2))
    return canvas.resize((size, size), Image.Resampling.LANCZOS)


def generic_tile(alpha, size):
    """Windows and Linux: the tile fills the square; the logo is larger on the small sizes."""
    return tile(alpha, size, 0.96, 0.22, 0.74 if size <= 32 else 0.62)


def mac_tile(alpha, size):
    """macOS: the Apple icon grid, 824 of 1024 for the body, corner radius 22.4 %."""
    return tile(alpha, size, 824 / 1024, 0.2237, 0.70 if size <= 32 else 0.60)


def png_bytes(image):
    out = io.BytesIO()
    image.save(out, "PNG", optimize=True)
    return out.getvalue()


def write_ico(path, images):
    """A Windows icon holding one PNG per size (supported since Vista; 256 is stored as 0)."""
    blobs = [(img.width, png_bytes(img)) for img in images]
    header = struct.pack("<HHH", 0, 1, len(blobs))
    offset = 6 + 16 * len(blobs)
    entries = b""
    for width, blob in blobs:
        entries += struct.pack("<BBBBHHII", width % 256, width % 256, 0, 0, 1, 32, len(blob), offset)
        offset += len(blob)
    path.write_bytes(header + entries + b"".join(blob for _, blob in blobs))


def write_icns(path, alpha):
    """The .icns, through Apple's own tool: an iconset of the ten sizes."""
    if sys.platform != "darwin" or shutil.which("iconutil") is None:
        print("  skipped DrumPersona.icns (needs macOS iconutil); the committed file is kept")
        return
    with tempfile.TemporaryDirectory() as tmp:
        iconset = Path(tmp) / "DrumPersona.iconset"
        iconset.mkdir()
        for base in (16, 32, 128, 256, 512):
            for scale, suffix in ((1, ""), (2, "@2x")):
                (iconset / f"icon_{base}x{base}{suffix}.png").write_bytes(png_bytes(mac_tile(alpha, base * scale)))
        subprocess.run(["iconutil", "-c", "icns", str(iconset), "-o", str(path)], check=True)


def main():
    if not SOURCE.is_file():
        sys.exit(f"missing {SOURCE.relative_to(ROOT)}")
    alpha, ink = ink_alpha(Image.open(SOURCE))
    alpha = crop_tight(alpha)
    print(f"logo: {alpha.width} x {alpha.height} px drawing, ink colour {ink}")

    def save(image, relative):
        target = ROOT / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(png_bytes(image))
        print(f"  {relative}  {image.width} x {image.height}")

    save(coloured(alpha, WHITE, height=192), "src/plugin/Resources/logo_mark.png")
    save(coloured(alpha, ink, width=600), "docs/images/logo.png")
    save(coloured(alpha, WHITE, width=600), "docs/images/logo-dark.png")
    save(generic_tile(alpha, 1024), "branding/icon-1024.png")
    save(mac_tile(alpha, 1024), "branding/icon-mac-1024.png")
    for n in LINUX_SIZES:
        save(generic_tile(alpha, n), f"branding/linux/hicolor/{n}x{n}/apps/drumpersona.png")
    write_ico(ROOT / "branding/DrumPersona.ico", [generic_tile(alpha, n) for n in ICO_SIZES])
    print("  branding/DrumPersona.ico")
    write_icns(ROOT / "branding/DrumPersona.icns", alpha)
    print("  branding/DrumPersona.icns")


if __name__ == "__main__":
    main()
