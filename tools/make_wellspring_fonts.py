#!/usr/bin/env python3
"""
Root Word - fonts for Wellspring (Greek and Hebrew word study).

Wellspring shows Greek, Hebrew and their transliterations, which need many more
characters than the reader's fonts. These fonts are only loaded while
Wellspring is turned on, so they cost no memory when it is off.

    pip install freetype-py pillow          (Pillow needs libraqm for Hebrew)
    python make_wellspring_fonts.py --pack path/to/rootword --out path/to/rootword

writes into <out>/fonts/:
    ws-30.vlw, ws-40.vlw   text: Latin (with transliteration letters), Greek, Hebrew
    ws-64.vlw              the big Greek or Hebrew word at the top of a word study
    hebrew.txt             the Hebrew letter clusters (see below)
    OFL-NotoSerifHebrew.txt

Hebrew. The screen font engine draws characters left to right, one after
another, and cannot place vowel points under or over a letter. So every Hebrew
letter together with its points (a "cluster", such as בְּ) is drawn here with a
proper text shaper (Pillow + libraqm) and stored as one picture in the font,
under a private character code (U+E000 + line number in hebrew.txt). The
firmware splits a Hebrew word into clusters, swaps each for its code, and draws
them in reverse order, because Hebrew reads right to left. The clusters are
collected from the data pack (orig.txt and lex_hebrew.txt), about 500 of them,
plus every bare letter. In hebrew.txt each cluster's points are sorted by
character code; the firmware sorts them the same way before looking one up.

Latin and Greek come from Gentium Plus, Hebrew from Noto Serif Hebrew. Both are
under the SIL Open Font License.
"""
import argparse
import struct
import urllib.request
from pathlib import Path

import freetype
from PIL import Image, ImageDraw, ImageFont, features

GOOGLE = "https://raw.githubusercontent.com/google/fonts/main/ofl/"
GENTIUM = ("gentiumplus/GentiumPlus-Regular.ttf", "GentiumPlus-Regular.ttf")
HEBREW = ("notoserifhebrew/NotoSerifHebrew%5Bwdth,wght%5D.ttf", "NotoSerifHebrew.ttf")
HEBREW_OFL = ("notoserifhebrew/OFL.txt", "OFL-NotoSerifHebrew.txt")

TEXT_SIZES = [30, 40]
BIG_SIZE = 64
HEBREW_SCALE = 1.1  # Noto Serif Hebrew looks a little small next to Gentium at the same size
PUA = 0xE000

ASCII = list(range(0x20, 0x7F))
PUNCT = list(range(0x2010, 0x2028)) + [0x2039, 0x203A, 0x2212]
LATIN_ALL = (
    ASCII + list(range(0xA0, 0x100))      # Latin-1
    + list(range(0x100, 0x180))           # Latin Extended-A (ā ē ō ...)
    + list(range(0x2B0, 0x300))           # modifier letters (ʼ ʻ ˢ)
    + [0x1D49]                            # ᵉ (Hebrew transliteration)
    + list(range(0x1E00, 0x1F00))         # Latin Extended Additional (ḥ ṭ ṣ ...)
    + PUNCT
)
GREEK = list(range(0x370, 0x400)) + list(range(0x1F00, 0x2000))


def is_hebrew_base(cp):
    return 0x5D0 <= cp <= 0x5EA or cp in (0x5BE, 0x5C0, 0x5C3, 0x5C6)


def is_hebrew_mark(cp):
    return 0x591 <= cp <= 0x5C7 and not is_hebrew_base(cp)


def cluster_key(c):
    """A cluster with its points in code order, so the same letter and points
    always give the same key whatever order they were typed in."""
    return c[0] + "".join(sorted(c[1:]))


def clusters_of(text):
    """Split text into Hebrew clusters: a letter followed by its points."""
    out, cur = [], ""
    for ch in text:
        cp = ord(ch)
        if is_hebrew_base(cp):
            if cur:
                out.append(cur)
            cur = ch
        elif is_hebrew_mark(cp):
            cur += ch  # a point with no letter before it becomes a cluster of its own
        else:
            if cur:
                out.append(cur)
            cur = ""
    if cur:
        out.append(cur)
    return out


def fetch(item, cache: Path) -> Path:
    url, name = item
    path = cache / name
    if not path.exists():
        print(f"  downloading {name}")
        req = urllib.request.Request(GOOGLE + url, headers={"User-Agent": "rootword-font-builder"})
        with urllib.request.urlopen(req, timeout=60) as r:
            path.write_bytes(r.read())
    return path


