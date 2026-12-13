"""
Root Word - Seek, the search the Tab5 runs, written out in Python so it can be
tested on a computer against the files make_seek_index.py wrote. Keep it in
step with firmware/src/seek.cpp.

    python seek_query.py <seek folder> <data pack folder> "the man swallowed by a fish" [...]
"""
import re, struct, sys
from pathlib import Path

import numpy as np

K = 30          # rank fusion constant
DEPTH = 200     # how deep each list counts
W_WORDS, W_TOPICS, W_WORDTOPIC, W_STRONG, W_MEANING = 1.0, 1.5, 0.7, 3.0, 0.8
W_PAIR = 0.05  # each pair of the question's words found side by side in a verse
W_COVER = 0.06  # how much of the question's own words a verse holds (squared share)
RERANK = 300    # how many of the best verses the pairs and the share are checked in
RESULTS = 20
SAID = ("said", "say", "says", "saying", "told", "taught", "claimed", "declared", "spoke")
WHO = ("jesus", "christ", "lord", "he")


MODERN_V = {"thee": "you", "thou": "you", "thy": "your", "thine": "your", "ye": "you", "charity": "love",
            "armour": "armor", "saith": "says", "hath": "has"}


# Everyday words -> the KJV's own, added to the question ("worry" -> "thought careful").
MODERN_Q = {
    "tomorrow": "morrow", "brag": "boast vaunt", "brags": "boast vaunt", "bragging": "boast vaunt",
    "anonymous": "secret", "anonymously": "secret", "privately": "secret", "secretly": "secret",
    "generous": "liberal bountiful", "generosity": "liberal bountiful", "scared": "afraid fear", "rooster": "cock",
    "dad": "father", "mom": "mother", "worry": "thought careful", "worrying": "thought careful",
    "anxious": "careful", "anxiety": "careful", "others": "men", "needy": "poor", "everyone": "every man",
    "anyone": "any man", "donkey": "ass", "charity": "alms", "donate": "give alms", "donation": "gift alms",
    "giving": "give",
}
# Words about the asking, not the passage ("where in the bible does it talk about ...").
FILLER = set("bible verse verses passage passages scripture scriptures talks talk talking says mentions mention "
             "mentioned find looking remember something somewhere about where part chapter tells telling story kjv".split())


def stem(w):
    """A rough root, so "giveth", "giving" and "gives" meet."""
    for suf, rep in (("ies", "y"), ("eth", ""), ("est", ""), ("ing", ""), ("ed", ""), ("es", ""), ("s", "")):
        if w.endswith(suf) and len(w) - len(suf) >= 3:
            return w[:-len(suf)] + rep
    return w


STOPQ = set("a an the and or of to in on at by for with from is are was were be been am i me my we us our you your he him "
             "his she her it its they them their this that these those what which who but if then so as not no".split())


