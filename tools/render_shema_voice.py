"""
Root Word - render a whole Shema voice with Kokoro (open text-to-speech, Apache 2.0).

For every chapter of the KJV it speaks each verse (and any Psalm title before
it), joins them with a short pause, and writes, in the layout the firmware
reads (see shema_files.py):

    <out>/<voice>/<book 01-66>/<chapter 001-150>.mp3   CBR mono, 24 kHz, 48 kbps
    <out>/<voice>/<book 01-66>/<chapter 001-150>.tim   word start times for Lamplight

Word times come straight from Kokoro (its token timestamps), lined up with the
words of kjv.txt by shema_files.match_words(). Each verse is spoken on its own,
which keeps the voice steady through long chapters.

Voices (the settings of the samples Marvin picked, from render_round2.py):

    bella    Kokoro af_bella, speed 0.9
    george   Kokoro bm_george + bm_lewis blend, speed 0.85, pitched down
             1.75 semitones + warmth EQ ("george+lewis-deep")
    lewis    Kokoro bm_george on its own, speed 0.85
    nevaeh   Kokoro af_heart, speed 0.9 ("young-us-kokoro-af_heart")
    ruby     Piper en_GB-vctk-medium, VCTK speaker p265 (Scottish woman, Ross),
             length scale 1.12. Piper gives no word times, so Ruby's chapters
             get only the .mp3 here; make_shema_timings.py adds the .tim
             afterwards by forced alignment.

    python render_shema_voice.py --voice bella --out C:\\rootword-work\\render
        --data C:\\rootword-work\\data [--only 1:1,19:23,43:1] [--ffmpeg PATH]

Chapters that already have both files are skipped, so a stopped run carries on.
Progress goes to <out>/<voice>/render-log.txt.
"""
import argparse
import re
import struct
import sys
import time
from pathlib import Path

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).parent))
import shema_files as sh  # noqa: E402

SR = 24000          # Kokoro's sample rate
VERSE_GAP = 0.7     # silence between verses (s)
TITLE_GAP = 0.9     # after a Psalm title
LEAD = 0.4          # silence at the start of the chapter

SEMI = -1.75
R = 2 ** (SEMI / 12)
DEEP = (f"asetrate={int(SR * R)},aresample={SR},atempo={1 / R:.5f},"
        "equalizer=f=220:t=q:w=1.0:g=3,equalizer=f=3500:t=q:w=1.2:g=-2,highshelf=f=9000:g=-3")

VOICES = {
    "bella": dict(folder="kokoro-bella", voices=["af_bella"], speed=0.9, filt=None,
                  name="Bella", about="A young American woman, clear and gentle (Kokoro).",
                  credit="Voice: Kokoro-82M af_bella (Apache 2.0), hexgrad."),
    "george": dict(folder="kokoro-george", voices=["bm_george", "bm_lewis"], speed=0.85, filt=DEEP,
                   name="George", about="A deep, warm British man (Kokoro).",
                   credit="Voice: Kokoro-82M bm_george + bm_lewis (Apache 2.0), hexgrad."),
    "lewis": dict(folder="kokoro-lewis", voices=["bm_george"], speed=0.85, filt=None,
                  name="Lewis", about="A warm British man (Kokoro).",
                  credit="Voice: Kokoro-82M bm_george (Apache 2.0), hexgrad."),
    "nevaeh": dict(folder="kokoro-nevaeh", voices=["af_heart"], speed=0.9, filt=None,
                  name="Nevaeh", about="A young American woman, warm and soft (Kokoro).",
                  credit="Voice: Kokoro-82M af_heart (Apache 2.0), hexgrad."),
    "ruby": dict(folder="vctk-ruby", engine="piper", speaker="p265", length_scale=1.12, filt=None,
                 name="Ruby", about="A young Scottish woman from Ross, soft and clear (Piper).",
                 credit="Voice: Piper en_GB-vctk-medium p265; CSTR VCTK Corpus, University of "
                        "Edinburgh (CC BY 4.0)."),
    # Marvin's pick: one semitone deeper (formant preserved), read at 0.85 of the first render (length 1.11 / 0.85 = 1.31).
    "danny": dict(folder="vctk-danny", engine="piper", speaker="p298", length_scale=1.31,
                  noise_scale=0.8, noise_w=1.0,  # Marvin's pick: "story 2", more storytelling
                  filt="rubberband=pitch=0.943874:formant=preserved:pitchq=quality",
                  name="Danny", about="An Irish man, warm and unhurried (VCTK).",
                  credit="Voice: Piper en_GB-vctk-medium p298; CSTR VCTK Corpus, University of "
                         "Edinburgh (CC BY 4.0)."),
}

