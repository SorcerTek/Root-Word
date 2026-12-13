// Root Word - Seek: find a passage from a question in your own words.
// A port of firmware/src/seek.cpp; reads the same index (rootword/seek/).
import 'dart:convert';
import 'dart:io';
import 'dart:math';
import 'dart:typed_data';

import 'meaning.dart';
import 'pack.dart';

class SeekResult {
  final int book, chapter, first, last, best, bestVerse;
  final String text;
  const SeekResult(this.book, this.chapter, this.first, this.last, this.best, this.bestVerse, this.text);
}

const _k = 30.0;
const _depth = 200;
const _wWords = 1.0, _wTopics = 1.5, _wWordTopic = 0.7, _wStrong = 3.0, _wMeaning = 0.8;
const _wPair = 0.05; // each pair of the question's words side by side in a verse
const _wCover = 0.06; // how much of the question's own words a verse holds (squared share)
const _rerank = 300; // how many of the best verses the pairs and the share are checked in
const _wSentence = 4.0; // the sentence model's list (Seek by meaning, apps only)
const _results = 20;
const _said = {'said', 'say', 'says', 'saying', 'told', 'taught', 'claimed', 'declared', 'spoke'};
const _who = {'jesus', 'christ', 'lord', 'he'};
final _stopQ = ' a an the and or of to in on at by for with from is are was were be been am i me my we us our you your '
        'he him his she her it its they them their this that these those what which who but if then so as not no '
    .split(' ')
    .where((w) => w.isNotEmpty)
    .toSet();
const _modern = {
  'thee': 'you', 'thou': 'you', 'thy': 'your', 'thine': 'your', 'ye': 'you', 'charity': 'love', 'armour': 'armor',
  'saith': 'says', 'hath': 'has',
};

/// Everyday words -> the KJV's own, added to the question ("worry" -> "thought careful").
const _modernQ = {
  'tomorrow': 'morrow', 'brag': 'boast vaunt', 'brags': 'boast vaunt', 'bragging': 'boast vaunt',
  'anonymous': 'secret', 'anonymously': 'secret', 'privately': 'secret', 'secretly': 'secret',
  'generous': 'liberal bountiful', 'generosity': 'liberal bountiful', 'scared': 'afraid fear', 'rooster': 'cock',
  'dad': 'father', 'mom': 'mother', 'worry': 'thought careful', 'worrying': 'thought careful',
  'anxious': 'careful', 'anxiety': 'careful', 'others': 'men', 'needy': 'poor', 'everyone': 'every man',
  'anyone': 'any man', 'donkey': 'ass', 'charity': 'alms', 'donate': 'give alms', 'donation': 'gift alms',
  'giving': 'give',
};

/// Words about the asking, not the passage ("where in the bible does it talk about ...").
final _filler = ('bible verse verses passage passages scripture scriptures talks talk talking says mentions mention '
        'mentioned find looking remember something somewhere about where part chapter tells telling story kjv')
    .split(' ')
    .toSet();

/// A rough root, so "giveth", "giving" and "gives" meet.
String _stem(String w) {
  const sufs = [['ies', 'y'], ['eth', ''], ['est', ''], ['ing', ''], ['ed', ''], ['es', ''], ['s', '']];
  for (final s in sufs) {
    if (w.length >= s[0].length + 3 && w.endsWith(s[0])) return w.substring(0, w.length - s[0].length) + s[1];
  }
  return w;
}

List<String> _words(String s) => RegExp('[a-z]+').allMatches(s).map((m) => m[0]!).toList();

class _Lists {
  final ByteData d;
  final int entrySize;
  _Lists(Uint8List b, this.entrySize) : d = ByteData.sublistView(b);
  int get count => d.getUint32(4, Endian.little);
  int off(int i) => d.getUint32(8 + 4 * i, Endian.little);
  int get _ents => 8 + 4 * (count + 1);
  int id(int k) => d.getUint16(_ents + entrySize * k, Endian.little);
  int weight(int k) => d.getUint8(_ents + entrySize * k + 2);
}

