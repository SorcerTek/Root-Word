#!/usr/bin/env python3
"""
Root Word - SD card data pack builder
=====================================

Downloads freely licensed Bible data and converts it into simple, indexed
files that an ESP32 can read straight off an SD card.

Usage (Python 3.8+, no extra packages needed):

    python build_datapack.py              # builds ./rootword/
    python build_datapack.py --out D:\\    # build straight onto an SD card

Then copy the "rootword" folder to the root of the SD card.

Sources (see LICENSES.txt in the output for full credits):
  * KJV text with Strong's numbers - CrossWire Bible Society (free for any use)
  * Greek NT (Scrivener 1894 Textus Receptus) word data - STEPBible TAGNT, CC BY 4.0
  * Hebrew OT (Leningrad Codex) word data - STEPBible TAHOT, CC BY 4.0
  * Strong's Greek and Hebrew dictionaries - Open Scriptures, CC BY-SA
    (Strong's original text is public domain)

The file format is described in FORMAT.md next to this script.
"""

import argparse
import hashlib
import io
import json
import re
import struct
import sys
import tarfile
import time
import unicodedata
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path

FORMAT_VERSION = 1

SOURCES = {
    "kjv": {
        "url": "https://gitlab.com/api/v4/projects/crosswire-bible-society%2Fkjv/repository/files/kjv.osis.xml/raw?ref=master",
        "file": "kjv.osis.xml",
    },
    "tagnt": {
        "url": "https://registry.npmjs.org/@metaxia/scriptures-source-stepbible-tagnt-tr/-/scriptures-source-stepbible-tagnt-tr-2.0.4.tgz",
        "file": "tagnt-tr-2.0.4.tgz",
    },
    "tahot": {
        "url": "https://registry.npmjs.org/@metaxia/scriptures-source-stepbible-tahot/-/scriptures-source-stepbible-tahot-1.0.0.tgz",
        "file": "tahot-1.0.0.tgz",
    },
    "lex_greek": {
        "url": "https://raw.githubusercontent.com/openscriptures/strongs/master/greek/strongs-greek-dictionary.js",
        "file": "strongs-greek-dictionary.js",
    },
    "lex_hebrew": {
        "url": "https://raw.githubusercontent.com/openscriptures/strongs/master/hebrew/strongs-hebrew-dictionary.js",
        "file": "strongs-hebrew-dictionary.js",
    },
}

