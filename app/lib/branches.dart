// Root Word - Branches: the verses that speak of the same thing as a verse.
// branches.txt (tools/make_branches.py) holds, for every verse, the links the
// Treasury of Scripture Knowledge gives, grouped by the words of the verse
// they connect to. related.txt (tools/make_related.py) holds the passages that
// go with the verse as a whole: the same story told elsewhere, or the same meaning.
import 'package:flutter/services.dart';

import 'pack.dart';

/// A passage linked from a verse: one verse or a run of verses (global numbers).
class BranchRef {
  final int first, last;
  const BranchRef(this.first, this.last);
}

/// The links for one word or phrase of the verse.
class BranchGroup {
  final String words; // as the verse has them, e.g. "my shepherd"; '' for the whole verse
  final String note; // the margin's other reading, e.g. "or, righteousness."
  final List<BranchRef> refs;
  const BranchGroup(this.words, this.note, this.refs);
}

/// Parse one line of branches.txt. Verses next to each other in the same chapter
/// are kept together as one passage.
List<BranchGroup> parseBranches(Pack p, String line) {
  final out = <BranchGroup>[];
  if (line.isEmpty) return out;
  for (final g in line.split('\t')) {
    final f = g.split('|');
    if (f.length < 3) continue;
    final refs = <BranchRef>[];
    for (final part in f[2].split(',')) {
      final ends = part.split('-');
      final a = int.tryParse(ends[0]);
      if (a == null || a < 0 || a >= p.verseCount) continue;
      var z = ends.length > 1 ? (int.tryParse(ends[1]) ?? a) : a;
      if (z < a || z >= p.verseCount) z = a;
      // A run must stay in one chapter, so a reference reads "Psalm 23:1–3".
      final (b, c, _) = p.locate(a);
      final end = p.chapters[p.chapterIndex(b, c) + 1] - 1;
      refs.add(BranchRef(a, z > end ? end : z));
    }
    if (refs.isNotEmpty) out.add(BranchGroup(f[0], f[1], refs));
  }
  return out;
}

/// The two Branches files. They ship inside the app and are read from there,
/// whichever data folder is in use, so an older folder has them too.
class BranchData {
  final IndexedText whole, words;
  const BranchData(this.whole, this.words);

  static Future<BranchData>? _bundled;
  static Future<BranchData> bundled() => _bundled ??= _load();

  static Future<BranchData> _load() async {
    Future<Uint8List> bytes(String f) async {
      final d = await rootBundle.load('assets/pack/$f');
      return d.buffer.asUint8List(d.offsetInBytes, d.lengthInBytes);
    }

    Future<IndexedText> text(String name) async => IndexedText(u32(await bytes('$name.idx')), await bytes('$name.txt'));
    return BranchData(await text('related'), await text('branches'));
  }

  /// The branches of verse [v] (global number): first the passages related to the
  /// whole verse (a group with no words), then the links word by word.
  List<BranchGroup> of(Pack p, int v) {
    final line = whole.line(v);
    return [
      if (line.isNotEmpty) ...parseBranches(p, '||$line'),
      ...parseBranches(p, words.line(v)),
    ];
  }
}