class Seek {
  final Pack pack;
  late final int _nv;
  late final ByteData _vocab;
  late final int _wordCount, _dims;
  late final Uint8List _strs;
  late final _Lists _vpost, _tpost, _topics, _strong;
  late final Int8List _wvec, _vvec;
  late final Uint8List _red;
  final List<MapEntry<String, List<int>>> _skeys = [];
  final List<(List<String>, List<String>)> _phrases = [];
  final Set<String> _stop = {};

  /// The sentence model, if the data has one (seek/meaning.bin): Seek by meaning.
  Meaning? meaning;

  Seek._(this.pack);

  /// Loads the index. Throws a [PackError] with a message for people.
  /// [meaningDir]: where the sentence model is (Seek by meaning); by default the seek folder.
  static Future<Seek> load(Pack pack, {String? meaningDir}) async {
    final s = Seek._(pack);
    final d = '${pack.root}/seek';
    Future<Uint8List> read(String name, String? magic) async {
      final f = File('$d/$name');
      if (!f.existsSync()) {
        throw PackError('Seek: could not read seek/$name. Copy the seek folder from the data pack into the rootword folder.');
      }
      final b = await f.readAsBytes();
      if (magic != null && (b.length < 8 || ascii.decode(b.sublist(0, 4), allowInvalid: true) != magic)) {
        throw PackError('Seek: seek/$name is not a Seek file.');
      }
      return b;
    }

    final vocab = await read('vocab.bin', 'SKV1');
    s._vpost = _Lists(await read('vpost.bin', 'SKP1'), 3);
    s._tpost = _Lists(await read('tpost.bin', 'SKP1'), 3);
    s._topics = _Lists(await read('topics.bin', 'SKT1'), 2);
    s._strong = _Lists(await read('strong.bin', 'SKS1'), 2);
    final wvec = await read('wvec.bin', 'SKW1');
    final vvec = await read('vvec.bin', 'SKE1');
    s._red = await read('red.bin', null);
    s._vocab = ByteData.sublistView(vocab);
    s._wordCount = s._vocab.getUint32(4, Endian.little);
    final recBytes = s._vocab.getUint32(8, Endian.little);
    s._strs = Uint8List.sublistView(vocab, 12 + recBytes);
    final wd = ByteData.sublistView(wvec), vd = ByteData.sublistView(vvec);
    s._dims = wd.getUint16(8, Endian.little);
    s._nv = pack.verseCount;
    if (vd.getUint32(4, Endian.little) != s._nv ||
        vd.getUint16(8, Endian.little) != s._dims ||
        wd.getUint32(4, Endian.little) != s._wordCount) {
      throw PackError('Seek: the seek files do not belong together. Copy the whole seek folder again.');
    }
    s._wvec = Int8List.sublistView(wvec, 10);
    s._vvec = Int8List.sublistView(vvec, 10);
    Future<String> text(String name) async {
      final f = File('$d/$name');
      return f.existsSync() ? utf8.decode(await f.readAsBytes(), allowMalformed: true) : '';
    }

    for (final line in (await text('strongk.txt')).split('\n')) {
      final tab = line.indexOf('\t');
      if (tab < 0) continue;
      s._skeys.add(MapEntry(
          line.substring(0, tab), line.substring(tab + 1).split(',').map((x) => int.tryParse(x.trim()) ?? 0).toList()));
    }
    s._skeys.sort((a, b) => a.key.compareTo(b.key));
    for (final line in (await text('phrases.txt')).split('\n')) {
      final tab = line.indexOf('\t');
      if (tab < 0) continue;
      s._phrases.add((line.substring(0, tab).split('|'), _words(line.substring(tab + 1))));
    }
    s._stop.addAll(_words(await text('stop.txt')));
    try {
      s.meaning = await Meaning.load(meaningDir ?? d);
    } catch (_) {
      s.meaning = null; // Seek still works without it
    }
    return s;
  }

