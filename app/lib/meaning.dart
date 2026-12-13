// Root Word - Seek by meaning: a small sentence model (made by
// tools/make_meaning_model.py) turns the question into a vector, and the verses
// whose vectors are closest join Seek's other lists. Written in plain Dart so it
// runs the same on a Mac, a phone or a tablet, with nothing else to install.
import 'dart:convert';
import 'dart:io';
import 'dart:math';
import 'dart:typed_data';

class Meaning {
  final int layers, hidden, heads, inter, vocabSize, maxPos;
  final bool meanPool;
  final String prefix;
  final Map<String, int> _vocab;
  final Int8List _word; // kept small: only a few rows are read per question
  final Float32List _wordScale, _pos, _type, _embLnW, _embLnB;
  final List<_Layer> _layers;
  final Int8List _mvec; // the verses' vectors
  final Float32List _mscale;
  final int verses;

  Meaning._(this.layers, this.hidden, this.heads, this.inter, this.vocabSize, this.maxPos, this.meanPool, this.prefix,
      this._vocab, this._word, this._wordScale, this._pos, this._type, this._embLnW, this._embLnB, this._layers, this._mvec, this._mscale,
      this.verses);

  /// The model in <seek>/meaning.bin, meaning.txt and mvec.bin, or null if it is not there.
  static Future<Meaning?> load(String seekDir) async {
    final mf = File('$seekDir/meaning.bin'), vf = File('$seekDir/meaning.txt'), ef = File('$seekDir/mvec.bin');
    if (!mf.existsSync() || !vf.existsSync() || !ef.existsSync()) return null;
    final b = await mf.readAsBytes();
    final d = ByteData.sublistView(b);
    if (ascii.decode(b.sublist(0, 4)) != 'RWM1') return null;
    var at = 4;
    int u32() {
      final v = d.getUint32(at, Endian.little);
      at += 4;
      return v;
    }

    final layers = u32(), hidden = u32(), heads = u32(), inter = u32(), vocabSize = u32(), maxPos = u32();
    u32();
    final pooling = d.getUint8(at), plen = d.getUint16(at + 2, Endian.little);
    at += 4;
    final prefix = utf8.decode(b.sublist(at, at + plen));
    at += plen;

    Float32List f32(int n) {
      final out = Float32List(n);
      for (var i = 0; i < n; i++) {
        out[i] = d.getFloat32(at + 4 * i, Endian.little);
      }
      at += 4 * n;
      return out;
    }

    // An int8 matrix with a scale per row, made back into floats.
    Float32List q8(int rows, int cols) {
      final q = Int8List.sublistView(b, at, at + rows * cols);
      at += rows * cols;
      final scale = f32(rows);
      final out = Float32List(rows * cols);
      for (var r = 0; r < rows; r++) {
        final s = scale[r];
        final o = r * cols;
        for (var c = 0; c < cols; c++) {
          out[o + c] = q[o + c] * s;
        }
      }
      return out;
    }

    final word = Int8List.fromList(Int8List.sublistView(b, at, at + vocabSize * hidden)); // a copy, so the file can go
    at += vocabSize * hidden;
    final wordScale = f32(vocabSize);
    final pos = f32(maxPos * hidden);
    final type = f32(hidden);
    final lnW = f32(hidden), lnB = f32(hidden);
    final ls = <_Layer>[];
    for (var i = 0; i < layers; i++) {
      final qw = q8(hidden, hidden), qb = f32(hidden);
      final kw = q8(hidden, hidden), kb = f32(hidden);
      final vw = q8(hidden, hidden), vb = f32(hidden);
      final ow = q8(hidden, hidden), ob = f32(hidden);
      final l1w = f32(hidden), l1b = f32(hidden);
      final iw = q8(inter, hidden), ib = f32(inter);
      final o2w = q8(hidden, inter), o2b = f32(hidden);
      final l2w = f32(hidden), l2b = f32(hidden);
      ls.add(_Layer(qw, qb, kw, kb, vw, vb, ow, ob, l1w, l1b, iw, ib, o2w, o2b, l2w, l2b));
    }
    final vocab = <String, int>{};
    final lines = (await vf.readAsString()).split('\n');
    for (var i = 0; i < lines.length; i++) {
      if (lines[i].isNotEmpty) vocab[lines[i]] = i;
    }
    final e = await ef.readAsBytes();
    final ed = ByteData.sublistView(e);
    if (ascii.decode(e.sublist(0, 4)) != 'SKM1') return null;
    final n = ed.getUint32(4, Endian.little), dims = ed.getUint16(8, Endian.little);
    if (dims != hidden) return null;
    final mvec = Int8List.sublistView(e, 10, 10 + n * dims);
    final ms = Float32List(n);
    for (var i = 0; i < n; i++) {
      ms[i] = ed.getFloat32(10 + n * dims + 4 * i, Endian.little);
    }
    return Meaning._(layers, hidden, heads, inter, vocabSize, maxPos, pooling == 0, prefix, vocab, word, wordScale, pos, type, lnW,
        lnB, ls, mvec, ms, n);
  }

