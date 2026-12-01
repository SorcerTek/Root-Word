"""
Root Word - build the Seek index (rootword/seek/ on the SD card).

Seek finds passages from a question in your own words ("the man swallowed by
a fish", "Jesus said he is God"). Everything is worked out here, ahead of time;
the Tab5 only looks things up and adds scores.

Sources (all public domain):
  - the KJV text and its Strong's tags (the data pack: kjv.txt, kjv_tags.txt,
    lex_hebrew.txt, lex_greek.txt)
  - Nave's Topical Bible, R. A. Torrey's New Topical Textbook and the Treasury of
    Scripture Knowledge (CrossWire SWORD modules Nave, Torrey, TSK)
  - word meanings from model2vec "minishlab/potion-retrieval-32M" (MIT licence),
    reduced to 128 numbers per word

    python make_seek_index.py --data <data pack folder> --sword <folder with Nave/, Torrey/, TSK/>
        --out <folder for seek/> [--test]

Needs: numpy, nltk, model2vec, pysword (and the SWORD modules unzipped).

Files (little endian), see firmware/src/seek.h for how they are read:
  vocab.bin    words a question may use, sorted; each -> up to 4 terms, a word vector row
  vpost.bin    term -> verses that use it (BM25 weight)
  tpost.bin    term -> topics whose title uses it (BM25 weight)
  topics.bin   topic -> its verses, in the order the topic book lists them
  strong.bin   Strong's number -> verses that translate it
  strongk.txt  transliterated Hebrew/Greek words (and their consonants) -> Strong's numbers
  phrases.txt  modern phrases -> words the topic books use
  red.bin      verses with words of Jesus (one bit each)
  wvec.bin     word vectors (int8)
  vvec.bin     verse vectors (int8), each verse with its neighbours
"""
import argparse, json, math, re, struct, sys, unicodedata
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np

NVERSES = 31102
DIMS = 128

STOP = set("""a an the and or of to in on at by for with from is are was were be been am i me my we us our you your
he him his she her it its they them their this that these those what which who whom whose do does did have has had not
no but if then so as all any some there here when where how why can could would should will shall may might must said
say says unto upon also about after again against because before being both each few further into just more most
much nor off once only other out over own same than too under until very while yes one two find where verse bible
book chapter tell told talk talked spoke speak says say saying story remember""".split())

MODERN = {"thee": "you", "thou": "you", "thy": "your", "thine": "your", "ye": "you", "saith": "say", "hath": "have",
          "doth": "do", "art": "are", "shalt": "shall", "wilt": "will", "hast": "have", "didst": "do", "spake": "speak",
          "charity": "love", "begat": "father", "smote": "strike", "slew": "kill", "kine": "cow", "brethren": "brother",
          "raiment": "clothing", "sepulchre": "tomb", "hearken": "listen", "behold": "see", "wroth": "angry",
          "lo": "see", "verily": "truly", "whosoever": "anyone", "nigh": "near", "armor": "armour"}
# Extra words a question word also looks for (query side only).
SYN = {"fish": ["whale", "fish"], "swallowed": ["swallow"], "human": ["flesh", "man"], "patient": ["suffereth",
       "longsuffering", "patient"], "love": ["love", "charity"], "armor": ["armour"], "commandments": ["commandment"],
       "raised": ["raise", "rise"], "dead": ["dead", "die"], "works": ["work"], "giants": ["giant", "giants"], "flood": ["flood", "deluge"],
       "kind": ["kind", "kindness"], "jesus": ["jesus", "christ"], "devil": ["devil", "satan"],
       "satan": ["satan", "devil"], "heaven": ["heaven"], "hell": ["hell", "grave"], "sin": ["sin", "transgression"],
       "forgive": ["forgive", "pardon"], "lesser": ["gods"], "idols": ["idol", "gods"]}
NOSTEM = {"gods", "giants"}  # plural matters: "gods" (other gods) is not "god"

# Modern phrases -> words the topic books use. Plain substrings of the lowercased question.
PHRASES = [
    ("god in human form|god in the flesh|in human form|god in a body|became flesh|became a man|incarnat",
     "divinity deity flesh"),
    ("is god|was god|be god|claimed to be god|equal to god|equal with god|is the father|am god|son of god",
     "divinity deity father"),
    ("big fish|great fish|swallowed by|whale", "jonah whale fish swallow"),
    ("lost son|prodigal", "prodigal son parable"),
    ("goliath", "goliath david"),
    ("other gods|lesser gods|false gods|many gods|gods of|among the gods|above all gods",
     "gods among none like above judge"),
    ("nephilim|nephillim|nephalim", "giants giant"),
    ("one true god|only one god|only true god|one god", "god one none else beside unity"),
    ("born again|new birth|born of the spirit", "regeneration born again"),
    ("good samaritan|samaritan", "samaritan neighbour parable"),
    ("ten commandments|10 commandments", "commandments ten decalogue"),
    ("armor of god|armour of god", "armour whole ephesians"),
    ("end times|last days|end of the world", "last days end world coming"),
    ("rapture|caught up", "caught clouds air meet lord"),
]

