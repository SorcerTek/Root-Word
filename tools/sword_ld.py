"""Read SWORD lexicon/dictionary modules (RawLD and zLD): yields (key, text)."""
import struct, zlib
from pathlib import Path

def rawld(base):
    idx = Path(str(base) + ".idx").read_bytes(); dat = Path(str(base) + ".dat").read_bytes()
    for i in range(0, len(idx), 6):
        off, size = struct.unpack("<IH", idx[i:i + 6])
        rec = dat[off:off + size]
        k, _, body = rec.partition(b"\n")
        yield k.rstrip(b"\r").decode("utf-8", "replace"), body.decode("utf-8", "replace")

def zld(base):
    idx = Path(str(base) + ".idx").read_bytes(); dat = Path(str(base) + ".dat").read_bytes()
    zdx = Path(str(base) + ".zdx").read_bytes(); zdt = Path(str(base) + ".zdt").read_bytes()
    cache = {}
    def block(n):
        if n not in cache:
            off, size = struct.unpack("<II", zdx[n * 8:n * 8 + 8])
            raw = zlib.decompress(zdt[off:off + size])
            cnt = struct.unpack("<I", raw[:4])[0]
            ents = [struct.unpack("<II", raw[4 + 8 * j:12 + 8 * j]) for j in range(cnt)]
            cache.clear(); cache[n] = [raw[o:o + s] for o, s in ents]
        return cache[n]
    for i in range(0, len(idx), 8):
        off, size = struct.unpack("<II", idx[i:i + 8])
        rec = dat[off:off + size]
        k, _, rest = rec.partition(b"\n")
        if len(rest) < 8: continue
        bn, en = struct.unpack("<II", rest[:8])
        body = block(bn)[en].rstrip(b"\x00")
        yield k.rstrip(b"\r").decode("utf-8", "replace"), body.decode("utf-8", "replace")
