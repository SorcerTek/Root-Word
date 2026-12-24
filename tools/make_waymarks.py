"""
Waymarks, the places: which words of the KJV name a place, and where it was.

    python make_waymarks.py <rootword data folder> <OpenBible geocoding folder>

The places, their verses and how sure scholars are come from OpenBible.info's
Bible Geocoding Data (CC BY 4.0, https://github.com/openbibleinfo/Bible-Geocoding-Data):
ancient.jsonl and modern.jsonl. Its OpenStreetMap outlines (ODbL) are not used,
only one point for each place.

Writes places.txt/.idx (one line per place) and placewords.txt/.idx (one line per
verse); FORMAT.md describes both.
"""
import argparse
import difflib
import json
import re
import struct
from collections import Counter, defaultdict
from pathlib import Path

LITTLE = {"the", "of", "and", "in", "at", "by", "to", "unto", "a", "from"}
# What a place is called on the map, by its kind.
KIND = {"settlement": "town", "settlement and spring": "town", "region": "region", "natural area": "region",
        "people group": "region", "mountain": "mountain", "hill": "mountain", "mountain range": "mountain",
        "mountain ridge": "mountain", "river": "river", "wadi": "river", "canal": "river", "body of water": "water",
        "pool": "water", "spring": "water", "well": "water", "island": "island", "valley": "valley"}

# Places the KJV writes in small letters, so the data does not count them as names there.
SMALL = {"Salt Sea": ["salt sea", "east sea", "former sea", "sea of the plain"],
         "Great Sea": ["great sea", "uttermost sea", "utmost sea", "hinder sea"],
         "Valley of Salt": ["valley of salt"]}


def plain(s):
    return re.sub(r"[^a-z]", "", s.lower())


