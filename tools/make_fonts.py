#!/usr/bin/env python3
"""
Root Word - smooth font builder.

Turns the Gentium Plus TrueType fonts (SIL Open Font License) into
anti-aliased VLW bitmap fonts that M5GFX / LovyanGFX can draw. The fonts are
written to rootword/fonts/ in the data pack.

    pip install freetype-py
    python make_fonts.py --out .        # writes ./rootword/fonts/*.vlw

VLW layout (big-endian int32 values):
    header : glyph count, version (11), font size, 0, ascent, descent
    glyphs : unicode, height, width, x advance, top offset, left offset, 0
    bitmaps: one byte of coverage per pixel, glyph by glyph
"""
import argparse
import struct
import urllib.request
from pathlib import Path

import freetype

FONT_URL = "https://raw.githubusercontent.com/google/fonts/main/ofl/gentiumplus/"
FACES = {
    "regular": "GentiumPlus-Regular.ttf",
    "italic": "GentiumPlus-Italic.ttf",
    "bold": "GentiumPlus-Bold.ttf",
}

# Body text sizes (pixels). The firmware's A-/A+ buttons step through these.
BODY_SIZES = [24, 28, 34, 40, 48, 58]
# Bold is used for verse numbers (about 0.65x body), headings and buttons.
BOLD_SIZES = [16, 18, 22, 26, 30, 36, 40]

LATIN = (
    list(range(0x20, 0x7F))            # ASCII
    + list(range(0xA0, 0x100))         # Latin-1 (é, ¶, ·, etc.)
    + [0x152, 0x153, 0x2C6, 0x2DC]     # Œ œ ˆ ˜
    + list(range(0x2010, 0x2028))      # dashes, quotes, bullet, ellipsis
    + [0x2039, 0x203A, 0x2122, 0x2212]
)


def fetch(name: str, cache: Path) -> Path:
    path = cache / name
    if not path.exists():
        print(f"  downloading {name}")
        req = urllib.request.Request(FONT_URL + name, headers={"User-Agent": "rootword-font-builder"})
        with urllib.request.urlopen(req, timeout=60) as r:
            path.write_bytes(r.read())
    return path


def build_vlw(ttf: Path, size: int, codepoints) -> bytes:
    face = freetype.Face(str(ttf))
    face.set_pixel_sizes(0, size)
    metrics = []
    bitmaps = []
    for cp in sorted(set(codepoints)):
        if face.get_char_index(cp) == 0 and cp != 0x20:
            continue  # the font has no glyph for this character
        face.load_char(cp, freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_NORMAL)
        g = face.glyph
        bm = g.bitmap
        w, h = bm.width, bm.rows
        pitch = bm.pitch
        buf = bytes(bm.buffer)
        rows = b"".join(buf[r * pitch: r * pitch + w] for r in range(h))
        adv = (g.advance.x + 32) >> 6
        metrics.append((cp, h, w, adv, g.bitmap_top, g.bitmap_left, 0))
        bitmaps.append(rows)
    ascent = (face.size.ascender + 63) >> 6
    descent = (-face.size.descender + 63) >> 6
    out = struct.pack(">6i", len(metrics), 11, size, 0, ascent, descent)
    for m in metrics:
        out += struct.pack(">7i", *m)
    return out + b"".join(bitmaps)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=".", help="folder that holds (or will hold) the rootword folder")
    ap.add_argument("--cache", default="cache")
    args = ap.parse_args()
    out = Path(args.out) / "rootword" / "fonts"
    cache = Path(args.cache)
    out.mkdir(parents=True, exist_ok=True)
    cache.mkdir(parents=True, exist_ok=True)
    ttf = {k: fetch(v, cache) for k, v in FACES.items()}
    jobs = [("regular", s) for s in BODY_SIZES] + [("italic", s) for s in BODY_SIZES] + \
           [("bold", s) for s in BOLD_SIZES]
    total = 0
    for style, size in jobs:
        data = build_vlw(ttf[style], size, LATIN)
        (out / f"{style}-{size}.vlw").write_bytes(data)
        total += len(data)
    (out / "OFL.txt").write_bytes(urllib.request.urlopen(FONT_URL + "OFL.txt", timeout=60).read())
    print(f"  {len(jobs)} fonts, {total / 1e6:.1f} MB in {out}")


if __name__ == "__main__":
    main()
