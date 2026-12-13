#!/usr/bin/env python3
"""Brand assets lint: the logo and the icons are all there, well formed, and the old ones are gone.

What it checks (standard library only):
  - the source logo and the files made from it (tools/make_brand_assets.py) exist;
  - the icon masters are 1024 x 1024 PNGs with transparent corners (a tile, not a square);
  - the .ico carries the sizes Windows asks for, the .icns is an Apple icon, the Linux set has
    the hicolor sizes;
  - the logos of the README and of the plug-in header are transparent PNGs (no background, and
    no wide empty margin: the drawing fills the picture);
  - the old logos are gone, and the README only points at files that exist.

Usage:
    python3 tools/brand_lint.py [root]      exits non-zero on a finding
    python3 tools/brand_lint.py --self-test runs the lint's own checks
"""
import re
import struct
import sys
import zlib
from pathlib import Path

LINUX_SIZES = (16, 22, 24, 32, 48, 64, 128, 256, 512)
ICO_SIZES = {16, 24, 32, 48, 64, 128, 256}

REQUIRED = [
    "branding/README.md",
    "branding/source/logo-v1.jpeg",
    "branding/icon-1024.png",
    "branding/icon-mac-1024.png",
    "branding/DrumPersona.ico",
    "branding/DrumPersona.icns",
    "docs/images/logo.png",
    "docs/images/logo-dark.png",
    "src/plugin/Resources/logo_mark.png",
] + [f"branding/linux/hicolor/{n}x{n}/apps/drumpersona.png" for n in LINUX_SIZES]

# The first logos, replaced by the current one.
GONE = ["docs/images/logo.jpeg", "docs/images/logo-250px.jpeg", "docs/images/logo-v1.jpeg"]


def read_png(path):
    """Decode an 8-bit PNG (gray, gray+alpha, RGB or RGBA).

    Returns (width, height, channels, rows) where each row is a bytes object."""
    data = Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos, idat, header = 8, b"", None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
    width, height, depth, color, _, _, interlace = header
    channels = {0: 1, 2: 3, 4: 2, 6: 4}.get(color)
    if depth != 8 or channels is None or interlace:
        raise ValueError(f"unsupported PNG (depth {depth}, colour type {color}, interlace {interlace})")
    raw, stride, rows, prev = zlib.decompress(idat), width * channels, [], bytes(width * channels)
    for y in range(height):
        kind, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b = prev[i]
            c = prev[i - channels] if i >= channels else 0
            if kind == 1:
                line[i] = (line[i] + a) & 255
            elif kind == 2:
                line[i] = (line[i] + b) & 255
            elif kind == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line))
        prev = bytes(line)
    return width, height, channels, rows


def alpha_at(png, x, y):
    width, height, channels, rows = png
    return rows[y][x * channels + channels - 1] if channels in (2, 4) else 255


def alpha_bbox(png, threshold=16):
    """The box (x0, y0, x1, y1) of the pixels more opaque than the threshold, or None."""
    width, height, channels, rows = png
    xs, ys = [], []
    for y in range(height):
        for x in range(width):
            if alpha_at(png, x, y) > threshold:
                xs.append(x)
                ys.append(y)
    return (min(xs), min(ys), max(xs), max(ys)) if xs else None


def check_icon_master(root, name, findings):
    png = read_png(root / name)
    if (png[0], png[1]) != (1024, 1024):
        findings.append(f"{name}: {png[0]}x{png[1]}, expected 1024x1024")
    if png[2] != 4:
        findings.append(f"{name}: needs an alpha channel")
        return
    for x, y in ((0, 0), (1023, 0), (0, 1023), (1023, 1023)):
        if alpha_at(png, x, y) != 0:
            findings.append(f"{name}: the corner ({x}, {y}) is not transparent (an icon is a tile)")
    if alpha_at(png, 512, 512) < 250:
        findings.append(f"{name}: the centre is not opaque")