MODELS = Path(__file__).parent / "models" / "piper"


def speakable(t: str) -> str:
    t = t.replace("\u2019", "'").replace("\u2013", ", ").replace("\u2014", ", ")
    t = re.sub(r"\bLORD'S\b", "Lord's", t)
    t = re.sub(r"\bLORD\b", "Lord", t)
    t = re.sub(r"\bGOD\b", "God", t)
    return t


def load_pack(data: Path):
    verses = data.joinpath("kjv.txt").read_text(encoding="utf-8").split("\n")
    raw = data.joinpath("chapters.bin").read_bytes()
    first = list(struct.unpack(f"<{len(raw) // 4}I", raw))
    books = []
    for line in data.joinpath("books.tsv").read_text(encoding="utf-8").splitlines():
        if line.startswith("#") or not line.strip():
            continue
        f = line.split("\t")
        books.append((f[2], int(f[5]), int(f[6])))
    titles = {}
    hp = data / "headings.txt"
    if hp.exists():
        for line in hp.read_text(encoding="utf-8").splitlines():
            f = line.split("\t")
            if len(f) >= 3 and f[0].isdigit() and f[1] in ("psalm", "acrostic"):
                titles[int(f[0])] = f[2]
    return verses, first, books, titles


def resample(a, sr):
    if sr == SR:
        return a.astype(np.float32)
    x = np.linspace(0, len(a), int(len(a) * SR / sr), endpoint=False)
    return np.interp(x, np.arange(len(a)), a).astype(np.float32)


def make_piper(cfg):
    import json
    from piper import PiperVoice, SynthesisConfig
    model = MODELS / "en_GB-vctk-medium.onnx"
    voice = PiperVoice.load(str(model))
    ids = json.loads(model.with_suffix(".onnx.json").read_text(encoding="utf-8"))["speaker_id_map"]
    # noise_scale / noise_w: more rise and fall, and a freer rhythm (Piper's
    # defaults are 0.667 and 0.8); Danny's storytelling uses 0.8 and 1.0.
    syn = SynthesisConfig(speaker_id=ids[cfg["speaker"]], length_scale=cfg["length_scale"],
                          noise_scale=cfg.get("noise_scale"), noise_w_scale=cfg.get("noise_w"))

    def synth(text):
        chunks = [resample(c.audio_float_array, c.sample_rate) for c in voice.synthesize(text, syn_config=syn)]
        return (np.concatenate(chunks) if chunks else np.zeros(0, np.float32)), []
    return synth


def make_synth(cfg):
    if cfg.get("engine") == "piper":
        return make_piper(cfg)
    import torch
    from kokoro import KPipeline
    lang = cfg["voices"][0][0]
    pipe = KPipeline(lang_code=lang, repo_id="hexgrad/Kokoro-82M")
    vs = cfg["voices"]
    voice = vs[0] if len(vs) == 1 else torch.stack([pipe.load_voice(x) for x in vs]).mean(0)

    def synth(text):
        chunks, toks, off = [], [], 0.0
        for r in pipe(text, voice=voice, speed=cfg["speed"]):
            a = np.asarray(r.audio, dtype=np.float32)
            for t in (r.tokens or []):
                if t.start_ts is not None:
                    toks.append((t.text, off + t.start_ts))
            chunks.append(a)
            off += len(a) / SR
        audio = np.concatenate(chunks) if chunks else np.zeros(0, np.float32)
        return audio, toks
    return synth


