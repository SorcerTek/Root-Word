"""
Score Seek on the test questions (questions.tsv): how often the passage you mean
is the first result, in the top 3, or in the top 10.

    python run_eval.py <seek folder> <data pack folder> [-v] [--heldout]
"""
import re, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from seek_query import Seek  # noqa: E402


def load_questions(path):
    out = []
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        q, ans = line.split("\t")
        refs = []
        for a in ans.split(";"):
            m = re.match(r"\s*(.+?) (\d+):(\d+)(?:-(\d+))?\s*$", a)
            refs.append((m[1], int(m[2]), int(m[3]), int(m[4] or m[3])))
        out.append((q, refs))
    return out


def rank_of(sk, groups, refs):
    for r, g in enumerate(groups):
        b, c, lo, hi = g[:4]
        name = sk.names[b]
        for n, ch, a, z in refs:
            if n == name and ch == c and lo <= z and a <= hi:
                return r + 1
    return None


def main():
    sk = Seek(Path(sys.argv[1]), Path(sys.argv[2]))
    verbose = "-v" in sys.argv
    name = "heldout.tsv" if "--heldout" in sys.argv else "questions.tsv"
    qs = load_questions(Path(__file__).parent / name)
    for _, refs in qs:
        for n, *_ in refs:
            assert n in sk.names, n
    at1 = at3 = at10 = 0
    mrr = 0.0
    for q, refs in qs:
        g = sk.search(q)
        r = rank_of(sk, g, refs)
        at1 += r == 1
        at3 += r is not None and r <= 3
        at10 += r is not None and r <= 10
        mrr += 1 / r if r else 0
        if verbose:
            print(f"{r if r else '-':>3}  {q}")
            if not r or r > 3:
                print("       got: " + ", ".join(sk.ref(x) for x in g[:5]))
    n = len(qs)
    print(f"{n} questions: first {at1} ({100*at1//n}%), top 3 {at3} ({100*at3//n}%), "
          f"top 10 {at10} ({100*at10//n}%), MRR {mrr/n:.3f}")


if __name__ == "__main__":
    main()