# (OSIS id, full name, short name) in canonical KJV order.
BOOKS = [
    ("Gen", "Genesis", "Gen"), ("Exod", "Exodus", "Exod"), ("Lev", "Leviticus", "Lev"),
    ("Num", "Numbers", "Num"), ("Deut", "Deuteronomy", "Deut"), ("Josh", "Joshua", "Josh"),
    ("Judg", "Judges", "Judg"), ("Ruth", "Ruth", "Ruth"), ("1Sam", "1 Samuel", "1 Sam"),
    ("2Sam", "2 Samuel", "2 Sam"), ("1Kgs", "1 Kings", "1 Kgs"), ("2Kgs", "2 Kings", "2 Kgs"),
    ("1Chr", "1 Chronicles", "1 Chr"), ("2Chr", "2 Chronicles", "2 Chr"), ("Ezra", "Ezra", "Ezra"),
    ("Neh", "Nehemiah", "Neh"), ("Esth", "Esther", "Esth"), ("Job", "Job", "Job"),
    ("Ps", "Psalms", "Ps"), ("Prov", "Proverbs", "Prov"), ("Eccl", "Ecclesiastes", "Eccl"),
    ("Song", "Song of Solomon", "Song"), ("Isa", "Isaiah", "Isa"), ("Jer", "Jeremiah", "Jer"),
    ("Lam", "Lamentations", "Lam"), ("Ezek", "Ezekiel", "Ezek"), ("Dan", "Daniel", "Dan"),
    ("Hos", "Hosea", "Hos"), ("Joel", "Joel", "Joel"), ("Amos", "Amos", "Amos"),
    ("Obad", "Obadiah", "Obad"), ("Jonah", "Jonah", "Jonah"), ("Mic", "Micah", "Mic"),
    ("Nah", "Nahum", "Nah"), ("Hab", "Habakkuk", "Hab"), ("Zeph", "Zephaniah", "Zeph"),
    ("Hag", "Haggai", "Hag"), ("Zech", "Zechariah", "Zech"), ("Mal", "Malachi", "Mal"),
    ("Matt", "Matthew", "Matt"), ("Mark", "Mark", "Mark"), ("Luke", "Luke", "Luke"),
    ("John", "John", "John"), ("Acts", "Acts", "Acts"), ("Rom", "Romans", "Rom"),
    ("1Cor", "1 Corinthians", "1 Cor"), ("2Cor", "2 Corinthians", "2 Cor"),
    ("Gal", "Galatians", "Gal"), ("Eph", "Ephesians", "Eph"), ("Phil", "Philippians", "Phil"),
    ("Col", "Colossians", "Col"), ("1Thess", "1 Thessalonians", "1 Thess"),
    ("2Thess", "2 Thessalonians", "2 Thess"), ("1Tim", "1 Timothy", "1 Tim"),
    ("2Tim", "2 Timothy", "2 Tim"), ("Titus", "Titus", "Titus"), ("Phlm", "Philemon", "Phlm"),
    ("Heb", "Hebrews", "Heb"), ("Jas", "James", "Jas"), ("1Pet", "1 Peter", "1 Pet"),
    ("2Pet", "2 Peter", "2 Pet"), ("1John", "1 John", "1 John"), ("2John", "2 John", "2 John"),
    ("3John", "3 John", "3 John"), ("Jude", "Jude", "Jude"), ("Rev", "Revelation", "Rev"),
]
BOOK_INDEX = {b[0]: i for i, b in enumerate(BOOKS)}
NT_START = BOOK_INDEX["Matt"]

OSIS_NS = "{http://www.bibletechnologies.net/2003/OSIS/namespace}"

# Token flags written to kjv_tags.txt
F_ITALIC = "i"   # word supplied by the translators (printed in italics in the KJV)
F_RED = "r"      # words of Jesus
F_DIVINE = "d"   # LORD / GOD (printed in small capitals)

# Verse flags written to verseflags.bin
VF_PARAGRAPH = 0x01  # a new paragraph (pilcrow) starts at this verse
VF_HEADING = 0x02    # headings.txt has an entry before this verse
VF_COLOPHON = 0x04   # headings.txt has a colophon after this verse


def log(msg):
    print(msg, flush=True)


# --------------------------------------------------------------------------
# Downloading
# --------------------------------------------------------------------------

def fetch(key, cache: Path) -> bytes:
    src = SOURCES[key]
    path = cache / src["file"]
    if not path.exists():
        log(f"  downloading {src['file']} ...")
        req = urllib.request.Request(src["url"], headers={"User-Agent": "rootword-datapack-builder"})
        for attempt in range(4):
            try:
                with urllib.request.urlopen(req, timeout=120) as r:
                    data = r.read()
                break
            except Exception as e:  # network hiccup: retry with backoff
                if attempt == 3:
                    raise SystemExit(f"Could not download {src['url']}: {e}")
                time.sleep(2 ** attempt)
        path.write_bytes(data)
    data = path.read_bytes()
    src["sha256"] = hashlib.sha256(data).hexdigest()
    return data


def tar_json_files(tgz: bytes, prefix: str):
    """Yield (relative path, parsed json) for files under prefix in an npm tarball."""
    with tarfile.open(fileobj=io.BytesIO(tgz), mode="r:gz") as tf:
        for m in tf:
            if m.isfile() and m.name.startswith(prefix) and m.name.endswith(".json"):
                yield m.name[len(prefix):], json.load(tf.extractfile(m))


# --------------------------------------------------------------------------
# Text helpers
# --------------------------------------------------------------------------

def clean_field(s: str) -> str:
    """Make a string safe for the '|' / tab / newline separated files."""
    s = s.replace("|", "/").replace("\t", " ").replace("\r", " ").replace("\n", " ")
    return re.sub(r"\s+", " ", s).strip()


