"""
Branches, whole verses: for every verse, the passages that tell the same story
or say the same thing, best first.

    python make_related.py <rootword data folder> <mvec.bin> [--votes cross_references.txt] [--eval] [--show "Mark 2:4"]

Each verse is compared with the whole Bible in three ways, and the scores added:
  - the Treasury of Scripture Knowledge's links (branches.txt, from
    make_branches.py), counted more when the two verses point at each other;
  - how close the two verses are in meaning (mvec.bin, make_meaning_model.py);
  - how close they are together with the verses around them, which finds the
    same story told elsewhere.
--votes adds OpenBible.info's reader votes (CC BY), if that file is given.
Everything is worked out here, so the Tab5 only has to read the answer.

Writes related.txt and related.idx (one line per verse: "first-last" or "verse"
global numbers, comma-separated, best first). Needs numpy.
"""
import argparse
import re
import struct
from collections import Counter
from pathlib import Path

import numpy as np

NEAR = 3        # verses this close in the same chapter are already on the page
TOP = 60        # neighbours kept from each comparison by meaning
MOST = 8        # passages kept for a verse

# Stories and sayings told in more than one place, to check and tune against.
PAIRS = """
Mark 2:4=Luke 5:19|Matthew 14:19=Mark 6:41|Matthew 14:19=John 6:11|Matthew 14:25=Mark 6:48|Matthew 8:26=Mark 4:39
Matthew 8:26=Luke 8:24|Mark 5:28=Matthew 9:21|Mark 5:41=Luke 8:54|Matthew 6:9=Luke 11:2|Matthew 5:3=Luke 6:20
Matthew 7:24=Luke 6:48|Matthew 13:3=Mark 4:3|Matthew 18:12=Luke 15:4|Matthew 21:12=John 2:15|Matthew 21:9=Mark 11:9
Matthew 26:26=1 Corinthians 11:24|Matthew 26:34=Luke 22:34|Matthew 26:39=Luke 22:42|Matthew 27:35=John 19:24|Matthew 28:6=Mark 16:6
Matthew 3:16=Mark 1:10|Matthew 4:4=Luke 4:4|Matthew 4:4=Deuteronomy 8:3|Matthew 17:2=Mark 9:3|Matthew 19:24=Mark 10:25
Matthew 22:37=Deuteronomy 6:5|Matthew 5:39=Luke 6:29|Matthew 5:44=Luke 6:27|Matthew 6:26=Luke 12:24|Matthew 7:7=Luke 11:9
Exodus 20:13=Deuteronomy 5:17|Exodus 20:12=Ephesians 6:2|2 Samuel 22:3=Psalms 18:2|2 Kings 20:1=Isaiah 38:1|1 Kings 3:9=2 Chronicles 1:10
1 Kings 10:1=2 Chronicles 9:1|2 Samuel 5:6=1 Chronicles 11:4|Genesis 1:1=John 1:1|Genesis 15:6=Romans 4:3|Isaiah 53:7=Acts 8:32
Isaiah 40:3=Matthew 3:3|Psalms 22:1=Matthew 27:46|Psalms 22:18=John 19:24|Joel 2:28=Acts 2:17|Habakkuk 2:4=Romans 1:17
Numbers 21:9=John 3:14|Jonah 1:17=Matthew 12:40|Genesis 22:2=Hebrews 11:17|Micah 5:2=Matthew 2:6|Isaiah 7:14=Matthew 1:23
John 3:16=1 John 4:9|Romans 5:8=1 John 4:10|Matthew 6:3=Luke 11:41|Proverbs 25:21=Romans 12:20|Leviticus 19:18=Matthew 22:39
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("data", type=Path)
    ap.add_argument("mvec", type=Path)
    ap.add_argument("--votes", type=Path)
    ap.add_argument("--eval", action="store_true", help="try weights on PAIRS instead of writing the files")
    ap.add_argument("--show", action="append", default=[])
    ap.add_argument("--hub", type=float)
    a = ap.parse_args()

    raw = a.data.joinpath("chapters.bin").read_bytes()
    first = struct.unpack(f"<{len(raw) // 4}I", raw)
    n = first[-1]
    kjv = a.data.joinpath("kjv.txt").read_text(encoding="utf-8").split("\n")
    where, chap, osis = {}, np.zeros(n, np.int32), {}
    for line in a.data.joinpath("books.tsv").read_text(encoding="utf-8").splitlines():
        if line.startswith("#") or not line.strip():
            continue
        f = line.split("\t")
        for c in range(int(f[6])):
            g = int(f[5]) + c
            for v in range(first[g], first[g + 1]):
                where[v] = (f[2], c + 1, v - first[g] + 1)
                osis[(f[1], c + 1, v - first[g] + 1)] = v
                chap[v] = g
    index = {w: v for v, w in where.items()}

    def find(ref):
        m = re.match(r"(.+) (\d+):(\d+)$", ref.strip())
        return index[(m[1], int(m[2]), int(m[3]))]

    def name(p):
        b, c, v = where[p[0]]
        return f"{b} {c}:{v}" + (f"-{v + p[1] - p[0]}" if p[1] > p[0] else "")

    # The Treasury's links; one verse of a long range counts for less.
    out = [Counter() for _ in range(n)]
    for v, line in enumerate(a.data.joinpath("branches.txt").read_text(encoding="utf-8").split("\n")[:n]):
        for g in filter(None, line.split("\t")):
            for part in g.split("|")[2].split(","):
                x, _, z = part.partition("-")
                x, z = int(x), int(z or x)
                for i in range(x, min(z, x + 5) + 1):
                    out[v][i] += 1 / (1 + (z - x) / 3)
    back = [Counter() for _ in range(n)]
    for v in range(n):
        for c, w in out[v].items():
            back[c][v] += w

    votes = [Counter() for _ in range(n)]
    if a.votes:
        def key(s):
            b, c, v = s.split(".")
            return osis.get((b, int(c), int(v)))
        for line in a.votes.read_text(encoding="utf-8").splitlines()[1:]:
            f = line.split("\t")
            if len(f) < 3 or int(f[2]) <= 0:
                continue
            x, ends = key(f[0]), [key(e) for e in f[1].split("-")]
            if x is None or None in ends:
                continue
            for i in range(ends[0], min(ends[-1], ends[0] + 5) + 1):
                votes[x][i] = max(votes[x][i], int(f[2]))

    # Closeness in meaning: the verse alone, then with its neighbours.
    b = a.mvec.read_bytes()
    rows, dims = struct.unpack("<IH", b[4:10])
    assert b[:4] == b"SKM1" and rows == n
    E = np.frombuffer(b, np.int8, n * dims, 10).reshape(n, dims).astype(np.float32)
    E /= np.linalg.norm(E, axis=1, keepdims=True)
    same = (chap[1:] == chap[:-1])[:, None]
    C = 2 * E
    C[1:] += np.where(same, E[:-1], 0)
    C[:-1] += np.where(same, E[1:], 0)
    C /= np.linalg.norm(C, axis=1, keepdims=True)

    def neighbours(M):
        idx, val = np.zeros((n, TOP), np.int32), np.zeros((n, TOP), np.float32)
        for s in range(0, n, 1024):
            with np.errstate(all="ignore"):  # Apple's BLAS raises false warnings here
                S = M[s:s + 1024] @ M.T
            for i in range(len(S)):
                S[i, max(0, s + i - NEAR):s + i + NEAR + 1] = -1
            k = np.argpartition(-S, TOP, axis=1)[:, :TOP]
            v = np.take_along_axis(S, k, 1)
            o = np.argsort(-v, 1)
            idx[s:s + 1024], val[s:s + 1024] = np.take_along_axis(k, o, 1), np.take_along_axis(v, o, 1)
        return idx, val
    alone, around = neighbours(E), neighbours(C)

    # Stock phrases ("And the word of the LORD came unto me, saying,") are close to
    # many verses, so being close to one of them says little: how close each verse
    # is to its own nearest ten, against the average verse.
    crowd = [m[1][:, :10].mean(1) - m[1][:, :10].mean() for m in (alone, around)]

    def related(v, wt=1.0, wa=15.0, wc=15.0, wv=1.0, cut=0.4, hub=1.0):
        sc = Counter()
        for c, w in out[v].items():
            sc[c] += wt * w
        for c, w in back[v].items():
            sc[c] += 1.5 * wt * w
        for c, s in zip(alone[0][v], alone[1][v]):
            sc[int(c)] += wa * max(0.0, float(s) - 0.62 - hub * max(0.0, crowd[0][c]))
        for c, s in zip(around[0][v], around[1][v]):
            sc[int(c)] += wc * max(0.0, float(s) - 0.75 - hub * max(0.0, crowd[1][c]))
        for c, k in votes[v].items():
            sc[c] += wv * float(np.log2(1 + k))
        best = [(c, s) for c, s in sc.most_common(60) if not (chap[c] == chap[v] and abs(c - v) <= NEAR)]
        if not best:
            return []
        # Verses side by side become one passage, in the place of the better one.
        floor, passages = max(0.8, cut * best[0][1]), []
        for c, s in best:
            if s < floor:
                break
            for p in passages:
                if chap[p[0]] == chap[c] and p[0] - 1 <= c <= p[1] + 1 and p[1] - p[0] < 7:
                    p[0], p[1] = min(p[0], c), max(p[1], c)
                    break
            else:
                passages.append([c, c])
        # Growing may have made two passages meet.
        done = []
        for p in passages:
            for q in done:
                if chap[p[0]] == chap[q[0]] and p[0] <= q[1] + 1 and q[0] <= p[1] + 1:
                    q[0], q[1] = min(p[0], q[0]), max(p[1], q[1])
                    break
            else:
                done.append(p)
        return done[:MOST]

    if a.eval:
        pairs = [tuple(map(find, p.split("="))) for p in re.split(r"[|\n]", PAIRS) if p.strip()]
        pairs += [(y, x) for x, y in pairs]
        for wt, wa, wc, hub in [(1, 0, 0, 0), (0, 15, 15, 0), (1, 15, 15, 0), (1, 15, 15, 0.5), (1, 15, 15, 1),
                                (1, 15, 15, 1.5), (1, 20, 20, 1), (1, 25, 25, 1), (1, 25, 25, 1.5)]:
            r1 = r3 = r12 = 0
            for x, y in pairs:
                got = related(x, wt, wa, wc, hub=hub)
                r = next((i for i, p in enumerate(got) if p[0] <= y <= p[1]), 99)
                r1 += r == 0
                r3 += r < 3
                r12 += r < MOST
            print(f"links {wt} alone {wa} around {wc} crowd {hub}: first {r1}, top 3 {r3}, listed {r12} of {len(pairs)}")
        return
    for r in a.show:
        v = find(r)
        print(r, kjv[v][:90])
        for p in (related(v) if a.hub is None else related(v, hub=a.hub)):
            print("   ", name(p), " ", kjv[p[0]][:80])
    if a.show:
        return

    txt, idx, count, have = bytearray(), [0], 0, 0
    for v in range(n):
        got = related(v)
        count += len(got)
        have += bool(got)
        txt += (",".join(str(x) if x == z else f"{x}-{z}" for x, z in got) + "\n").encode()
        idx.append(len(txt))
    a.data.joinpath("related.txt").write_bytes(txt)
    a.data.joinpath("related.idx").write_bytes(struct.pack(f"<{len(idx)}I", *idx))
    print(f"{have} of {n} verses have related passages, {count} in all, related.txt {len(txt) // 1024} KB")


if __name__ == "__main__":
    main()