# Topics the topic books cover thinly, in the words people use. "Title<TAB>references".
EXTRA_TOPICS = """
Gods: other gods, lesser gods, the gods, God of gods, ye are gods, among the gods, above all gods	Ps 82:1,6; Joh 10:34-36; 1Co 8:5-6; Ex 15:11; 12:12; 20:3; De 10:17; Ps 86:8; 95:3; 96:4-5; 97:9; 135:5; 136:2
Giants, Nephilim: giants in the earth, sons of Anak, after the flood	Ge 6:4; Nu 13:33; De 2:10-11,20-21; 3:11; Jos 11:21-22; 1Sa 17:4; 2Sa 21:16-22
Jesus claims to be God: I and my Father are one, before Abraham was I am, he that hath seen me	Joh 10:30-33; 8:58; 14:9; 5:18; 1:1,14; 20:28; Php 2:6; Col 2:9
One true God: only true God, one God, none else, no God beside me	Joh 17:3; De 6:4; 4:35; Isa 45:5; 44:6; 1Co 8:6; 1Ti 2:5; Mr 12:29
"""

ABBR = dict(zip("Ge Ex Le Nu De Jos Jud Ru 1Sa 2Sa 1Ki 2Ki 1Ch 2Ch Ezr Ne Es Job Ps Pr Ec So Isa Jer La Eze Da Ho "
                "Joe Am Ob Jon Mic Na Hab Zep Hag Zec Mal Mt Mr Lu Joh Ac Ro 1Co 2Co Ga Eph Php Col 1Th 2Th 1Ti 2Ti "
                "Tit Phm Heb Jas 1Pe 2Pe 1Jo 2Jo 3Jo Jude Re".split(), range(66)))


class Pack:
    def __init__(self, data: Path):
        self.verses = data.joinpath("kjv.txt").read_text(encoding="utf-8").split("\n")[:NVERSES]
        raw = data.joinpath("chapters.bin").read_bytes()
        self.first = list(struct.unpack(f"<{len(raw) // 4}I", raw))
        self.books = []
        for line in data.joinpath("books.tsv").read_text(encoding="utf-8").splitlines():
            if line.startswith("#"):
                continue
            f = line.split("\t")
            self.books.append((f[1], f[2], int(f[5]), int(f[6])))
        self.osis = {b[0]: i for i, b in enumerate(self.books)}
        self.where = []
        for bi, (_, _, fc, n) in enumerate(self.books):
            for c in range(n):
                ch = fc + c
                for v in range(self.first[ch], self.first[ch + 1]):
                    self.where.append((bi, c + 1, v - self.first[ch] + 1))
        self.vindex = {w: i for i, w in enumerate(self.where)}
        self.tags = data.joinpath("kjv_tags.txt").read_text(encoding="utf-8").split("\n")[:NVERSES]
        self.lex = {"H": data.joinpath("lex_hebrew.txt").read_text(encoding="utf-8").split("\n"),
                    "G": data.joinpath("lex_greek.txt").read_text(encoding="utf-8").split("\n")}

    def vid(self, b, c, v):
        return self.vindex.get((b, c, v))

    def ref(self, i):
        b, c, v = self.where[i]
        return f"{self.books[b][1]} {c}:{v}"


def parse_refs(pack, s, book=None, chap=None):
    out = []
    for part in s.split(";"):
        part = part.strip()
        m = re.match(r"^([1-3]?[A-Za-z]+)\s+(.*)$", part)
        if m and m.group(1) in ABBR:
            book = ABBR[m.group(1)]
            part = m.group(2)
        if book is None:
            continue
        for seg in part.split(","):
            seg = seg.strip()
            m = re.match(r"^(\d+):(\d+)(?:-(\d+))?", seg)
            if m:
                chap = int(m.group(1)); a = int(m.group(2)); b = int(m.group(3) or a)
            else:
                m = re.match(r"^(\d+)(?:-(\d+))?$", seg)
                if not m or chap is None:
                    continue
                a = int(m.group(1)); b = int(m.group(2) or a)
            for v in range(a, min(b, a + 40) + 1):
                i = pack.vid(book, chap, v)
                if i is not None:
                    out.append(i)
    return out