def greek_key(s: str) -> str:
    """Accent-free lowercase Greek, for matching word forms."""
    s = unicodedata.normalize("NFD", s.lower())
    s = "".join(c for c in s if unicodedata.category(c) != "Mn")
    return re.sub(r"[^\w]", "", s.replace("ς", "σ"))


HEB_CANTILLATION = re.compile("[\u0591-\u05AF\u05BD\u05C0\u05C3-\u05C6]")


def strong_num(code: str):
    """'G2316' / 'H07225' / 'H7225G' / '{H1254A}' -> ('G', 2316) etc. None if unusable."""
    m = re.search(r"([GH])0*(\d+)", code or "")
    if not m:
        return None
    return m.group(1), int(m.group(2))


# --------------------------------------------------------------------------
# KJV (CrossWire OSIS)
# --------------------------------------------------------------------------

class Verse:
    __slots__ = ("book", "ch", "v", "chunks", "flags", "heading", "colophon")

    def __init__(self, book, ch, v):
        self.book, self.ch, self.v = book, ch, v
        self.chunks = []      # (text, attrs) ; attrs = (flags str, strongs tuple, src tuple, lemmas tuple)
        self.flags = 0
        self.heading = []     # (kind, text) shown before this verse
        self.colophon = None  # text shown after this verse


def parse_kjv(data: bytes):
    """Return list of Verse in canonical order.

    The OSIS file marks verses with milestones (<verse sID/> ... <verse eID/>),
    so we walk the whole tree in document order and send text to whichever
    verse is open at that moment."""
    root = ET.fromstring(data)
    st = {
        "verses": [], "cur": None, "last": None, "para": False,
        "heading": [], "title": None, "colophon": None, "skip": 0,
    }

    def add_text(text, attrs):
        if not text or st["skip"]:
            return
        if st["title"] is not None:
            st["title"].append(text)
        elif st["colophon"] is not None:
            st["colophon"].append(text)
        elif st["cur"] is not None:
            if F_DIVINE in attrs[0]:
                text = text.upper()
            st["cur"].chunks.append((text, attrs))

    def is_skipped(tag, el):
        return tag in ("note", "rdg", "catchWord", "header") or (
            tag == "title" and el.get("type") not in ("psalm", "acrostic"))

    def walk(el, attrs):
        tag = el.tag.replace(OSIS_NS, "")
        flags, strongs, src, lemmas = attrs
        skipped = is_skipped(tag, el)
        if skipped:
            st["skip"] += 1
        elif tag == "title":                       # psalm / acrostic title
            st["title"] = []
        elif tag == "div" and el.get("type") == "colophon":
            st["colophon"] = []
        elif tag == "verse":
            if el.get("sID"):
                b, c, v = el.get("osisID").split(".")
                cur = Verse(b, int(c), int(v))
                if st["para"]:
                    cur.flags |= VF_PARAGRAPH
                    st["para"] = False
                if st["heading"]:
                    cur.heading = st["heading"]
                    cur.flags |= VF_HEADING
                    st["heading"] = []
                st["verses"].append(cur)
                st["cur"] = cur
            elif el.get("eID"):
                st["last"] = st["cur"]
                st["cur"] = None
        elif tag == "milestone" and el.get("type") == "x-p":
            cur = st["cur"]
            if cur is None:
                st["para"] = True
            elif not cur.chunks:
                cur.flags |= VF_PARAGRAPH
        elif tag == "w":
            lem = (el.get("lemma") or "").split()
            strongs = tuple(
                f"{s[0]}{s[1]}" for s in (strong_num(x[7:]) for x in lem if x.startswith("strong:")) if s)
            lemmas = tuple(x[9:] for x in lem if x.startswith("lemma.TR:"))
            src = tuple((el.get("src") or "").split())
        elif tag == "transChange" and el.get("type") == "added":
            flags += F_ITALIC
        elif tag == "divineName":
            flags += F_DIVINE
        elif tag == "q" and el.get("who") == "Jesus":
            flags += F_RED
        mine = (flags, strongs, src, lemmas)

        add_text(el.text, mine)
        for child in el:
            walk(child, mine)
            add_text(child.tail, mine)

        if skipped:
            st["skip"] -= 1
        elif tag == "title" and st["title"] is not None:
            text = re.sub(r"\s+", " ", "".join(st["title"])).strip()
            st["title"] = None
            if text:
                kind = "psalm" if el.get("type") == "psalm" else "acrostic"
                if st["cur"] is not None and not st["cur"].chunks:
                    st["cur"].heading.append((kind, text))
                    st["cur"].flags |= VF_HEADING
                else:
                    st["heading"].append((kind, text))
        elif tag == "div" and el.get("type") == "colophon" and st["colophon"] is not None:
            text = re.sub(r"\s+", " ", "".join(st["colophon"])).strip()
            st["colophon"] = None
            target = st["cur"] or st["last"]
            if text and target is not None:
                target.colophon = text
                target.flags |= VF_COLOPHON

    walk(root, ("", (), (), ()))
    return st["verses"]


