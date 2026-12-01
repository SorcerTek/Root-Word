"""
Root Word - Shema file helpers, shared by the voice tools.

Writes one chapter of read-aloud audio in the layout the firmware reads
(see firmware/src/shema.h):

    <out>/shema/<voice>/voice.txt                            name, description, credit
    <out>/shema/<voice>/<book 01-66>/<chapter 001-150>.mp3   constant bit rate, mono
    <out>/shema/<voice>/<book 01-66>/<chapter 001-150>.tim   word start times

A voice engine reports when each of ITS tokens starts. Its tokens are not the
same as the words of kjv.txt ("heaven," may be two tokens, "LORD" may have been
spoken as "Lord"), so match_words() lines them up by their letters.
"""
import re
import struct
import subprocess
from pathlib import Path

MP3_KBPS = 48
MP3_RATE = 24000


def letters(s: str) -> str:
    return re.sub(r"[^a-z0-9]", "", s.lower())


def match_words(kjv_words, tokens):
    """kjv_words: the words of one verse, split on spaces as in kjv.txt.
    tokens: (text, start_seconds) from the voice engine, in order.
    Returns one start time in seconds per kjv word (None where nothing matched;
    fill_gaps() fixes those)."""
    out = []
    ti = 0
    for w in kjv_words:
        want = letters(w)
        start = None
        got = ""
        # Skip tokens with no letters (punctuation) before the word.
        while ti < len(tokens) and not letters(tokens[ti][0]):
            ti += 1
        j = ti
        while j < len(tokens) and len(got) < len(want):
            t = letters(tokens[j][0])
            if t:
                if start is None:
                    start = tokens[j][1]
                got += t
            j += 1
        if want and got == want:
            out.append(start)
            ti = j
            continue
        # No exact match (the voice said it differently): look a few tokens
        # ahead for one that starts this word...
        found = None
        for k in range(ti, min(ti + 4, len(tokens))):
            t = letters(tokens[k][0])
            if t and want and (want.startswith(t) or t.startswith(want)):
                found = k
                break
        if found is not None:
            out.append(tokens[found][1])
            got = letters(tokens[found][0])
            ti = found + 1
            # Take the rest of a word that the voice split into pieces.
            while ti < len(tokens):
                t = letters(tokens[ti][0])
                if not t or not want.startswith(got + t):
                    break
                got += t
                ti += 1
        elif ti < len(tokens) and letters(tokens[ti][0]):
            # ...or take the next token as this word, so the rest stays in step.
            out.append(tokens[ti][1])
            ti += 1
        else:
            out.append(None)
    return out


def fill_gaps(times, verse_start, verse_end):
    """Give words that found no token a time between their neighbours."""
    n = len(times)
    res = list(times)
    i = 0
    while i < n:
        if res[i] is not None:
            i += 1
            continue
        j = i
        while j < n and res[j] is None:
            j += 1
        lo = res[i - 1] if i > 0 else verse_start
        hi = res[j] if j < n else verse_end
        for k in range(i, j):
            res[k] = lo + (hi - lo) * (k - i + 1) / (j - i + 1)
        i = j
    return res


def write_tim(path: Path, records):
    """records: (verse_index, word_index, start_ms) in reading order."""
    path.parent.mkdir(parents=True, exist_ok=True)
    data = b"SHT1" + struct.pack("<I", len(records))
    data += b"".join(struct.pack("<HHI", v, w, int(ms)) for v, w, ms in records)
    path.write_bytes(data)


def write_mp3(path: Path, wav: Path, filt: str = None, ffmpeg: str = "ffmpeg"):
    """Encode a WAV as constant bit rate mono MP3 (the firmware seeks by byte offset).
    filt: an optional ffmpeg audio filter (for example a voice's pitch/EQ)."""
    path.parent.mkdir(parents=True, exist_ok=True)
    cmd = [ffmpeg, "-loglevel", "error", "-y", "-i", str(wav)]
    if filt:
        cmd += ["-af", filt]
    cmd += ["-ac", "1", "-ar", str(MP3_RATE), "-codec:a", "libmp3lame", "-b:a", f"{MP3_KBPS}k", "-write_xing", "0",
            "-id3v2_version", "0", "-map_metadata", "-1", "-f", "mp3", str(path)]
    subprocess.run(cmd, check=True)


def write_voice_info(out: Path, voice: str, name: str, about: str, credit: str):
    """voice.txt: the name shown in Settings, one line about the voice, and the
    credit shown on the About page."""
    d = out / "shema" / voice
    d.mkdir(parents=True, exist_ok=True)
    (d / "voice.txt").write_text(f"{name}\n{about}\n{credit}\n", encoding="utf-8")


def chapter_paths(out: Path, voice: str, book: int, chapter: int):
    """book: 0-based, chapter: 1-based."""
    d = out / "shema" / voice / f"{book + 1:02d}"
    return d / f"{chapter:03d}.mp3", d / f"{chapter:03d}.tim"


if __name__ == "__main__":
    # Quick self-test of the word matching.
    words = "In the beginning God created the heaven and the earth.".split(" ")
    toks = [("In", 0.1), ("the", 0.3), ("beginning", 0.4), ("God", 1.0), ("created", 1.3), ("the", 1.8),
            ("heaven", 1.9), ("and", 2.3), ("the", 2.5), ("earth", 2.6), (".", 3.0)]
    print(match_words(words, toks))
    words = "The LORD is my shepherd; I shall not want.".split(" ")
    toks = [("The", 0.4), ("Lord", 0.54), ("is", 0.93), ("my", 1.0), ("shep", 1.2), ("herd", 1.4), (";", 1.6),
            ("I", 1.9), ("shall", 2.0), ("not", 2.3), ("want", 2.5), (".", 2.9)]
    t = match_words(words, toks)
    print(t)
    words = "Selah. Thou art".split(" ")
    toks = [("Sela", 0.1), ("Thou", 0.6), ("art", 0.9)]
    t = match_words(words, toks)
    print(t, fill_gaps(t, 0.0, 1.2))