  // The vocabulary is sorted by byte value (strcmp), so compare bytes.
  int _cmp(List<int> w, int at) {
    var i = 0;
    while (true) {
      final a = i < w.length ? w[i] : 0;
      final b = _strs[at + i];
      if (a != b) return a - b;
      if (a == 0) return 0;
      i++;
    }
  }

  int _findWord(String w) {
    final bytes = utf8.encode(w);
    var lo = 0, hi = _wordCount - 1;
    while (lo <= hi) {
      final mid = (lo + hi) >> 1;
      final c = _cmp(bytes, _vocab.getUint32(12 + 24 * mid, Endian.little));
      if (c == 0) return mid;
      if (c < 0) {
        hi = mid - 1;
      } else {
        lo = mid + 1;
      }
    }
    return -1;
  }

  int _lookup(String w) {
    final i = _findWord(w);
    if (i >= 0) return i;
    const sufs = [['ies', 'y'], ['es', ''], ['s', ''], ['ed', ''], ['ing', ''], ['ly', '']];
    for (final s in sufs) {
      if (w.length >= s[0].length + 3 && w.endsWith(s[0])) {
        final j = _findWord(w.substring(0, w.length - s[0].length) + s[1]);
        if (j >= 0) return j;
      }
    }
    return -1;
  }

  static String _skeleton(String w) {
    if (w.length > 5) {
      for (final s in ['im', 'in', 'es', 's']) {
        if (w.length > s.length && w.endsWith(s)) {
          w = w.substring(0, w.length - s.length);
          break;
        }
      }
    }
    final out = StringBuffer();
    String last = '';
    for (final c in w.split('')) {
      if (c == 'h' || c == 'y' || c == 'w') continue;
      if (c == last) continue;
      out.write(c);
      last = c;
    }
    return out.toString();
  }

