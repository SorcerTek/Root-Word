"""
Score Seek's printed results (from the app's tool/seek_cli.dart, or seek_query.py)
against a question file:  python score_output.py <questions.tsv> <output.txt> [-v]
The output has each question on a line, then its results on the next ("   Book c:v, Book c:v-w, ...").
"""
import re, sys
from run_eval import load_questions


def main():
    qs = load_questions(sys.argv[1])
    lines = open(sys.argv[2], encoding="utf-8").read().splitlines()
    got = {}
    for i in range(0, len(lines) - 1, 2):
        got[lines[i]] = [x.strip() for x in lines[i + 1].split(",") if x.strip()]
    a1 = a3 = a10 = 0
    mrr = 0.0
    for q, refs in qs:
        r = None
        for k, res in enumerate(got.get(q, [])):
            m = re.match(r"(.+?) (\d+):(\d+)(?:-(\d+))?$", res)
            n, c, lo, hi = m[1], int(m[2]), int(m[3]), int(m[4] or m[3])
            if any(n == bn and c == bc and lo <= z and a <= hi for bn, bc, a, z in refs):
                r = k + 1
                break
        a1 += r == 1
        a3 += bool(r and r <= 3)
        a10 += bool(r and r <= 10)
        mrr += 1 / r if r else 0
        if "-v" in sys.argv and r != 1:
            print(f"{r or '-':>3} {q}")
    n = len(qs)
    print(f"{n} questions: first {a1} ({100 * a1 // n}%), top 3 {a3} ({100 * a3 // n}%), "
          f"top 10 {a10} ({100 * a10 // n}%), MRR {mrr / n:.3f}")


if __name__ == "__main__":
    main()