def osis_refs(pack, s):
    out = []
    for r in re.findall(r'osisRef="([^"]+)"', s):
        for piece in r.split(" "):
            ends = piece.split("-")

            def p(x):
                m = re.match(r"^([1-3]?[A-Za-z]+)\.(\d+)(?:\.(\d+))?", x)
                return (pack.osis.get(m.group(1)), int(m.group(2)), int(m.group(3) or 1)) if m else None
            a = p(ends[0]); b = p(ends[-1]) if len(ends) > 1 else a
            if not a or a[0] is None or not b:
                continue
            ia, ib = pack.vid(*a), pack.vid(*b) if b[0] is not None else None
            if ia is None:
                continue
            if ib is None or ib < ia:
                ib = ia
            out.extend(range(ia, min(ib, ia + 40) + 1))
    return out


def clean(s):
    return re.sub(r"\s+", " ", re.sub(r"<[^>]+>", " ", s)).strip()


def load_topics(pack, sword: Path):
    sys.path.insert(0, str(Path(__file__).parent))
    import sword_ld
    topics = []
    for key, body in sword_ld.zld(sword / "Nave/modules/lexdict/zld/nave/dict"):
        for sec in body.split("→"):
            m = re.match(r"\s*([^<\n]*)", sec)
            head = clean(m.group(1)).title() if m else ""
            name = f"{key.title()}: {head}" if head else key.title()
            secv = []
            for item in re.findall(r"<item>(.*?)</item>", sec, flags=re.S):
                vs = osis_refs(pack, item)
                txt = clean(re.sub(r"<ref[^>]*>.*?</ref>", " ", item))
                if vs and txt:
                    topics.append((f"{name}: {txt}", vs))
                    secv += vs
            if head and secv:
                topics.append((name, secv[:80]))
    for key, body in sword_ld.rawld(sword / "Torrey/modules/lexdict/rawld/torrey/torrey"):
        allv = []
        for m in re.finditer(r"-\s*([^<]+?)<br />\s*<scripRef>(.*?)</scripRef>", body):
            vs = parse_refs(pack, m.group(2))
            if vs:
                topics.append((f"{key.title()}: {m.group(1).strip()}", vs))
                allv += vs
        if allv:
            topics.append((key.title(), allv[:80]))
    for line in EXTRA_TOPICS.strip().splitlines():
        title, refs = line.split("\t")
        vs = parse_refs(pack, refs)
        if vs:
            topics.append((title, vs))
    # dedupe verse lists, cap
    return [(t, list(dict.fromkeys(vs))[:120]) for t, vs in topics]


class Words:
    def __init__(self):
        from nltk.stem import PorterStemmer
        self.ps = PorterStemmer()
        self.cache = {}

    def stem(self, w):
        if w in NOSTEM:
            return w
        if w not in self.cache:
            self.cache[w] = self.ps.stem(w)
        return self.cache[w]

    def index_terms(self, text):
        """Terms of a verse or a topic title."""
        out = []
        for w in re.findall(r"[a-z]+", text.lower().replace("’", "'")):
            if w in STOP:
                continue
            w = MODERN.get(w, w)
            if w in STOP:
                continue
            out.append(self.stem(w))
        return out

    def query_terms(self, w):
        """Terms a question word looks for."""
        if w in STOP:
            return []
        base = MODERN.get(w, w)
        ws = [base] + SYN.get(w, []) + SYN.get(base, [])
        out = []
        for x in ws:
            if x in STOP:
                continue
            t = self.stem(MODERN.get(x, x))
            if t not in out:
                out.append(t)
        return out


def bm25(docs, k1=1.2, b=0.75):
    tf = [Counter(d) for d in docs]
    df = Counter(t for d in tf for t in d)
    n = len(docs)
    avg = sum(len(d) for d in docs) / max(1, n)
    idf = {t: math.log(1 + (n - c + 0.5) / (c + 0.5)) for t, c in df.items()}
    inv = defaultdict(list)
    for i, d in enumerate(tf):
        L = sum(d.values())
        for t, f in d.items():
            inv[t].append((i, idf[t] * f * (k1 + 1) / (f + k1 * (1 - b + b * L / avg))))
    return inv


def ascii_fold(s):
    s = unicodedata.normalize("NFKD", s)
    s = "".join(c for c in s if not unicodedata.combining(c))
    return re.sub(r"[^a-z]", "", s.lower())


