#!/usr/bin/env python3
"""
Root Word - data pack checker and lookup demo.

Reads the pack exactly the way the firmware will (seek into .idx, read one
line) and runs consistency checks.

    python check_datapack.py rootword               # run all checks
    python check_datapack.py rootword "John 3:16"   # show one verse with its Greek
"""
import re
import struct
import sys
from pathlib import Path


class Pack:
    def __init__(self, root):
        self.root = Path(root)
        self.books = []
        for line in (self.root / "books.tsv").read_text(encoding="utf-8").splitlines():
            if line.startswith("#") or not line.strip():
                continue
            i, osis, name, short, test, first, n = line.split("\t")
            self.books.append(dict(i=int(i), osis=osis, name=name, short=short, nt=test == "NT",
                                   first=int(first), n=int(n)))
        data = (self.root / "chapters.bin").read_bytes()
        self.chapters = struct.unpack(f"<{len(data) // 4}I", data)
        self.vflags = (self.root / "verseflags.bin").read_bytes()

    # --- the same two reads the firmware does: 8 bytes from .idx, then one line
    def line(self, name, n):
        with open(self.root / f"{name}.idx", "rb") as f:
            f.seek(n * 4)
            a, b = struct.unpack("<2I", f.read(8))
        with open(self.root / f"{name}.txt", "rb") as f:
            f.seek(a)
            return f.read(b - a).decode("utf-8").rstrip("\n")

    def verse_index(self, book, ch, v):
        b = self.find_book(book)
        ci = b["first"] + ch - 1
        first, nxt = self.chapters[ci], self.chapters[ci + 1]
        if not (1 <= ch <= b["n"]) or not (1 <= v <= nxt - first):
            raise ValueError("no such verse")
        return first + v - 1

    def find_book(self, name):
        key = name.lower().replace(" ", "")
        for b in self.books:
            if key in (b["osis"].lower(), b["name"].lower().replace(" ", ""), b["short"].lower().replace(" ", "")):
                return b
        raise ValueError(f"unknown book {name}")

    def ref(self, vi):
        ci = max(i for i, f in enumerate(self.chapters[:-1]) if f <= vi)
        b = max((b for b in self.books if b["first"] <= ci), key=lambda b: b["first"])
        return f"{b['name']} {ci - b['first'] + 1}:{vi - self.chapters[ci] + 1}"

    def tags(self, vi):
        out = []
        for t in self.line("kjv_tags", vi).split(" "):
            if not t:
                continue
            f, s, l = t.split(";")
            out.append((f.replace("-", ""), [x for x in s.split(",") if x], [int(x) for x in l.split(",") if x]))
        return out

    def orig(self, vi):
        line = self.line("orig", vi)
        return [w.split("|") for w in line.split("\t")] if line else []

    def lex(self, code):
        lang = "lex_greek" if code[0] == "G" else "lex_hebrew"
        f = self.line(lang, int(code[1:])).split("|")
        return dict(zip(("lemma", "translit", "pron", "def", "kjv", "derivation"), f))


def show(p, refstr):
    m = re.match(r"(.+?)\s+(\d+):(\d+)$", refstr)
    vi = p.verse_index(m.group(1), int(m.group(2)), int(m.group(3)))
    text = p.line("kjv", vi)
    print(f"{p.ref(vi)}  (verse #{vi}, flags {p.vflags[vi]:#x})")
    print(text)
    words = p.orig(vi)
    for tok, (flags, strongs, links) in zip(text.split(" "), p.tags(vi)):
        greek = " ".join(words[i - 1][0] for i in links if i <= len(words))
        print(f"  {tok:<14} {flags:<3} {','.join(strongs):<14} {greek}")
    print("Original:", " ".join(w[0] for w in words))
    print("Interlinear:", " | ".join(f"{w[0]} {w[1]} = {w[4]}" for w in words[:6]), "...")


def check(p):
    problems = []
    n = len(p.vflags)
    assert n == 31102, n
    assert len(p.chapters) == 1190 and p.chapters[-1] == n
    assert len(p.books) == 66 and sum(b["n"] for b in p.books) == 1189
    for vi in range(n):
        text = p.line("kjv", vi)
        tags = p.tags(vi)
        toks = text.split(" ")
        if not text:
            problems.append(f"empty verse {p.ref(vi)}")
        if len(toks) != len(tags):
            problems.append(f"token/tag mismatch {p.ref(vi)}: {len(toks)} vs {len(tags)}")
        if re.search(r"\s[,.;:?!)]|\(\s|\s{2}", text):
            problems.append(f"spacing {p.ref(vi)}: {text[:60]}")
        nw = len(p.orig(vi))
        for _, _, links in tags:
            if any(l > nw for l in links):
                problems.append(f"bad link {p.ref(vi)}")
                break
    return problems


if __name__ == "__main__":
    p = Pack(sys.argv[1] if len(sys.argv) > 1 else "rootword")
    if len(sys.argv) > 2:
        show(p, sys.argv[2])
    else:
        probs = check(p)
        print(f"{len(probs)} problems")
        for x in probs[:40]:
            print(" ", x)