def freetype_glyphs(ttf: Path, size: int, codepoints):
    face = freetype.Face(str(ttf))
    face.set_pixel_sizes(0, size)
    glyphs = {}
    for cp in sorted(set(codepoints)):
        if face.get_char_index(cp) == 0 and cp != 0x20:
            continue
        face.load_char(cp, freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_NORMAL)
        g = face.glyph
        bm = g.bitmap
        w, h, pitch = bm.width, bm.rows, bm.pitch
        buf = bytes(bm.buffer)
        rows = b"".join(buf[r * pitch: r * pitch + w] for r in range(h))
        adv = (g.advance.x + 32) >> 6
        glyphs[cp] = (h, w, adv, g.bitmap_top, g.bitmap_left, rows)
    ascent = (face.size.ascender + 63) >> 6
    descent = (-face.size.descender + 63) >> 6
    return glyphs, ascent, descent


def shaped_glyph(font: ImageFont.FreeTypeFont, text: str, size: int):
    """Draw one Hebrew cluster with the text shaper; return VLW glyph data."""
    pad = size * 2
    img = Image.new("L", (pad * 3, pad * 3), 0)
    d = ImageDraw.Draw(img)
    base_x, base_y = pad, pad * 2
    d.text((base_x, base_y), text, font=font, fill=255, anchor="ls", direction="rtl")
    adv = int(round(font.getlength(text, direction="rtl")))
    box = img.getbbox()
    if not box:
        return (0, 0, adv, 0, 0, b"")
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    rows = img.crop(box).tobytes()
    return (h, w, adv, base_y - y0, x0 - base_x, rows)


def write_vlw(path: Path, glyphs: dict, size: int, ascent: int, descent: int):
    cps = sorted(glyphs)
    out = struct.pack(">6i", len(cps), 11, size, 0, ascent, descent)
    for cp in cps:
        h, w, adv, top, left, _ = glyphs[cp]
        if w > 255 or adv > 255 or not -128 <= left <= 127:
            raise SystemExit(f"glyph U+{cp:04X} too big for VLW at {size}px")
        out += struct.pack(">7i", cp, h, w, adv, top, left, 0)
    out += b"".join(glyphs[cp][5] for cp in cps)
    path.write_bytes(out)
    return len(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack", required=True, help="the rootword data pack folder (for the Hebrew clusters)")
    ap.add_argument("--out", required=True, help="the rootword folder to write fonts/ into")
    ap.add_argument("--cache", default="cache")
    args = ap.parse_args()
    if not features.check("raqm"):
        raise SystemExit("Pillow was built without libraqm, which is needed to draw Hebrew vowel points.")

    pack, out, cache = Path(args.pack), Path(args.out) / "fonts", Path(args.cache)
    out.mkdir(parents=True, exist_ok=True)
    cache.mkdir(parents=True, exist_ok=True)
    gentium = fetch(GENTIUM, cache)
    hebrew = fetch(HEBREW, cache)
    (out / HEBREW_OFL[1]).write_bytes(fetch(HEBREW_OFL, cache).read_bytes())

    # Every Hebrew cluster that occurs in the data, plus every bare letter.
    seen = {}
    for name in ("orig.txt", "lex_hebrew.txt"):
        for c in clusters_of((pack / name).read_text(encoding="utf-8")):
            k = cluster_key(c)
            seen[k] = seen.get(k, 0) + 1
    letters = [chr(c) for c in range(0x5D0, 0x5EB)] + ["־", "׀", "׃", "׆"]
    clusters = sorted(set(seen) | set(letters))
    if len(clusters) > 0x1800:
        raise SystemExit("too many Hebrew clusters for the private use area")
    (out / "hebrew.txt").write_text("".join(c + "\n" for c in clusters), encoding="utf-8")

    total = 0
    for size in TEXT_SIZES + [BIG_SIZE]:
        cps = LATIN_ALL + GREEK if size != BIG_SIZE else ASCII + PUNCT + GREEK
        glyphs, ascent, descent = freetype_glyphs(gentium, size, cps)
        hfont = ImageFont.truetype(str(hebrew), round(size * HEBREW_SCALE), layout_engine=ImageFont.Layout.RAQM)
        for i, c in enumerate(clusters):
            glyphs[PUA + i] = shaped_glyph(hfont, c, size)
        name = f"ws-{size}.vlw"
        n = write_vlw(out / name, glyphs, size, ascent, descent)
        total += n
        print(f"  {name}: {len(glyphs)} glyphs, {n / 1e6:.2f} MB")
    print(f"  {len(clusters)} Hebrew clusters, {total / 1e6:.1f} MB in {out}")


if __name__ == "__main__":
    main()
