"""
Root Word - the Mac (and phone) app's "meaning" search: a small sentence model
that turns a question into a list of numbers (a vector), and the vector of every
KJV verse, worked out once here. Seek then joins the verses whose meaning is
closest to the question into its other lists.

Writes into <out>/ (the data pack's seek/ folder):
  meaning.bin   the model's weights (format RWM1, below), int8 per row
  meaning.txt   its word-piece vocabulary
  mvec.bin      every verse's vector (format SKM1: u32 verses, u16 dims, then int8 rows, then f32 scale per row)

    python make_meaning_model.py <data pack folder> <out folder> [model name]

RWM1: "RWM1", u32 layers, hidden, heads, intermediate, vocab, max positions,
u8 pooling (0 = mean, 1 = first token), u8 lowercase, u16 prefix length, the
query prefix (utf-8), then the tensors in order. An int8 matrix is rows*cols
int8 then rows f32 scales; a f32 tensor is its values. Order: word embeddings
(int8), position embeddings (f32), token type 0 (f32), embedding norm weight and
bias, then for each layer: query, key, value, attention output (int8 matrix +
f32 bias each), attention norm weight and bias, intermediate (int8 + bias),
output (int8 + bias), output norm weight and bias.
"""
import re, struct, sys
from pathlib import Path

import numpy as np
import torch
from transformers import AutoModel, AutoTokenizer

MODELS = {
    # name: (query prefix, pooling)
    "sentence-transformers/multi-qa-MiniLM-L6-cos-v1": ("", 0),
    "sentence-transformers/all-MiniLM-L6-v2": ("", 0),
    "BAAI/bge-small-en-v1.5": ("Represent this sentence for searching relevant passages: ", 1),
    "BAAI/bge-base-en-v1.5": ("Represent this sentence for searching relevant passages: ", 1),
}


# The verses are read in today's English before they are turned into vectors, so
# the model (trained on modern text) sees "you give to the poor in secret", not
# "thou doest alms". Only for the vectors: the Bible text itself is unchanged.
MODERN = {"thee": "you", "thou": "you", "thy": "your", "thine": "your", "ye": "you", "hath": "has", "doth": "does",
          "art": "are", "shalt": "shall", "wilt": "will", "saith": "says", "alms": "charity", "verily": "truly",
          "unto": "to", "spake": "spoke", "hast": "have", "dost": "do", "didst": "did", "canst": "can", "wast": "were",
          "shew": "show", "sheweth": "shows", "whither": "where", "hither": "here", "thither": "there",
          "wherefore": "why", "nay": "no", "yea": "yes", "brethren": "brothers", "begat": "fathered", "kine": "cows",
          "ass": "donkey", "raiment": "clothing", "victuals": "food", "betwixt": "between", "peradventure": "perhaps",
          "hearken": "listen", "charity": "love", "doest": "do", "doeth": "does", "seeth": "sees", "goeth": "goes"}


def modern(text):
    def rep(m):
        w = m.group(0)
        lw = w.lower()
        if lw in MODERN:
            r = MODERN[lw]
        elif len(lw) > 5 and lw.endswith("eth"):
            r = lw[:-3] + "s"  # "giveth" -> "gives"
        else:
            return w
        return r.capitalize() if w[0].isupper() else r
    return re.sub(r"[A-Za-z]+", rep, text)


def q8(m):
    m = np.asarray(m, np.float32)
    scale = np.abs(m).max(axis=1) / 127.0
    scale[scale == 0] = 1.0
    q = np.clip(np.round(m / scale[:, None]), -127, 127).astype(np.int8)
    return q.tobytes() + scale.astype(np.float32).tobytes()


def f32(t):
    return np.asarray(t, np.float32).tobytes()


def export(name, out):
    prefix, pooling = MODELS[name]
    tok = AutoTokenizer.from_pretrained(name)
    model = AutoModel.from_pretrained(name).eval()
    c = model.config
    sd = {k: v.detach().numpy() for k, v in model.state_dict().items()}
    b = bytearray(b"RWM1")
    b += struct.pack("<7I", c.num_hidden_layers, c.hidden_size, c.num_attention_heads, c.intermediate_size,
                     c.vocab_size, c.max_position_embeddings, 0)
    pb = prefix.encode()
    b += struct.pack("<BBH", pooling, 1, len(pb)) + pb
    b += q8(sd["embeddings.word_embeddings.weight"])
    b += f32(sd["embeddings.position_embeddings.weight"])
    b += f32(sd["embeddings.token_type_embeddings.weight"][0])
    b += f32(sd["embeddings.LayerNorm.weight"]) + f32(sd["embeddings.LayerNorm.bias"])
    for i in range(c.num_hidden_layers):
        p = f"encoder.layer.{i}."
        for part in ("attention.self.query", "attention.self.key", "attention.self.value", "attention.output.dense"):
            b += q8(sd[p + part + ".weight"]) + f32(sd[p + part + ".bias"])
        b += f32(sd[p + "attention.output.LayerNorm.weight"]) + f32(sd[p + "attention.output.LayerNorm.bias"])
        b += q8(sd[p + "intermediate.dense.weight"]) + f32(sd[p + "intermediate.dense.bias"])
        b += q8(sd[p + "output.dense.weight"]) + f32(sd[p + "output.dense.bias"])
        b += f32(sd[p + "output.LayerNorm.weight"]) + f32(sd[p + "output.LayerNorm.bias"])
    (out / "meaning.bin").write_bytes(bytes(b))
    vocab = sorted(tok.get_vocab().items(), key=lambda x: x[1])
    (out / "meaning.txt").write_text("\n".join(w for w, _ in vocab) + "\n", encoding="utf-8")
    return tok, model, prefix, pooling


def embed(tok, model, pooling, texts, batch=128):
    out = []
    with torch.no_grad():
        for i in range(0, len(texts), batch):
            enc = tok(texts[i:i + batch], padding=True, truncation=True, max_length=256, return_tensors="pt")
            h = model(**enc).last_hidden_state
            if pooling == 1:
                v = h[:, 0]
            else:
                m = enc["attention_mask"].unsqueeze(-1).float()
                v = (h * m).sum(1) / m.sum(1)
            out.append(torch.nn.functional.normalize(v, dim=-1).numpy())
    return np.concatenate(out)


def main():
    data, out = Path(sys.argv[1]), Path(sys.argv[2])
    name = sys.argv[3] if len(sys.argv) > 3 else "BAAI/bge-base-en-v1.5"
    out.mkdir(parents=True, exist_ok=True)
    tok, model, prefix, pooling = export(name, out)
    verses = [modern(v) for v in data.joinpath("kjv.txt").read_text(encoding="utf-8").split("\n")[:31102]]
    E = embed(tok, model, pooling, verses)
    scale = np.abs(E).max(axis=1) / 127.0
    q = np.clip(np.round(E / scale[:, None]), -127, 127).astype(np.int8)
    (out / "mvec.bin").write_bytes(b"SKM1" + struct.pack("<IH", *E.shape) + q.tobytes() +
                                   scale.astype(np.float32).tobytes())
    print(f"{name}: meaning.bin {(out / 'meaning.bin').stat().st_size // 1024} KB, "
          f"mvec.bin {(out / 'mvec.bin').stat().st_size // 1024} KB")


if __name__ == "__main__":
    main()