def tokenize(verse: Verse):
    """Split a verse into whitespace tokens; each gets merged attributes.
    Returns (plain_text, tokens) with tokens = [(text, flags, strongs, src, lemmas)]."""
    tokens = []
    cur_text = []
    cur_attrs = []

    def flush():
        if cur_text:
            text = "".join(cur_text)
            flags = set()
            strongs, src, lemmas = [], [], []
            for chunk, (f, s, r, l) in cur_attrs:
                if not re.search(r"\w", chunk):
                    continue  # punctuation only: does not carry word data
                flags.update(f)
                for x in s:
                    if x not in strongs:
                        strongs.append(x)
                for a, b in zip(r, l):
                    if (a, b) not in zip(src, lemmas):
                        src.append(a)
                        lemmas.append(b)
            # punctuation-only token keeps the flags of its chunks (e.g. red letter)
            if not flags:
                for chunk, (f, *_rest) in cur_attrs:
                    flags.update(f)
                flags.discard(F_ITALIC)
            tokens.append((text, "".join(sorted(flags)), strongs, src, lemmas))
            cur_text.clear()
            cur_attrs.clear()

    for text, attrs in verse.chunks:
        for part in re.split(r"(\s+)", text):
            if not part:
                continue
            if part.isspace():
                flush()
            else:
                cur_text.append(part)
                cur_attrs.append((part, attrs))
    flush()
    plain = " ".join(t[0] for t in tokens)
    return plain, tokens


# --------------------------------------------------------------------------
# Original language word lists
# --------------------------------------------------------------------------

def load_greek(tgz: bytes):
    """{(book, ch, v): [word dict]} from STEPBible TAGNT (TR edition)."""
    out = {}
    for rel, verse in tar_json_files(tgz, "package/data/stepbible-tagnt-tr/"):
        parts = rel[:-5].split("/")
        if len(parts) != 3 or not parts[1].isdigit() or not parts[2].isdigit():
            continue
        b, c, v = parts
        words = []
        for w in verse["words"]:
            raw = (w.get("source") or {}).get("raw", "")
            m = re.search(r"\(([^)]*)\)", raw.split("\t")[1] if "\t" in raw else "")
            translit = m.group(1) if m else ""
            strongs = (w.get("strongs") or [""])[0]
            sn = strong_num(strongs)
            words.append({
                "pos": w["position"],
                "text": w["text"],
                "disp": w["text"],
                "translit": translit,
                "strong": f"{sn[0]}{sn[1]}" if sn else "",
                "morph": (w.get("morph") or "").replace("robinson:", ""),
                "gloss": w.get("translation") or (w.get("metadata") or {}).get("gloss", ""),
                "key": greek_key(w["text"]),
            })
        words.sort(key=lambda x: x["pos"])
        out[(b, int(c), int(v))] = words
    return out


HEB_KEEP_TYPES = ("L", "Q", "R")


def clean_hebrew(s: str) -> str:
    s = s.replace("\\", "").replace("/", "")
    s = re.sub(r"\s+[פס]\s*$", "", s)      # paragraph markers (petuchah / setumah)
    return s.strip()