class Seek:
    def __init__(self, d: Path, data: Path):
        b = d.joinpath("vocab.bin").read_bytes()
        n, rl = struct.unpack("<II", b[4:12])
        recs = b[12:12 + rl]
        strs = b[12 + rl:]
        self.vocab = {}
        for i in range(n):
            so, cnt, t0, t1, t2, t3 = struct.unpack("<IB3x4I", recs[i * 24:(i + 1) * 24])
            w = strs[so:strs.index(b"\0", so)].decode()
            self.vocab[w] = (i, [t0, t1, t2, t3][:cnt])
        self.vpost = self._post(d / "vpost.bin")
        self.tpost = self._post(d / "tpost.bin")
        self.topics = self._lists(d / "topics.bin")
        self.strong = self._lists(d / "strong.bin")
        self.skeys = {}
        for line in d.joinpath("strongk.txt").read_text(encoding="utf-8").splitlines():
            k, ids = line.split("\t")
            self.skeys[k] = [int(x) for x in ids.split(",")]
        self.phrases = [(p.split("|"), w.split()) for p, w in
                        (l.split("\t") for l in d.joinpath("phrases.txt").read_text(encoding="utf-8").splitlines())]
        self.stop = set(d.joinpath("stop.txt").read_text().split())
        red = d.joinpath("red.bin").read_bytes()
        self.red = np.array([(red[i // 8] >> (i % 8)) & 1 for i in range(31102)], bool)
        wb = d.joinpath("wvec.bin").read_bytes()
        rows, dims = struct.unpack("<IH", wb[4:10])
        self.W = np.frombuffer(wb[10:], np.int8).reshape(rows, dims).astype(np.int32)
        vb = d.joinpath("vvec.bin").read_bytes()
        rows, dims = struct.unpack("<IH", vb[4:10])
        self.V = np.frombuffer(vb[10:], np.int8).reshape(rows, dims).astype(np.int32)
        # references, for printing
        raw = data.joinpath("chapters.bin").read_bytes()
        first = list(struct.unpack(f"<{len(raw) // 4}I", raw))
        self.where = []
        self.names = []
        for line in data.joinpath("books.tsv").read_text(encoding="utf-8").splitlines():
            if line.startswith("#"):
                continue
            f = line.split("\t")
            bi, fc, nch = int(f[0]), int(f[5]), int(f[6])
            self.names.append(f[2])
            for c in range(nch):
                for v in range(first[fc + c], first[fc + c + 1]):
                    self.where.append((bi, c + 1, v - first[fc + c] + 1))
        self.verses = data.joinpath("kjv.txt").read_text(encoding="utf-8").split("\n")

    @staticmethod
    def _post(p):
        b = p.read_bytes()
        n = struct.unpack("<I", b[4:8])[0]
        offs = struct.unpack(f"<{n + 1}I", b[8:8 + 4 * (n + 1)])
        base = 8 + 4 * (n + 1)
        return offs, b[base:]

    @staticmethod
    def _lists(p):
        b = p.read_bytes()
        n = struct.unpack("<I", b[4:8])[0]
        offs = struct.unpack(f"<{n + 1}I", b[8:8 + 4 * (n + 1)])
        base = 8 + 4 * (n + 1)
        return offs, b[base:]

    def _entries(self, post, t):
        offs, data = post
        for k in range(offs[t], offs[t + 1]):
            i, w = struct.unpack("<HB", data[3 * k:3 * k + 3])
            yield i, w / 16.0

    def _list(self, lists, i):
        offs, data = lists
        return list(struct.unpack(f"<{offs[i + 1] - offs[i]}H", data[2 * offs[i]:2 * offs[i + 1]]))

    def _lookup(self, w):
        if w in self.vocab:
            return self.vocab[w]
        for suf, rep in (("ies", "y"), ("es", ""), ("s", ""), ("ed", ""), ("ing", ""), ("ly", "")):
            if w.endswith(suf) and len(w) - len(suf) >= 3 and w[:-len(suf)] + rep in self.vocab:
                return self.vocab[w[:-len(suf)] + rep]
        return None

    @staticmethod
    def skeleton(w):
        if len(w) > 5:
            for suf in ("im", "in", "es", "s"):
                if w.endswith(suf):
                    w = w[:-len(suf)]
                    break
        s = re.sub(r"[hyw]", "", w)
        return re.sub(r"(.)\1+", r"\1", s)

    def search(self, q, extra=()):
        """extra: more (scores, weight) lists to join in, such as the Mac app's sentence meaning."""
        q = " ".join(re.findall(r"[a-z0-9']+", q.lower().replace("’", "'")))
        words = [w for w in re.findall(r"[a-z]+", q) if w not in FILLER]
        words += [x for w in words if w in MODERN_Q for x in MODERN_Q[w].split()]
        said = any(w in SAID for w in words) and any(w in WHO for w in words)
        for alts, add in self.phrases:
            if any(a in q for a in alts):
                words += add
        nv = 31102
        s = np.zeros(nv)
        terms_all = []
        per_word = []
        strong_v = []
        qv = np.zeros(self.W.shape[1], np.int32)
        seen = set()
        for w in words:
            if w in seen:
                continue
            seen.add(w)
            hit = self._lookup(w)
            if hit:
                row, ts = hit
                qv += self.W[row]
                ts = [t for t in ts if t not in terms_all]
                terms_all += ts
                per_word.append(ts)
            if len(w) >= 4 and w not in self.stop:
                ids = self.skeys.get(w) or (not hit and len(w) >= 5 and self.skeys.get("~" + self.skeleton(w)))
                for sid in ids or ():
                    strong_v += [v for v in self._list(self.strong, sid) if v not in strong_v]
        for t in terms_all:
            for v, wt in self._entries(self.vpost, t):
                s[v] += wt
        # topics: the whole question, and each word on its own
        tsc = {}
        for t in terms_all:
            for ti, wt in self._entries(self.tpost, t):
                tsc[ti] = tsc.get(ti, 0) + wt
        tv = np.zeros(nv)
        if tsc:
            best = sorted(tsc.items(), key=lambda x: -x[1])[:25]
            top = best[0][1]
            for ti, sc in best:
                if sc < 0.5 * top:
                    break
                for k, v in enumerate(self._list(self.topics, ti)):
                    tv[v] = max(tv[v], sc - 0.01 * k)
        word_lists = []
        for ts in per_word:
            ws = {}
            for t in ts:
                for ti, wt in self._entries(self.tpost, t):
                    ws[ti] = ws.get(ti, 0) + wt
            if not ws:
                continue
            best = sorted(ws.items(), key=lambda x: -x[1])[:2]
            lst = np.zeros(nv)
            for r, (ti, sc) in enumerate(best):
                for k, v in enumerate(self._list(self.topics, ti)):
                    lst[v] = max(lst[v], 10 - r - 0.01 * k)
            word_lists.append(lst)
        if said:  # "Jesus said ...": his own words first
            s = s * np.where(self.red, 1.5, 0.7)
            tv = tv * np.where(self.red, 1.5, 0.5)
        sv = np.zeros(nv)
        for k, v in enumerate(strong_v):
            sv[v] = 1000 - k
        e = (self.V @ qv).astype(np.float64) if qv.any() else np.zeros(nv)
        lists = [(s, W_WORDS), (tv, W_TOPICS), (sv, W_STRONG), (np.maximum(e, 0), W_MEANING)]
        lists += [(l, W_WORDTOPIC) for l in word_lists]
        lists += list(extra)
        h = np.zeros(nv)
        for sc, wt in lists:
            idx = np.argsort(-sc, kind="stable")[:DEPTH]
            for r, i in enumerate(idx):
                if sc[i] <= 0:
                    break
                h[i] += wt / (K + r)
        # The question's own word pairs, side by side in a verse ("my shepherd", "born again"),
        # and how much of the question's own words a verse holds.
        qw = [MODERN_V.get(x, x) for x in re.findall(r"[a-z]+", q) if x not in FILLER]
        pairs = {(a, b) for a, b in zip(qw, qw[1:]) if a not in STOPQ or b not in STOPQ}
        cw = {stem(w) for w in qw if w not in STOPQ and len(w) > 2}
        alt = {stem(w): {stem(x) for x in MODERN_Q[w].split()} for w in qw if w in MODERN_Q}
        for i in np.argsort(-h, kind="stable")[:RERANK]:
            if h[i] <= 0:
                break
            vw = [MODERN_V.get(x, x) for x in re.findall(r"[a-z]+", self.verses[i].lower())]
            if pairs:
                h[i] += W_PAIR * len(pairs & set(zip(vw, vw[1:])))
            if cw:
                vs = {stem(x) for x in vw}
                got = sum(1 for c in cw if c in vs or (alt.get(c, set()) & vs))
                h[i] += W_COVER * (got / len(cw)) ** 2
        return self.group(h)

    def group(self, h):
        """Neighbouring hits in one chapter become one passage."""
        groups = []  # [book, chapter, lo, hi, best verse, score]
        for i in np.argsort(-h, kind="stable")[:300]:
            if h[i] <= 0:
                break
            b, c, v = self.where[i]
            for g in groups:
                if g[0] == b and g[1] == c and g[2] - 3 <= v <= g[3] + 3:
                    g[2], g[3] = min(g[2], v), max(g[3], v)
                    g[5] += 0.15 * h[i]
                    break
            else:
                if len(groups) < RESULTS * 2:
                    groups.append([b, c, v, v, int(i), h[i]])
        groups.sort(key=lambda g: -g[5])
        return groups[:RESULTS]

    def ref(self, g):
        b, c, lo, hi = g[:4]
        return f"{self.names[b]} {c}:{lo}" + (f"-{hi}" if hi > lo else "")


if __name__ == "__main__":
    sk = Seek(Path(sys.argv[1]), Path(sys.argv[2]))
    for q in sys.argv[3:]:
        res = sk.search(q)
        print(q)
        print("   " + ", ".join(sk.ref(g) for g in res[:10]))
