"""
Make Branches: for every verse, the verses the Treasury of Scripture Knowledge
links to it, grouped by the word in the verse that they connect to.

    python make_branches.py <rootword data folder> <TSK SWORD module folder>

The TSK module is CrossWire's "TSK" (public domain), unzipped. Writes
branches.txt and branches.idx into the data folder (format in FORMAT.md):
one line per verse, groups separated by tabs, each group
"word|note|verses", where verses are global verse numbers and ranges such as
"1203,4410-4412". Needs pysword.
"""
import re
import struct
import sys
from pathlib import Path

from pysword.bible import SwordBible

ABBR = dict(zip(
    "Ge Ex Le Nu De Jos Jud Ru 1Sa 2Sa 1Ki 2Ki 1Ch 2Ch Ezr Ne Es Job Ps Pr Ec So Isa Jer La Eze Da Ho Joe Am Ob "
    "Jon Mic Na Hab Zep Hag Zec Mal Mt Mr Lu Joh Ac Ro 1Co 2Co Ga Eph Php Col 1Th 2Th 1Ti 2Ti Tit Phm Heb Jas "
    "1Pe 2Pe 1Jo 2Jo 3Jo Jude Re".split(), range(66)))
SMALL = set("""a an the and or of to in on at by for with from my thy thine his her their our your mine i he she it
they we ye thou you shall shalt will wilt not is be was were are am art that this these those which who whom as so
but unto upon me him them us thee hath have had do did doth let o""".split())
MAX_RANGE = 40  # a reference wider than this keeps only its first verses


def main():
    data, tsk_dir = Path(sys.argv[1]), Path(sys.argv[2])
    raw = data.joinpath("chapters.bin").read_bytes()
    first = list(struct.unpack(f"<{len(raw) // 4}I", raw))
    books = []
    for line in data.joinpath("books.tsv").read_text(encoding="utf-8").splitlines():
        if line.startswith("#") or not line.strip():
            continue
        f = line.split("\t")
        books.append((int(f[5]), int(f[6])))
    vindex = {}
    for bi, (fc, n) in enumerate(books):
        for c in range(n):
            for v in range(first[fc + c], first[fc + c + 1]):
                vindex[(bi, c + 1, v - first[fc + c] + 1)] = v
    nverses = first[-1]

    def refs(s, book, chap):
        out = []
        for part in s.split(";"):
            part = part.strip()
            m = re.match(r"^([1-3]?[A-Za-z]+)\s+(.*)$", part)
            if m and m.group(1) in ABBR:
                book, part = ABBR[m.group(1)], m.group(2)
            for seg in part.split(","):
                seg = seg.strip()
                m = re.match(r"^(\d+):(\d+)(?:-(\d+))?", seg)
                if m:
                    chap, a, b = int(m.group(1)), int(m.group(2)), int(m.group(3) or m.group(2))
                else:
                    m = re.match(r"^(\d+)(?:-(\d+))?$", seg)
                    if not m:
                        continue
                    a, b = int(m.group(1)), int(m.group(2) or m.group(1))
                got = [vindex[(book, chap, v)] for v in range(a, min(b, a + MAX_RANGE) + 1) if (book, chap, v) in vindex]
                out.extend(got)
        return out, book, chap

    def ranges(ids):
        out, i = [], 0
        while i < len(ids):
            j = i
            while j + 1 < len(ids) and ids[j + 1] == ids[j] + 1:
                j += 1
            out.append(str(ids[i]) if i == j else f"{ids[i]}-{ids[j]}")
            i = j + 1
        return ",".join(out)

    verses = data.joinpath("kjv.txt").read_text(encoding="utf-8").split("\n")

    def phrase(me, word):
        """TSK names a phrase by its first words ("my" for "my shepherd"); give the phrase as the verse has it."""
        vw = verses[me].split()
        norm = [re.sub(r"[^a-z]", "", x.lower()) for x in vw]
        kw = [re.sub(r"[^a-z]", "", x.lower()) for x in word.split()]
        kw = [k for k in kw if k]
        for i in range(len(vw) - len(kw) + 1):
            if kw and norm[i:i + len(kw)] == kw:
                j = i + len(kw)
                while norm[j - 1] in SMALL and j < len(vw) and j - i < len(kw) + 3 and not re.search(r"[,;:.?!]$", vw[j - 1]):
                    j += 1
                return re.sub(r"[,;:.?!()]+$", "", " ".join(vw[i:j]))
        return word

    tsk = SwordBible(str(tsk_dir / "modules/comments/zcom/tsk") + "/", "ztext", "kjv", "utf-8", "thml", "BOOK")
    st = tsk.get_structure().get_books()
    names = [b.name for b in st["ot"]] + [b.name for b in st["nt"]]
    lines = [""] * nverses
    links = 0
    for bi, (fc, n) in enumerate(books):
        for c in range(1, n + 1):
            texts = list(tsk.get_iter(books=[names[bi]], chapters=[c], clean=False))
            for v, t in enumerate(texts, 1):
                t = re.sub(r"\s+", " ", t)
                me = vindex.get((bi, c, v))
                if me is None:
                    continue
                # The chapter outline ('<scripRef passage=...>') comes first; the word groups after it.
                groups, word, note, seen = [], None, "", set()
                cur = []
                for piece in re.split(r"<br\s*/>", t):
                    piece = piece.strip()
                    if not piece or "passage=" in piece:
                        continue
                    m = re.fullmatch(r"<scripRef>(.*?)</scripRef>", piece)
                    if m:
                        if word is None:
                            continue
                        got, _, _ = refs(m.group(1), bi, c)
                        cur.extend(x for x in got if x != me)
                        continue
                    if word is not None and cur:
                        groups.append((word, note, cur))
                    text = re.sub(r"<[^>]+>", "", piece).replace("|", "/").replace("\t", " ")
                    word, _, note = text.partition(".")
                    word, note = word.strip(), note.strip()
                    cur = []
                if word is not None and cur:
                    groups.append((word, note, cur))
                out = []
                for w, nt, ids in groups:
                    ids = sorted(set(i for i in ids if i not in seen))
                    seen.update(ids)
                    if ids:
                        out.append(f"{phrase(me, w)}|{nt}|{ranges(ids)}")
                        links += len(ids)
                lines[me] = "\t".join(out)
    txt, idx, at = bytearray(), [0], 0
    for line in lines:
        b = (line + "\n").encode("utf-8")
        txt += b
        at += len(b)
        idx.append(at)
    data.joinpath("branches.txt").write_bytes(txt)
    data.joinpath("branches.idx").write_bytes(struct.pack(f"<{len(idx)}I", *idx))
    have = sum(1 for x in lines if x)
    print(f"{have} of {nverses} verses have branches, {links} links, branches.txt {len(txt) // 1024} KB")


if __name__ == "__main__":
    main()
