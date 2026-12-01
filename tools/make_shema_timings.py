"""
Root Word - make Lamplight word timings for a Shema voice that was recorded
by a person (not made by a voice engine), by forced alignment.

For each chapter MP3 it lines the audio up with the chapter's KJV text and
writes <book>/<chapter>.tim beside the MP3 (SHT1 format, see shema_files.py):
for every word of every verse, when it starts, in milliseconds from the start
of the file.

Recorded readings say more than the verses: the narrator introduces the
chapter ("Genesis, chapter one"), reads Psalm titles and the Hebrew letters of
Psalm 119, and some files end with a notice about the recording. Those are
matched to a "star" token that stands for any speech, so they don't pull the
verses out of line.

Model: torchaudio's MMS_FA (Meta's MMS forced-alignment model, CPU is fine).

    python make_shema_timings.py --voice C:\\rootword-work\\audio\\kjv-audiotreasure
        --data C:\\rootword-work\\data [--only 1:1,19:23,43:1] [--ffmpeg PATH]

--data holds kjv.txt, books.tsv, chapters.bin and headings.txt from the data
pack. Chapters that already have a .tim are skipped, so a stopped run can be
started again. Progress goes to <voice>/timings-log.txt.
"""
import argparse
import re
import struct
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
import torch
import torchaudio
import torchaudio.functional as F

RATE = 16000
CHUNK_S = 30   # the model hears the audio in pieces of this length...
CONTEXT_S = 1  # ...with this much extra on each side, dropped afterwards


def load_pack(data: Path):
    verses = data.joinpath("kjv.txt").read_text(encoding="utf-8").split("\n")
    raw = data.joinpath("chapters.bin").read_bytes()
    first = list(struct.unpack(f"<{len(raw) // 4}I", raw))
    books = []
    for line in data.joinpath("books.tsv").read_text(encoding="utf-8").splitlines():
        if line.startswith("#") or not line.strip():
            continue
        f = line.split("\t")
        books.append((f[2], int(f[5]), int(f[6])))  # name, first chapter, chapters
    headed = set()
    hp = data / "headings.txt"
    if hp.exists():
        for line in hp.read_text(encoding="utf-8").splitlines():
            f = line.split("\t")
            if len(f) >= 2 and f[0].isdigit():
                headed.add(int(f[0]))
    return verses, first, books, headed


def spoken(word: str) -> str:
    """The letters of a kjv.txt word as the model spells speech (a-z and ')."""
    w = word.lower().replace("\u2019", "'")
    return re.sub(r"[^a-z']", "", w).strip("'")


def decode_mp3(path: Path, ffmpeg: str) -> torch.Tensor:
    out = subprocess.run(
        [ffmpeg, "-loglevel", "error", "-i", str(path), "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"],
        check=True, capture_output=True).stdout
    a = np.frombuffer(out, dtype=np.int16).astype(np.float32) / 32768.0
    return torch.from_numpy(a.copy()).unsqueeze(0)


def emissions(model, wave: torch.Tensor) -> tuple:
    """Run the model over the whole file in overlapping pieces. Returns
    (log-probabilities [1, frames, tokens], seconds per frame)."""
    n = wave.shape[1]
    step, ctx = CHUNK_S * RATE, CONTEXT_S * RATE
    parts = []
    frame_s = None
    with torch.inference_mode():
        for s in range(0, n, step):
            a, b = max(0, s - ctx), min(n, s + step + ctx)
            em, _ = model(wave[:, a:b])
            fr = em.shape[1] / ((b - a) / RATE)  # frames per second
            if frame_s is None:
                # The frame length of a full piece. (Taking it from the last, short
                # piece made every time in the chapter up to 2% too late.)
                frame_s = 1.0 / fr
            lo = int(round((s - a) / RATE * fr))
            hi = lo + int(round((min(n, s + step) - s) / RATE * fr))
            parts.append(em[:, lo:hi])
    em = torch.cat(parts, dim=1)
    return torch.log_softmax(em, dim=-1), frame_s