def skeleton(w):
    """A loose spelling key, so "nephilim" finds nephiyl and "agape" finds agapē."""
    if len(w) > 5:
        for suf in ("im", "in", "es", "s"):
            if w.endswith(suf):
                w = w[:-len(suf)]
                break
    s = re.sub(r"[hyw]", "", w)
    return re.sub(r"(.)\1+", r"\1", s)


SEEK_LICENSES = """Root Word - Seek index (rootword/seek): sources and licences

- KJV text: public domain (CrossWire Bible Society module).
- Strong's numbers per word (strong.bin, red.bin): from the STEPBible tagged KJV data,
  Tyndale House, Cambridge, CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/).
- Hebrew and Greek transliterations (strongk.txt): from the Open Scriptures Strong's
  dictionaries, CC BY-SA (https://creativecommons.org/licenses/by-sa/4.0/). strongk.txt is
  shared under the same licence.
- Topics (tpost.bin, topics.bin): Nave's Topical Bible, R. A. Torrey's New Topical Textbook
  and the Treasury of Scripture Knowledge, public domain (CrossWire SWORD modules).
- Word and verse vectors (wvec.bin, vvec.bin): computed with model2vec potion-retrieval-32M,
  Minish Lab, MIT licence:

  MIT License. Copyright (c) 2024 Minish Lab.
  Permission is hereby granted, free of charge, to any person obtaining a copy of this
  software and associated documentation files (the "Software"), to deal in the Software
  without restriction, including without limitation the rights to use, copy, modify, merge,
  publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons
  to whom the Software is furnished to do so, subject to the following conditions:
  The above copyright notice and this permission notice shall be included in all copies or
  substantial portions of the Software.
  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,
  INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
  PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
  FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
  OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
  DEALINGS IN THE SOFTWARE.

- Everything else in the index (word lists, phrase table, the extra topics): Root Word.
"""