  List<int>? _strongKey(String k) {
    var lo = 0, hi = _skeys.length;
    while (lo < hi) {
      final mid = (lo + hi) >> 1;
      if (_skeys[mid].key.compareTo(k) < 0) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    return lo < _skeys.length && _skeys[lo].key == k ? _skeys[lo].value : null;
  }

  List<int> _top(Float64List s) {
    final all = <int>[];
    for (var i = 0; i < _nv; i++) {
      if (s[i] > 0) all.add(i);
    }
    all.sort((a, b) => s[a] != s[b] ? s[b].compareTo(s[a]) : a - b);
    return all.length > _depth ? all.sublist(0, _depth) : all;
  }

  void _fuse(Float64List s, double w, Float64List h) {
    final idx = _top(s);
    for (var r = 0; r < idx.length; r++) {
      h[idx[r]] += w / (_k + r);
    }
  }

  /// [byMeaning]: also join in the sentence model's list, if there is one.
  List<SeekResult> search(String question, {bool byMeaning = true}) {
    final nv = _nv;
    final q = question
        .toLowerCase()
        .replaceAll(RegExp(r"[^a-z0-9']+"), ' ')
        .trim();
    final ws = _words(q).where((w) => !_filler.contains(w)).toList();
    // As typed (KJV words read as modern), for the word pairs and the share.
    final qwords = [for (final w in ws) _modern[w] ?? w];
    for (final w in List<String>.from(ws)) {
      final m = _modernQ[w];
      if (m != null) ws.addAll(m.split(' '));
    }
    final said = ws.any(_said.contains) && ws.any(_who.contains);
    for (final p in _phrases) {
      for (final alt in p.$1) {
        if (alt.isNotEmpty && q.contains(alt)) {
          ws.addAll(p.$2);
          break;
        }
      }
    }
    final s = Float64List(nv), tv = Float64List(nv), sv = Float64List(nv), e = Float64List(nv), h = Float64List(nv);
    final termsAll = <int>[];
    final perWord = <List<int>>[];
    final strongV = <int>[];
    final qv = Int32List(_dims);
    var anyVec = false;
    final seen = <String>{};
    for (final w in ws) {
      if (!seen.add(w)) continue;
      final hit = _lookup(w);
      if (hit >= 0) {
        final r = 12 + 24 * hit;
        final n = _vocab.getUint8(r + 4);
        for (var d = 0; d < _dims; d++) {
          qv[d] += _wvec[hit * _dims + d];
        }
        anyVec = true;
        final mine = <int>[];
        for (var k = 0; k < n && k < 4; k++) {
          final t = _vocab.getUint32(r + 8 + 4 * k, Endian.little);
          if (!termsAll.contains(t)) {
            termsAll.add(t);
            mine.add(t);
          }
        }
        perWord.add(mine);
      }
      if (w.length >= 4 && !_stop.contains(w)) {
        var ids = _strongKey(w);
        if (ids == null && hit < 0 && w.length >= 5) ids = _strongKey('~${_skeleton(w)}');
        if (ids != null) {
          for (final id in ids) {
            if (id >= _strong.count) continue;
            for (var k = _strong.off(id); k < _strong.off(id + 1); k++) {
              final v = _strong.id(k);
              if (!strongV.contains(v)) strongV.add(v);
            }
          }
        }
      }
    }

    for (final t in termsAll) {
      if (t >= _vpost.count) continue;
      for (var k = _vpost.off(t); k < _vpost.off(t + 1); k++) {
        final v = _vpost.id(k);
        if (v < nv) s[v] += _vpost.weight(k) / 16.0;
      }
    }
    void topicVerses(int ti, double base, Float64List into) {
      if (ti >= _topics.count) return;
      var k = 0;
      for (var j = _topics.off(ti); j < _topics.off(ti + 1); j++, k++) {
        final v = _topics.id(j);
        if (v < nv) into[v] = max(into[v], base - 0.01 * k);
      }
    }

    List<MapEntry<int, double>> topicScores(List<int> terms) {
      final tsc = <int, double>{};
      for (final t in terms) {
        if (t >= _tpost.count) continue;
        for (var k = _tpost.off(t); k < _tpost.off(t + 1); k++) {
          tsc.update(_tpost.id(k), (x) => x + _tpost.weight(k) / 16.0, ifAbsent: () => _tpost.weight(k) / 16.0);
        }
      }
      // std::map iterates by key; stable sort by score keeps key order for ties.
      final best = tsc.entries.toList()..sort((a, b) => a.key - b.key);
      return _stableSortDesc(best);
    }

    final best = topicScores(termsAll);
    if (best.isNotEmpty) {
      final top = best[0].value;
      for (var r = 0; r < best.length && r < 25; r++) {
        if (best[r].value < 0.5 * top) break;
        topicVerses(best[r].key, best[r].value, tv);
      }
    }
    if (said) {
      for (var i = 0; i < nv; i++) {
        final red = (_red[i >> 3] >> (i & 7)) & 1 == 1;
        s[i] *= red ? 1.5 : 0.7;
        tv[i] *= red ? 1.5 : 0.5;
      }
    }
    for (var k = 0; k < strongV.length; k++) {
      sv[strongV[k]] = 1000.0 - k;
    }
    if (anyVec) {
      for (var i = 0; i < nv; i++) {
        var acc = 0;
        final row = i * _dims;
        for (var d = 0; d < _dims; d++) {
          acc += _vvec[row + d] * qv[d];
        }
        e[i] = acc > 0 ? acc.toDouble() : 0.0;
      }
    }
    _fuse(s, _wWords, h);
    _fuse(tv, _wTopics, h);
    _fuse(sv, _wStrong, h);
    _fuse(e, _wMeaning, h);
    for (final mine in perWord) {
      final b = topicScores(mine);
      if (b.isEmpty) continue;
      final tmp = Float64List(nv);
      for (var r = 0; r < b.length && r < 2; r++) {
        topicVerses(b[r].key, 10.0 - r, tmp);
      }
      _fuse(tmp, _wWordTopic, h);
    }
    final m = meaning;
    if (byMeaning && m != null) {
      final sim = m.scores(question);
      for (var i = 0; i < nv; i++) {
        if (sim[i] < 0) sim[i] = 0;
      }
      _fuse(sim, _wSentence, h);
    }

    // The question's own word pairs, side by side in a verse, and how much of the
    // question's own words a verse holds.
    final pairs = <String>{};
    for (var i = 0; i + 1 < qwords.length; i++) {
      if (!(_stopQ.contains(qwords[i]) && _stopQ.contains(qwords[i + 1]))) pairs.add('${qwords[i]} ${qwords[i + 1]}');
    }
    final cw = <String>[];
    final cwAlt = <List<String>>[];
    for (final w in qwords) {
      if (_stopQ.contains(w) || w.length <= 2) continue;
      final r = _stem(w);
      if (cw.contains(r)) continue;
      cw.add(r);
      cwAlt.add([for (final x in (_modernQ[w] ?? '').split(' ')) if (x.isNotEmpty) _stem(x)]);
    }
    final order = <int>[];
    for (var i = 0; i < nv; i++) {
      if (h[i] > 0) order.add(i);
    }
    int byScore(int a, int b) => h[a] != h[b] ? h[b].compareTo(h[a]) : a - b;
    order.sort(byScore);
    if (pairs.isNotEmpty || cw.isNotEmpty) {
      final n = min(_rerank, order.length);
      final add = Float64List(n);
      for (var r = 0; r < n; r++) {
        final v = order[r];
        final vw = _words(pack.kjv.line(v).toLowerCase()).map((w) => _modern[w] ?? w).toList();
        var hits = 0;
        for (final pr in pairs) {
          for (var i = 0; i + 1 < vw.length; i++) {
            if ('${vw[i]} ${vw[i + 1]}' == pr) {
              hits++;
              break;
            }
          }
        }
        add[r] += _wPair * hits;
        if (cw.isNotEmpty) {
          final vs = vw.map(_stem).toSet();
          var got = 0;
          for (var k = 0; k < cw.length; k++) {
            if (vs.contains(cw[k]) || cwAlt[k].any(vs.contains)) got++;
          }
          final share = got / cw.length;
          add[r] += _wCover * share * share;
        }
      }
      for (var r = 0; r < n; r++) {
        h[order[r]] += add[r];
      }
      order.sort(byScore);
    }

    final groups = <_Group>[];
    for (var r = 0; r < order.length && r < 300; r++) {
      final v = order[r];
      final (b, c, vn) = pack.locate(v);
      var merged = false;
      for (final g in groups) {
        if (g.book == b && g.chapter == c && vn >= g.lo - 3 && vn <= g.hi + 3) {
          g.lo = min(g.lo, vn);
          g.hi = max(g.hi, vn);
          g.score += 0.15 * h[v];
          merged = true;
          break;
        }
      }
      if (!merged && groups.length < _results * 2) groups.add(_Group(b, c, vn, vn, v, h[v]));
    }
    final sorted = _stableSortDesc(groups.map((g) => MapEntry(g, g.score)).toList());
    return [
      for (final e in sorted.take(_results))
        SeekResult(e.key.book, e.key.chapter, e.key.lo, e.key.hi, pack.locate(e.key.best).$3, e.key.best,
            pack.kjv.line(e.key.best)),
    ];
  }
}

class _Group {
  final int book, chapter, best;
  int lo, hi;
  double score;
  _Group(this.book, this.chapter, this.lo, this.hi, this.best, this.score);
}

/// Highest value first, keeping the original order for ties.
List<MapEntry<K, double>> _stableSortDesc<K>(List<MapEntry<K, double>> list) {
  final indexed = [for (var i = 0; i < list.length; i++) (i, list[i])];
  indexed.sort((a, b) => a.$2.value != b.$2.value ? b.$2.value.compareTo(a.$2.value) : a.$1 - b.$1);
  return [for (final x in indexed) x.$2];
}