def align_chapter(model, dictionary, star, wave, verse_words, headed_flags):
    """verse_words: list (per verse) of kjv words. headed_flags: per verse, True if
    a title is read before it. Returns records (verse, word, ms)."""
    tokens = [star]  # the narrator's introduction
    spans = []       # per kjv word: (first token index, token count) or None
    for v, words in enumerate(verse_words):
        if v > 0 and headed_flags[v]:
            tokens.append(star)
        for w in words:
            sp = spoken(w)
            ids = [dictionary[c] for c in sp if c in dictionary]
            if not ids:
                spans.append(None)
                continue
            spans.append((len(tokens), len(ids)))
            tokens.extend(ids)
    tokens.append(star)  # anything after the last verse

    em, frame_s = emissions(model, wave)
    targets = torch.tensor([tokens], dtype=torch.int32)
    if em.shape[1] < len(tokens):
        raise RuntimeError("audio shorter than the text")
    path, scores = F.forced_align(em, targets, blank=0)
    spans_t = F.merge_tokens(path[0], scores[0].exp(), blank=0)  # one span per target token, in order
    tok_start = [sp.start for sp in spans_t]
    if len(tok_start) != len(tokens):
        raise RuntimeError(f"aligner gave {len(tok_start)} tokens for {len(tokens)}")
    records = []
    k = 0
    last_ms = 0
    for v, words in enumerate(verse_words):
        for wi in range(len(words)):
            sp = spans[k]
            k += 1
            if sp is None or tok_start[sp[0]] is None:
                ms = last_ms  # punctuation-only "word": same time as the one before
            else:
                ms = int(tok_start[sp[0]] * frame_s * 1000)
            ms = max(ms, last_ms)
            records.append((v, wi, ms))
            last_ms = ms
    return records


def write_tim(path: Path, records):
    data = b"SHT1" + struct.pack("<I", len(records))
    data += b"".join(struct.pack("<HHI", v, w, int(ms)) for v, w, ms in records)
    tmp = path.with_suffix(".tim.part")
    tmp.write_bytes(data)
    tmp.replace(path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--voice", required=True, type=Path, help="voice folder (with 01..66 inside)")
    ap.add_argument("--data", required=True, type=Path, help="folder with kjv.txt, books.tsv, chapters.bin")
    ap.add_argument("--only", default="", help="book:chapter list, 1-based, e.g. 1:1,19:23")
    ap.add_argument("--ffmpeg", default="ffmpeg")
    ap.add_argument("--threads", type=int, default=0)
    ap.add_argument("--part", default="", help="k/n: only every n-th chapter starting at k (run n of these side by side)")
    ap.add_argument("--redo", action="store_true", help="also redo chapters that have a .tim")
    a = ap.parse_args()
    if a.threads:
        torch.set_num_threads(a.threads)

    verses, first, books, headed = load_pack(a.data)
    bundle = torchaudio.pipelines.MMS_FA
    model = bundle.get_model(with_star=True)
    model.eval()
    dictionary = bundle.get_dict(star="*")
    star = dictionary["*"]

    todo = []
    want = set()
    for s in filter(None, a.only.split(",")):
        b, c = s.split(":")
        want.add((int(b) - 1, int(c)))
    for bi, (name, fc, nch) in enumerate(books):
        for c in range(1, nch + 1):
            if want and (bi, c) not in want:
                continue
            todo.append((bi, c, name, fc + c - 1))

    if a.part:
        k, n = (int(x) for x in a.part.split("/"))
        todo = todo[k - 1::n]
    log = open(a.voice / ("timings-log.txt" if not a.part else f"timings-log-{a.part.replace('/', 'of')}.txt"), "a",
               encoding="utf-8")

    def say(msg):
        line = time.strftime("%Y-%m-%d %H:%M:%S ") + msg
        print(line, flush=True)
        log.write(line + "\n")
        log.flush()

    done = 0
    audio_s = 0.0
    t0 = time.time()
    say(f"start: {len(todo)} chapters, {torch.get_num_threads()} threads")
    for bi, c, name, ch in todo:
        mp3 = a.voice / f"{bi + 1:02d}" / f"{c:03d}.mp3"
        tim = mp3.with_suffix(".tim")
        if not mp3.exists():
            say(f"{name} {c}: no mp3, skipped")
            continue
        if tim.exists() and not a.redo:
            continue
        v0, v1 = first[ch], first[ch + 1]
        words = [verses[i].split(" ") for i in range(v0, v1)]
        flags = [(i in headed) for i in range(v0, v1)]
        try:
            ts = time.time()
            wave = decode_mp3(mp3, a.ffmpeg)
            recs = align_chapter(model, dictionary, star, wave, words, flags)
            write_tim(tim, recs)
            secs = wave.shape[1] / RATE
            audio_s += secs
            done += 1
            vstarts = [ms for v, w, ms in recs if w == 0]
            say(f"{name} {c}: {len(recs)} words, {v1 - v0} verses, audio {secs:.0f} s, took {time.time() - ts:.1f} s, "
                f"first word {vstarts[0] / 1000:.2f} s, last verse {vstarts[-1] / 1000:.2f} s")
        except Exception as e:  # keep going; the chapter is tried again next run
            say(f"{name} {c}: FAILED {e!r}")
    el = time.time() - t0
    if done:
        say(f"done: {done} chapters in {el / 60:.1f} min ({done / (el / 60):.2f} chapters/min, "
            f"{audio_s / el:.1f}x real time)")
    else:
        say("done: nothing to do")


if __name__ == "__main__":
    main()