def build(a):
    pack = Pack(a.data)
    words = Words()
    print("topics...", file=sys.stderr)
    topics = load_topics(pack, a.sword)
    print(f"  {len(topics)} topics", file=sys.stderr)

    vdocs = [words.index_terms(v) for v in pack.verses]
    tdocs = [words.index_terms(t) for t, _ in topics]
    vinv = bm25(vdocs)
    tinv = bm25(tdocs)
    terms = sorted(set(vinv) | set(tinv))
    tid = {t: i for i, t in enumerate(terms)}

    # Vocabulary: every word form a question may use.
    forms = set()
    for v in pack.verses:
        forms.update(re.findall(r"[a-z]+", v.lower()))
    for t, _ in topics:
        forms.update(re.findall(r"[a-z]+", t.lower()))
    forms.update(MODERN, SYN)
    for x in SYN.values():
        forms.update(x)
    for _, add in PHRASES:
        forms.update(add.split())
    vocab = []
    for w in sorted(forms):
        if w in STOP or len(w) > 24:
            continue
        ts = [tid[t] for t in words.query_terms(w) if t in tid][:4]
        if ts:
            vocab.append((w, ts))
    print(f"  {len(terms)} terms, {len(vocab)} words", file=sys.stderr)

    out = a.out
    out.mkdir(parents=True, exist_ok=True)

    def postings(path, magic, inv, scale=16):
        offs, ents = [0], bytearray()
        for t in terms:
            for i, w in sorted(inv.get(t, []), key=lambda x: -x[1]):
                ents += struct.pack("<HB", i, max(1, min(255, int(round(w * scale)))))
            offs.append(len(ents) // 3)
        path.write_bytes(magic + struct.pack("<I", len(terms)) + struct.pack(f"<{len(offs)}I", *offs) + ents)

    postings(out / "vpost.bin", b"SKP1", vinv)
    postings(out / "tpost.bin", b"SKP1", tinv)

    offs, ents = [0], bytearray()
    for _, vs in topics:
        ents += struct.pack(f"<{len(vs)}H", *vs)
        offs.append(len(ents) // 2)
    (out / "topics.bin").write_bytes(b"SKT1" + struct.pack("<I", len(topics)) + struct.pack(f"<{len(offs)}I", *offs) + ents)

    # Strong's: number -> verses; transliterations (and their consonants) -> numbers
    sv = defaultdict(set)
    for vi, line in enumerate(pack.tags):
        for tok in line.split(" "):
            p = tok.split(";")
            if len(p) > 1:
                for s in p[1].split(","):
                    m = re.match(r"^([HG])(\d+)", s)
                    if m:
                        sv[(m.group(1), int(m.group(2)))].add(vi)
    NH = len(pack.lex["H"])
    NG = len(pack.lex["G"])

    def sid(L, n):
        return n - 1 if L == "H" else NH + n - 1
    offs, ents = [0], bytearray()
    for L, N in (("H", NH), ("G", NG)):
        for n in range(1, N + 1):
            vs = sorted(sv.get((L, n), ()))
            vs = vs if len(vs) <= 300 else []  # very common words are no help
            ents += struct.pack(f"<{len(vs)}H", *vs)
            offs.append(len(ents) // 2)
    (out / "strong.bin").write_bytes(b"SKS1" + struct.pack("<I", NH + NG) + struct.pack(f"<{len(offs)}I", *offs) + ents)
    keys = defaultdict(set)
    for L in ("H", "G"):
        for n, line in enumerate(pack.lex[L]):  # line n is Strong's number n (line 0 is empty)
            if n == 0:
                continue
            f = line.split("|")
            if len(f) < 2 or not sv.get((L, n)):
                continue
            t = ascii_fold(f[1])
            if len(t) >= 4:
                keys[t].add(sid(L, n))
                sk = skeleton(t)
                if len(sk) >= 4:
                    keys["~" + sk].add(sid(L, n))
    with open(out / "strongk.txt", "w", encoding="utf-8") as fh:
        for k in sorted(keys):
            ids = sorted(keys[k])
            if len(ids) <= 6:
                fh.write(k + "\t" + ",".join(map(str, ids)) + "\n")

    (out / "stop.txt").write_text("\n".join(sorted(STOP)) + "\n", encoding="utf-8")
    (out / "phrases.txt").write_text("".join(f"{p}\t{w}\n" for p, w in PHRASES), encoding="utf-8")

    red = bytearray((NVERSES + 7) // 8)
    for vi, line in enumerate(pack.tags):
        if any("r" in t.split(";")[0] for t in line.split(" ") if t):
            red[vi // 8] |= 1 << (vi % 8)
    (out / "red.bin").write_bytes(bytes(red))

    # Word and verse vectors.
    print("vectors...", file=sys.stderr)
    from model2vec import StaticModel
    model = StaticModel.from_pretrained("minishlab/potion-retrieval-32M")

    def modern(s):
        return " ".join(MODERN.get(w.lower(), w) for w in s.split())
    texts = []
    for i in range(NVERSES):
        lo, hi = max(0, i - 1), min(NVERSES, i + 2)
        texts.append(modern(pack.verses[i]) + " " + modern(" ".join(pack.verses[lo:hi])))
    VE = model.encode(texts, show_progress_bar=False).astype(np.float32)
    WE = model.encode([w for w, _ in vocab], show_progress_bar=False).astype(np.float32)
    # PCA to DIMS from the verse vectors
    mu = VE.mean(0)
    _, _, vt = np.linalg.svd(VE[::3] - mu, full_matrices=False)
    P = vt[:DIMS].T

    def q8(X):
        X = (X - mu) @ P
        X /= np.linalg.norm(X, axis=1, keepdims=True) + 1e-9
        return np.clip(np.round(X * 127), -127, 127).astype(np.int8)
    W8, V8 = q8(WE), q8(VE)
    (out / "wvec.bin").write_bytes(b"SKW1" + struct.pack("<IH", len(vocab), DIMS) + W8.tobytes())
    (out / "vvec.bin").write_bytes(b"SKE1" + struct.pack("<IH", NVERSES, DIMS) + V8.tobytes())
    # mean word vector (for a question, its words' vectors are summed; no centring needed after PCA)

    # vocab.bin: records sorted by word: u32 string offset, u8 n, 3 x pad, u32 terms[4]; then strings
    strs = bytearray()
    recs = bytearray()
    for w, ts in vocab:
        recs += struct.pack("<IB3x4I", len(strs), len(ts), *(ts + [0] * (4 - len(ts))))
        strs += w.encode() + b"\0"
    (out / "vocab.bin").write_bytes(b"SKV1" + struct.pack("<II", len(vocab), len(recs)) + recs + strs)
    meta = {"verses": NVERSES, "topics": len(topics), "terms": len(terms), "words": len(vocab), "dims": DIMS,
            "strong": NH + NG}
    (out / "seek.json").write_text(json.dumps(meta))
    (out / "LICENSES.txt").write_text(SEEK_LICENSES, encoding="utf-8")
    print("done", meta, file=sys.stderr)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", type=Path, required=True)
    ap.add_argument("--sword", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    build(ap.parse_args())