def load_hebrew(tgz: bytes):
    """{(book, kjv ch, kjv v): [word dict]} from STEPBible TAHOT, KJV numbering."""
    out = {}
    titles = {}
    for rel, chapter in tar_json_files(tgz, "package/data/stepbible-tahot/"):
        parts = rel[:-5].split("/")
        if len(parts) != 2 or not parts[1].isdigit():
            continue
        book = parts[0]
        for _hv, ws in chapter.items():
            for w in ws:
                if not w["type"].startswith(HEB_KEEP_TYPES):
                    continue
                full = clean_hebrew(w["hebrew"])
                disp = HEB_CANTILLATION.sub("", full)
                roots = w.get("roots") or []
                sn = strong_num(roots[0]) if roots else None
                tl = (w.get("transliteration") or "").replace("/", "").replace(".", "").lower()
                tl = tl.replace("\\", "")
                word = {
                    "pos": 0,
                    "order": w.get("word", ""),
                    "text": full,
                    "disp": disp,
                    "translit": tl,
                    "strong": f"{sn[0]}{sn[1]}" if sn else "",
                    "morph": w.get("grammar") or "",
                    "gloss": (w.get("translation") or "").replace("/ ", " ").replace("/", " "),
                }
                key = (book, w["chapter"], w["verse"])
                if w["verse"] == 0:
                    titles.setdefault(key, []).append(word)
                else:
                    out.setdefault(key, []).append(word)
    for words in out.values():
        words.sort(key=lambda x: x["order"])
        for i, w in enumerate(words, 1):
            w["pos"] = i
    return out


def link_tokens(tokens, words, is_nt):
    """For each KJV token return the list of original-word positions it translates."""
    links = []
    by_pos = {w["pos"]: w for w in words}
    for text, flags, strongs, src, lemmas in tokens:
        found = []
        if is_nt and src:
            for s, lem in zip(src, lemmas):
                if not s.isdigit():
                    continue
                key = greek_key(lem)
                w = by_pos.get(int(s))
                if w and w["key"] == key:
                    found.append(w["pos"])
                    continue
                # word order differs between editions: match by form, then by Strong's
                cand = [x for x in words if x["key"] == key]
                if not cand:
                    cand = [x for x in words if x["strong"] in strongs]
                if cand:
                    best = min(cand, key=lambda x: abs(x["pos"] - int(s)))
                    found.append(best["pos"])
        if not found and strongs:
            for st in strongs:
                for x in words:
                    if x["strong"] == st and x["pos"] not in found:
                        found.append(x["pos"])
        links.append(sorted(set(found)))
    return links


# --------------------------------------------------------------------------
# Lexicons
# --------------------------------------------------------------------------

def load_lexicon(js: bytes):
    text = js.decode("utf-8")
    start = text.index("{", text.index("= {") )
    end = text.rindex("};") + 1
    return json.loads(text[start:end])


# --------------------------------------------------------------------------
# Writers
# --------------------------------------------------------------------------

def write_indexed(path_txt: Path, path_idx: Path, lines):
    """Write UTF-8 lines and a uint32 LE offset table with a final sentinel."""
    offsets = []
    with open(path_txt, "wb") as f:
        pos = 0
        for line in lines:
            b = (line + "\n").encode("utf-8")
            offsets.append(pos)
            f.write(b)
            pos += len(b)
        offsets.append(pos)
    with open(path_idx, "wb") as f:
        f.write(struct.pack(f"<{len(offsets)}I", *offsets))