def check_logo(root, name, findings, min_fill=0.94):
    png = read_png(root / name)
    if png[2] != 4:
        findings.append(f"{name}: needs an alpha channel (no background)")
        return
    for x, y in ((0, 0), (png[0] - 1, 0), (0, png[1] - 1), (png[0] - 1, png[1] - 1)):
        if alpha_at(png, x, y) != 0:
            findings.append(f"{name}: the corner ({x}, {y}) is not transparent (a background is left)")
    box = alpha_bbox(png)
    if box is None:
        findings.append(f"{name}: empty")
        return
    fill_w, fill_h = (box[2] - box[0] + 1) / png[0], (box[3] - box[1] + 1) / png[1]
    if fill_w < min_fill or fill_h < min_fill:
        findings.append(f"{name}: wide empty margin (the drawing fills {fill_w:.0%} x {fill_h:.0%}, "
                        f"at least {min_fill:.0%} expected)")


def check_ico(root, findings):
    data = (root / "branding/DrumPersona.ico").read_bytes()
    reserved, kind, count = struct.unpack("<HHH", data[:6])
    if (reserved, kind) != (0, 1):
        findings.append("branding/DrumPersona.ico: not an ICO file")
        return
    sizes = set()
    for i in range(count):
        w, h = data[6 + 16 * i], data[7 + 16 * i]
        sizes.add(256 if w == 0 else w)
    missing = ICO_SIZES - sizes
    if missing:
        findings.append(f"branding/DrumPersona.ico: missing sizes {sorted(missing)}")


def check_icns(root, findings):
    data = (root / "branding/DrumPersona.icns").read_bytes()
    if data[:4] != b"icns" or struct.unpack(">I", data[4:8])[0] != len(data):
        findings.append("branding/DrumPersona.icns: not an Apple icon")
    elif len(data) < 20000:
        findings.append("branding/DrumPersona.icns: too small to hold the 1024 px version")


def lint(root):
    root = Path(root)
    findings = []
    for name in REQUIRED:
        if not (root / name).is_file():
            findings.append(f"missing: {name}")
    for name in GONE:
        if (root / name).exists():
            findings.append(f"the old logo is still there: {name}")
    if findings:
        return findings
    for name in ("branding/icon-1024.png", "branding/icon-mac-1024.png"):
        check_icon_master(root, name, findings)
    for name in ("docs/images/logo.png", "docs/images/logo-dark.png", "src/plugin/Resources/logo_mark.png"):
        check_logo(root, name, findings)
    for n in LINUX_SIZES:
        png = read_png(root / f"branding/linux/hicolor/{n}x{n}/apps/drumpersona.png")
        if (png[0], png[1]) != (n, n):
            findings.append(f"branding/linux/hicolor/{n}x{n}: is {png[0]}x{png[1]}")
    check_ico(root, findings)
    check_icns(root, findings)
    readme = (root / "README.md").read_text(encoding="utf-8")
    for ref in re.findall(r'(?:src|srcset)="(docs/images/[^"]+)"', readme):
        if not (root / ref).is_file():
            findings.append(f"README.md points at a missing file: {ref}")
    if "docs/images/logo.png" not in readme:
        findings.append("README.md does not show the logo")
    return findings


def self_test():
    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        findings = lint(Path(tmp))
        assert any(f.startswith("missing: branding/DrumPersona.ico") for f in findings), findings
    # A 4 x 4 RGBA PNG with a transparent corner decodes, and its box is found.
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rows = b"".join(b"\x00" + bytes(([0, 0, 0, 0] if (x, y) == (0, 0) else [255, 255, 255, 255])[i] for x in range(4) for i in range(4)) for y in range(4))
    blob = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 4, 4, 8, 6, 0, 0, 0)) \
        + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")
    with tempfile.NamedTemporaryFile(suffix=".png") as f:
        f.write(blob)
        f.flush()
        png = read_png(f.name)
    assert (png[0], png[1], png[2]) == (4, 4, 4)
    assert alpha_at(png, 0, 0) == 0 and alpha_at(png, 1, 1) == 255
    assert alpha_bbox(png) == (0, 0, 3, 3)
    print("brand_lint self-test: ok")


def main(argv):
    if "--self-test" in argv:
        self_test()
        return 0
    root = Path(argv[1]) if len(argv) > 1 else Path(__file__).resolve().parent.parent
    findings = lint(root)
    for f in findings:
        print(f"brand lint: {f}")
    print("brand lint: clean" if not findings else f"brand lint: {len(findings)} finding(s)")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