def write(folder, name, lines):
    txt, idx = bytearray(), [0]
    for line in lines:
        txt += line.encode() + b"\n"
        idx.append(len(txt))
    folder.joinpath(name + ".txt").write_bytes(txt)
    folder.joinpath(name + ".idx").write_bytes(struct.pack(f"<{len(idx)}I", *idx))
    print(f"{name}.txt {len(txt) // 1024} KB, {len(lines)} lines")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("data", type=Path)
    ap.add_argument("geo", type=Path)
    ap.add_argument("--missed", action="store_true", help="list the place mentions not found in the KJV's words")
    a = ap.parse_args()

    raw = a.data.joinpath("chapters.bin").read_bytes()
    first = struct.unpack(f"<{len(raw) // 4}I", raw)
    n = first[-1]
    kjv = a.data.joinpath("kjv.txt").read_text(encoding="utf-8").split("\n")[:n]
    books = {}
    for line in a.data.joinpath("books.tsv").read_text(encoding="utf-8").splitlines():
        if line.strip() and not line.startswith("#"):
            f = line.split("\t")
            books[f[1]] = int(f[5])

    def verse(osis):
        b, c, v = osis.split(".")
        g = books[b] + int(c) - 1
        i = first[g] + int(v) - 1
        return i if i < first[g + 1] else None

    ancient = [json.loads(x) for x in a.geo.joinpath("ancient.jsonl").read_text(encoding="utf-8").splitlines()]
    modern = {m["id"]: m for m in map(json.loads, a.geo.joinpath("modern.jsonl").read_text(encoding="utf-8").splitlines())}

    def spots(p):
        """Where it may have been, likeliest first: (score, lon, lat, modern name)."""
        out = []
        for i in p.get("identifications", []):
            for r in i.get("resolutions", []):
                if not r.get("lonlat"):
                    continue
                lon, lat = map(float, r["lonlat"].split(","))
                m = modern.get(r.get("modern_basis_id"), {})
                out.append((r.get("best_path_score", i.get("score", {}).get("time_total", 0)), lon, lat, m.get("friendly_id", "")))
        out.sort(key=lambda s: -s[0])
        keep = []
        for s in out:
            if s[0] > 0 and all(abs(s[1] - k[1]) + abs(s[2] - k[2]) > 0.02 for k in keep):
                keep.append(s)
        return keep[:4]

    hits = defaultdict(list)          # verse -> (first word, last word, place)
    places, missed, found, guessed = [], [], 0, {}
    for p in ancient:
        names = Counter({k: v for k, v in p.get("translation_name_counts", {}).items()})
        base = re.sub(r" \d+$", "", p["friendly_id"])
        forms = sorted({tuple(plain(w) for w in re.split(r"[\s-]+", x) if plain(w)) for x in [*names, base]}, key=lambda t: (-len(t), t))
        forms = [f for f in forms if f and any(w not in LITTLE for w in f)]
        joined = {"".join(f) for f in forms}
        verses, spelt = [], Counter()
        for v in p.get("verses", []):
            small = [x.split() for x in SMALL.get(p["friendly_id"], [])]
            if "kjv" not in v.get("translations", []) and not small:
                continue
            i = verse(v.get("alternate_verses", {}).get("kjv", v["osis"]))
            if i is None:
                continue
            words = kjv[i].split(" ")
            low = [plain(re.sub(r"[’']s?\W*$", "", w)) for w in words]
            got = []
            for f in forms:             # the name as some translation spells it, over one word or several
                for k in range(len(words) - len(f) + 1):
                    if tuple(low[k:k + len(f)]) == f and any(w[:1].isupper() for w in (re.sub(r"^\W+", "", x) for x in words[k:k + len(f)])):
                        if not any(x <= k + len(f) - 1 and k <= y for x, y in got):
                            got.append((k, k + len(f) - 1))
            for f in small:
                got += [(k, k + len(f) - 1) for k in range(len(words)) if low[k:k + len(f)] == f]
            if not got and "kjv" not in v.get("translations", []):
                continue
            if not got:                 # the KJV's own spelling: the capitalised word most like the name
                best = (0.0, None)
                for k, w in enumerate(words):
                    if not re.sub(r"^\W+", "", w)[:1].isupper() or len(low[k]) < 3 or low[k] in LITTLE:
                        continue
                    for m in (1, 2):
                        s = "".join(low[k:k + m])
                        r = max(difflib.SequenceMatcher(None, s, j).ratio() for j in joined)
                        if r > best[0]:
                            best = (r, (k, min(k + m, len(words)) - 1))
                if best[0] >= 0.7:
                    x, y = best[1]
                    got = [(x, x if low[y] in LITTLE else y)]
                    guessed[(p["friendly_id"], ' '.join(words[best[1][0]:best[1][1] + 1]))] = round(best[0], 2)
            if got:
                found += 1
                verses.append(i)
                for x, y in got:
                    hits[i].append((x, y, len(places)))
                    spelt[" ".join(re.sub(r"^\W+|[’']s?\W*$|\W+$", "", w) for w in words[x:y + 1])] += 1
            else:
                missed.append(f"{p['friendly_id']}\t{v['readable']}\t{kjv[i][:110]}")
        if not verses:
            continue
        at = spots(p)
        kind = next((KIND[t] for t in p.get("types", []) if t in KIND), "place")
        # 3 = agreed, 2 = likely, 1 = one of several guesses, 0 = nobody knows. A close
        # second guess takes a place down to 1.
        rival = len(at) > 1 and at[1][0] > 0.6 * at[0][0]
        sure = 0 if not at else 1 if rival or at[0][0] < 200 else 3 if at[0][0] >= 500 else 2
        # Named as the KJV most often spells it, but "Shunem" rather than "Shunammite".
        name = max(spelt, key=lambda w: (round(difflib.SequenceMatcher(None, plain(w), plain(base)).ratio(), 1), spelt[w]))
        name = name[0].upper() + name[1:]
        places.append("|".join([name, kind, str(sure),
                                ";".join(f"{lon:.4f},{lat:.4f},{s},{m.replace(';', ' ').replace('|', ' ')}" for s, lon, lat, m in at),
                                ",".join(map(str, sorted(set(verses))))]))

    lines = []
    for v in range(n):
        # The longer name wins where two places claim the same words; the same words can have two places.
        rows, taken = [], {}
        for x, y, p in sorted(hits[v], key=lambda h: h[0] - h[1]):
            if any(k in taken and taken[k] != (x, y) for k in range(x, y + 1)):
                continue
            for k in range(x, y + 1):
                taken[k] = (x, y)
            rows.append((x, y, p))
        lines.append(",".join(f"{x}-{y}:{p}" for x, y, p in sorted(rows)))
    write(a.data, "places", places)
    write(a.data, "placewords", lines)
    print(f"{found} mentions found, {len(missed)} not; {sum(bool(x) for x in lines)} verses name a place;",
          "places by how sure:", dict(Counter(x.split("|")[2] for x in places)))
    if a.missed:
        print("\n".join(missed))
        for (p, w), r in sorted(guessed.items(), key=lambda g: g[1]):
            print(f"{r}\t{p}\t{w}")


if __name__ == "__main__":
    main()