def main():
    ap = argparse.ArgumentParser(description="Build the Root Word SD card data pack.")
    ap.add_argument("--out", default=".", help="folder to create the 'rootword' folder in")
    ap.add_argument("--cache", default="cache", help="folder for downloaded source files")
    args = ap.parse_args()

    out = Path(args.out) / "rootword"
    cache = Path(args.cache)
    out.mkdir(parents=True, exist_ok=True)
    cache.mkdir(parents=True, exist_ok=True)

    log("1/6 Downloading sources")
    raw = {k: fetch(k, cache) for k in SOURCES}

    log("2/6 Reading the KJV")
    verses = parse_kjv(raw["kjv"])
    if len(verses) != 31102:
        log(f"  WARNING: expected 31102 verses, found {len(verses)}")
    verses.sort(key=lambda v: (BOOK_INDEX[v.book], v.ch, v.v))

    log("3/6 Reading the Greek New Testament and Hebrew Old Testament")
    greek = load_greek(raw["tagnt"])
    hebrew = load_hebrew(raw["tahot"])

    log("4/6 Reading Strong's dictionaries")
    lex = {"G": load_lexicon(raw["lex_greek"]), "H": load_lexicon(raw["lex_hebrew"])}

    log("5/6 Writing files")
    # books.tsv and chapters.bin
    chapter_first = []
    book_rows = []
    last = None
    for i, v in enumerate(verses):
        if (v.book, v.ch) != last:
            chapter_first.append(i)
            last = (v.book, v.ch)
    chapter_first.append(len(verses))
    chap_of_book = {}
    ci = 0
    for i, v in enumerate(verses):
        if i == chapter_first[ci]:
            chap_of_book.setdefault(v.book, []).append(ci)
            ci += 1
    for bi, (osis, name, short) in enumerate(BOOKS):
        chs = chap_of_book.get(osis, [])
        book_rows.append(f"{bi}\t{osis}\t{name}\t{short}\t{'NT' if bi >= NT_START else 'OT'}\t{chs[0]}\t{len(chs)}")
    (out / "books.tsv").write_text(
        "#index\tosis\tname\tshort\ttestament\tfirst_chapter\tchapters\n" + "\n".join(book_rows) + "\n",
        encoding="utf-8")
    (out / "chapters.bin").write_bytes(struct.pack(f"<{len(chapter_first)}I", *chapter_first))

    kjv_lines, tag_lines, orig_lines, heading_lines = [], [], [], []
    vflags = bytearray()
    stats = {"tokens": 0, "tagged": 0, "linked": 0, "orig_words": 0, "missing_orig": []}
    for i, v in enumerate(verses):
        plain, tokens = tokenize(v)
        is_nt = BOOK_INDEX[v.book] >= NT_START
        words = (greek if is_nt else hebrew).get((v.book, v.ch, v.v), [])
        if not words:
            stats["missing_orig"].append(f"{v.book}.{v.ch}.{v.v}")
        links = link_tokens(tokens, words, is_nt)
        kjv_lines.append(plain)
        tag_parts = []
        for (text, flags, strongs, src, lemmas), ln in zip(tokens, links):
            stats["tokens"] += 1
            if strongs:
                stats["tagged"] += 1
            if ln:
                stats["linked"] += 1
            tag_parts.append(f"{flags or '-'};{','.join(strongs)};{','.join(map(str, ln))}")
        tag_lines.append(" ".join(tag_parts))
        orig_lines.append("\t".join(
            "|".join(clean_field(w[k]) for k in ("disp", "translit", "strong", "morph", "gloss"))
            for w in words))
        stats["orig_words"] += len(words)
        for kind, text in v.heading:
            heading_lines.append(f"{i}\t{kind}\t{clean_field(text)}")
        if v.colophon:
            heading_lines.append(f"{i}\tcolophon\t{clean_field(v.colophon)}")
        vflags.append(v.flags)

    write_indexed(out / "kjv.txt", out / "kjv.idx", kjv_lines)
    write_indexed(out / "kjv_tags.txt", out / "kjv_tags.idx", tag_lines)
    write_indexed(out / "orig.txt", out / "orig.idx", orig_lines)
    (out / "verseflags.bin").write_bytes(bytes(vflags))
    (out / "headings.txt").write_text("\n".join(heading_lines) + "\n", encoding="utf-8")

    for lang, fname, maxn in (("G", "lex_greek", 5624), ("H", "lex_hebrew", 8674)):
        d = lex[lang]
        nums = [n for n in (strong_num(k) for k in d) if n]
        top = max(maxn, max(n[1] for n in nums))
        entries = {}
        for k, e in d.items():
            sn = strong_num(k)
            if sn:
                entries[sn[1]] = e
        lines = []
        for n in range(top + 1):
            e = entries.get(n)
            if not e:
                lines.append("")
                continue
            lines.append("|".join(clean_field(str(e.get(f, ""))) for f in
                                  ("lemma", "translit" if lang == "G" else "xlit", "pron",
                                   "strongs_def", "kjv_def", "derivation")))
        write_indexed(out / f"{fname}.txt", out / f"{fname}.idx", lines)

    write_docs(out, stats, len(verses), len(chapter_first) - 1)

    log("6/6 Done")
    total = sum(f.stat().st_size for f in out.iterdir())
    log(f"  verses: {len(verses)}   chapters: {len(chapter_first) - 1}")
    log(f"  KJV words: {stats['tokens']}  with Strong's: {stats['tagged']}  linked to Greek/Hebrew: {stats['linked']}")
    log(f"  Greek/Hebrew words: {stats['orig_words']}")
    log(f"  verses without Greek/Hebrew data: {len(stats['missing_orig'])} {stats['missing_orig'][:10]}")
    log(f"  pack size: {total / 1e6:.1f} MB in {out.resolve()}")