  // ------------------------------------------------------------ word pieces

  static bool _isPunct(int c) =>
      (c >= 33 && c <= 47) || (c >= 58 && c <= 64) || (c >= 91 && c <= 96) || (c >= 123 && c <= 126) ||
      c == 0x2018 || c == 0x2019 || c == 0x201C || c == 0x201D || c == 0x2013 || c == 0x2014;

  /// BERT's own splitting: lowercase, words and punctuation apart, then word pieces.
  List<int> tokens(String text) {
    final ids = <int>[_vocab['[CLS]'] ?? 101];
    final words = <String>[];
    final cur = StringBuffer();
    void flush() {
      if (cur.isNotEmpty) words.add(cur.toString());
      cur.clear();
    }

    for (final r in text.toLowerCase().runes) {
      if (r == 32 || r == 9 || r == 10 || r == 13) {
        flush();
      } else if (_isPunct(r)) {
        flush();
        words.add(String.fromCharCode(r));
      } else if (r >= 32) {
        cur.writeCharCode(_plain[r] ?? r);
      }
    }
    flush();
    final unk = _vocab['[UNK]'] ?? 100;
    for (final w in words) {
      if (w.length > 100) {
        ids.add(unk);
        continue;
      }
      final pieces = <int>[];
      var start = 0;
      var bad = false;
      while (start < w.length) {
        var end = w.length;
        int? found;
        while (start < end) {
          final sub = (start > 0 ? '##' : '') + w.substring(start, end);
          found = _vocab[sub];
          if (found != null) break;
          end--;
        }
        if (found == null) {
          bad = true;
          break;
        }
        pieces.add(found);
        start = end;
      }
      ids.addAll(bad ? [unk] : pieces);
    }
    if (ids.length > 127) ids.length = 127;
    ids.add(_vocab['[SEP]'] ?? 102);
    return ids;
  }

  static const _plain = {0xE9: 0x65, 0xE8: 0x65, 0xEA: 0x65, 0xEB: 0x65, 0xE1: 0x61, 0xE0: 0x61, 0xE2: 0x61,
    0xE4: 0x61, 0xED: 0x69, 0xEF: 0x69, 0xEE: 0x69, 0xF3: 0x6F, 0xF6: 0x6F, 0xF4: 0x6F, 0xFA: 0x75, 0xFC: 0x75,
    0xFB: 0x75, 0xE7: 0x63, 0xF1: 0x6E};

  // ------------------------------------------------------------ the model