def silence(s):
    return np.zeros(int(SR * s), np.float32)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--voice", required=True, choices=sorted(VOICES))
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--data", required=True, type=Path)
    ap.add_argument("--only", default="", help="book:chapter list, 1-based, e.g. 1:1,19:23")
    ap.add_argument("--ffmpeg", default="ffmpeg")
    ap.add_argument("--threads", type=int, default=0)
    a = ap.parse_args()
    cfg = VOICES[a.voice]
    if a.threads:
        import torch
        torch.set_num_threads(a.threads)

    verses, first, books, titles = load_pack(a.data)
    root = a.out / cfg["folder"]
    root.mkdir(parents=True, exist_ok=True)
    (root / "voice.txt").write_text(f"{cfg['name']}\n{cfg['about']}\n{cfg['credit']}\n", encoding="utf-8")
    tmp = root / "_tmp"
    tmp.mkdir(exist_ok=True)
    log = open(root / "render-log.txt", "a", encoding="utf-8")

    def say(msg):
        line = time.strftime("%Y-%m-%d %H:%M:%S ") + msg
        print(line, flush=True)
        log.write(line + "\n")
        log.flush()

    want = set()
    for s in filter(None, a.only.split(",")):
        b, c = s.split(":")
        want.add((int(b) - 1, int(c)))

    piper = cfg.get("engine") == "piper"
    synth = make_synth(cfg)
    synth("Warm up.")
    done, audio_s, t0 = 0, 0.0, time.time()
    say(f"start: voice {a.voice}")
    for bi, (name, fc, nch) in enumerate(books):
        for c in range(1, nch + 1):
            if want and (bi, c) not in want:
                continue
            d = root / f"{bi + 1:02d}"
            mp3, tim = d / f"{c:03d}.mp3", d / f"{c:03d}.tim"
            if mp3.exists() and (tim.exists() or piper):
                continue
            ch = fc + c - 1
            v0, v1 = first[ch], first[ch + 1]
            try:
                ts = time.time()
                parts = [silence(LEAD)]
                pos = LEAD
                records = []
                d.mkdir(parents=True, exist_ok=True)
                for vi in range(v0, v1):
                    if vi in titles:  # Psalm title, or the Hebrew letter in Psalm 119
                        ta, _ = synth(speakable(titles[vi]))
                        parts += [ta, silence(TITLE_GAP)]
                        pos += len(ta) / SR + TITLE_GAP
                    words = verses[vi].split(" ")
                    va, toks = synth(speakable(verses[vi]))
                    vstart, vend = pos, pos + len(va) / SR
                    if not piper:
                        times = sh.match_words(words, [(t, pos + s) for t, s in toks])
                        times = sh.fill_gaps(times, vstart, vend)
                        for wi, tt in enumerate(times):
                            records.append((vi - v0, wi, int(round(tt * 1000))))
                    parts += [va, silence(VERSE_GAP)]
                    pos = vend + VERSE_GAP
                # times never go backwards
                for k in range(1, len(records)):
                    if records[k][2] < records[k - 1][2]:
                        records[k] = (records[k][0], records[k][1], records[k - 1][2])
                wav = tmp / f"{bi + 1:02d}-{c:03d}.wav"
                sf.write(wav, np.concatenate(parts), SR, subtype="PCM_16")
                part = mp3.with_suffix(".mp3.part")
                sh.write_mp3(part, wav, filt=cfg["filt"], ffmpeg=a.ffmpeg)
                if not piper:
                    sh.write_tim(tim.with_suffix(".tim.part"), records)
                part.replace(mp3)
                if not piper:
                    tim.with_suffix(".tim.part").replace(tim)
                wav.unlink()
                secs = pos
                audio_s += secs
                done += 1
                say(f"{name} {c}: {v1 - v0} verses, {len(records)} word times, audio {secs:.0f} s, "
                    f"took {time.time() - ts:.1f} s")
            except Exception as e:  # keep going; it is tried again next run
                say(f"{name} {c}: FAILED {e!r}")
    el = time.time() - t0
    if done:
        say(f"done: {done} chapters in {el / 60:.1f} min ({audio_s / el:.1f}x real time)")
    else:
        say("done: nothing to do")


if __name__ == "__main__":
    main()