def write_docs(out: Path, stats, nverses, nchapters):
    (out / "manifest.txt").write_text(
        f"format={FORMAT_VERSION}\n"
        f"built={time.strftime('%Y-%m-%d')}\n"
        f"verses={nverses}\n"
        f"chapters={nchapters}\n"
        f"books=66\n"
        + "".join(f"source.{k}={v['url']}\nsha256.{k}={v.get('sha256', '')}\n" for k, v in SOURCES.items()),
        encoding="utf-8")
    (out / "LICENSES.txt").write_text(LICENSES, encoding="utf-8")


LICENSES = """Root Word - data sources and credits
====================================

King James Version (1769) with Strong's numbers and morphology
  CrossWire Bible Society, https://gitlab.com/crosswire-bible-society/kjv
  "CrossWire Bible Society hereby grants a general public license to use this
  text for any purpose." The KJV text is public domain outside the United
  Kingdom, where it is under Crown patent.

Greek New Testament (Scrivener 1894 Textus Receptus) word data
  Greek text: public domain.
  Tagging, transliteration and glosses: STEPBible TAGNT.
  "Scripture morphological tagging from STEP Bible (https://www.stepbible.org)
  by Tyndale House, Cambridge. Licensed under CC BY 4.0."
  Packaged by Metaxia Multimedia (@metaxia/scriptures-source-stepbible-tagnt-tr).

Hebrew Old Testament (Leningrad Codex) word data
  Hebrew text: public domain.
  "Hebrew word tagging from TAHOT by STEPBible.org, based on work at Tyndale
  House, Cambridge. Licensed under CC BY 4.0."
  Packaged by Metaxia Multimedia (@metaxia/scriptures-source-stepbible-tahot).
  Changes: cantillation marks removed for display, morpheme separators removed,
  words converted to KJV verse numbering.

Strong's Greek and Hebrew dictionaries
  James Strong, 1890/1894 (public domain).
  Electronic editions: Open Scriptures (https://github.com/openscriptures/strongs),
  Ulrik Petersen (Greek XML), David Instone-Brewer (Hebrew XML).
  The JSON editions used here are licensed CC BY-SA by Open Scriptures; the
  lex_greek and lex_hebrew files are shared under the same license.

CC BY 4.0:   https://creativecommons.org/licenses/by/4.0/
CC BY-SA:    https://creativecommons.org/licenses/by-sa/4.0/

Waymarks: places and maps
  Places: Bible Geocoding Data by OpenBible.info (CC BY 4.0), matched here to
  the words of the KJV. https://www.openbible.info/geo/ ,
  https://creativecommons.org/licenses/by/4.0/
  Coasts, rivers and lakes: Natural Earth (public domain).
  https://www.naturalearthdata.com
  Hills of the Holy Land: "produced using Copernicus WorldDEM™-90 © DLR e.V.
  2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under
  COPERNICUS by the European Union and ESA; all rights reserved".
  The organisations in charge of the Copernicus programme by law or by
  delegation do not incur any liability for any use of the Copernicus
  WorldDEM™-90.
  Anyone who shares the maps further must keep these two Copernicus notices.
  Old maps: Atlas of the Historical Geography of the Holy Land, George Adam
  Smith and J. G. Bartholomew, 1915, scanned by the Internet Archive. Public
  domain in the United States.
"""


if __name__ == "__main__":
    main()