  /// The question's vector (length [hidden], unit length).
  Float32List embed(String text) {
    final ids = tokens(prefix + text);
    final t = ids.length, hd = hidden;
    var x = Float32List(t * hd);
    for (var i = 0; i < t; i++) {
      final w = ids[i] * hd, p = i * hd, o = i * hd, ws = _wordScale[ids[i]];
      for (var j = 0; j < hd; j++) {
        x[o + j] = _word[w + j] * ws + _pos[p + j] + _type[j];
      }
    }
    _norm(x, t, _embLnW, _embLnB);
    final nh = heads, dh = hd ~/ nh;
    final scale = 1 / sqrt(dh);
    final att = Float64List(t);
    for (final l in _layers) {
      final q = _lin(x, t, hd, l.qw, l.qb, hd);
      final k = _lin(x, t, hd, l.kw, l.kb, hd);
      final v = _lin(x, t, hd, l.vw, l.vb, hd);
      final ctx = Float32List(t * hd);
      for (var h = 0; h < nh; h++) {
        final ho = h * dh;
        for (var i = 0; i < t; i++) {
          var mx = -1e30;
          for (var j = 0; j < t; j++) {
            var s = 0.0;
            for (var c = 0; c < dh; c++) {
              s += q[i * hd + ho + c] * k[j * hd + ho + c];
            }
            s *= scale;
            att[j] = s;
            if (s > mx) mx = s;
          }
          var sum = 0.0;
          for (var j = 0; j < t; j++) {
            att[j] = exp(att[j] - mx);
            sum += att[j];
          }
          for (var j = 0; j < t; j++) {
            final a = att[j] / sum;
            for (var c = 0; c < dh; c++) {
              ctx[i * hd + ho + c] += a * v[j * hd + ho + c];
            }
          }
        }
      }
      final ao = _lin(ctx, t, hd, l.ow, l.ob, hd);
      for (var i = 0; i < x.length; i++) {
        ao[i] += x[i];
      }
      _norm(ao, t, l.l1w, l.l1b);
      final mid = _lin(ao, t, hd, l.iw, l.ib, inter);
      for (var i = 0; i < mid.length; i++) {
        final z = mid[i];
        mid[i] = 0.5 * z * (1 + _erf(z / sqrt2));
      }
      final out = _lin(mid, t, inter, l.o2w, l.o2b, hd);
      for (var i = 0; i < out.length; i++) {
        out[i] += ao[i];
      }
      _norm(out, t, l.l2w, l.l2b);
      x = out;
    }
    final v = Float32List(hd);
    if (meanPool) {
      for (var i = 0; i < t; i++) {
        for (var j = 0; j < hd; j++) {
          v[j] += x[i * hd + j] / t;
        }
      }
    } else {
      for (var j = 0; j < hd; j++) {
        v[j] = x[j];
      }
    }
    var n = 0.0;
    for (final a in v) {
      n += a * a;
    }
    n = sqrt(n);
    for (var j = 0; j < hd; j++) {
      v[j] /= n;
    }
    return v;
  }

  /// How close each verse's meaning is to the question (cosine, -1..1).
  Float64List scores(String question) {
    final q = embed(question);
    final out = Float64List(verses);
    final hd = hidden;
    for (var i = 0; i < verses; i++) {
      var s = 0.0;
      final o = i * hd;
      for (var j = 0; j < hd; j++) {
        s += _mvec[o + j] * q[j];
      }
      out[i] = s * _mscale[i];
    }
    return out;
  }

  // y[t][o] = b[o] + sum_i x[t][i] * w[o][i], four at a time (the sizes are all multiples of 4).
  static Float32List _lin(Float32List x, int t, int inN, Float32List w, Float32List b, int outN) {
    final y = Float32List(t * outN);
    final x4 = x.buffer.asFloat32x4List(x.offsetInBytes, x.length ~/ 4);
    final w4 = w.buffer.asFloat32x4List(w.offsetInBytes, w.length ~/ 4);
    final n4 = inN ~/ 4;
    for (var r = 0; r < t; r++) {
      final xo = r * n4, yo = r * outN;
      for (var o = 0; o < outN; o++) {
        var acc = Float32x4.zero();
        final wo = o * n4;
        for (var i = 0; i < n4; i++) {
          acc += x4[xo + i] * w4[wo + i];
        }
        y[yo + o] = acc.x + acc.y + acc.z + acc.w + b[o];
      }
    }
    return y;
  }

  static void _norm(Float32List x, int t, Float32List w, Float32List b) {
    final hd = w.length;
    for (var r = 0; r < t; r++) {
      final o = r * hd;
      var mean = 0.0;
      for (var j = 0; j < hd; j++) {
        mean += x[o + j];
      }
      mean /= hd;
      var varr = 0.0;
      for (var j = 0; j < hd; j++) {
        final dlt = x[o + j] - mean;
        varr += dlt * dlt;
      }
      final inv = 1 / sqrt(varr / hd + 1e-12);
      for (var j = 0; j < hd; j++) {
        x[o + j] = (x[o + j] - mean) * inv * w[j] + b[j];
      }
    }
  }

  // Abramowitz and Stegun 7.1.26 (error under 1.5e-7).
  static double _erf(double z) {
    final s = z < 0 ? -1.0 : 1.0;
    final a = z.abs();
    final t = 1 / (1 + 0.3275911 * a);
    final y = 1 -
        (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t * exp(-a * a);
    return s * y;
  }
}

class _Layer {
  final Float32List qw, qb, kw, kb, vw, vb, ow, ob, l1w, l1b, iw, ib, o2w, o2b, l2w, l2b;
  _Layer(this.qw, this.qb, this.kw, this.kb, this.vw, this.vb, this.ow, this.ob, this.l1w, this.l1b, this.iw, this.ib,
      this.o2w, this.o2b, this.l2w, this.l2b);
}
