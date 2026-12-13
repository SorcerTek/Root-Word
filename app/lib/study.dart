// Root Word - Study guides (rootword/study/*.txt, see firmware/src/study.h)
// and Daily Bread (rootword/dailybread.txt).
import 'dart:io';
import 'dart:math';

import 'pack.dart';

class Guide {
  String file = '', title = '', about = '', read = '', note = '';
  final List<String> body = [];
}

List<Guide> loadGuides(String root) {
  final dir = Directory('$root/study');
  if (!dir.existsSync()) return [];
  final files = dir
      .listSync()
      .whereType<File>()
      .map((f) => f.uri.pathSegments.last)
      .where((n) => !n.startsWith('.') && n.endsWith('.txt'))
      .toList()
    ..sort();
  final out = <Guide>[];
  for (final name in files) {
    final g = Guide()..file = name;
    var inBody = false;
    List<String> lines;
    try {
      lines = File('${dir.path}/$name').readAsLinesSync();
    } catch (_) {
      continue;
    }
    for (final line in lines) {
      if (inBody) {
        g.body.add(line);
        continue;
      }
      final t = line.trim();
      if (t == '---') {
        inBody = true;
        continue;
      }
      final colon = t.indexOf(':');
      if (colon <= 0) continue;
      final key = t.substring(0, colon).toLowerCase(), value = t.substring(colon + 1).trim();
      if (key == 'title') g.title = value;
      if (key == 'about') g.about = value;
      if (key == 'read') g.read = value;
      if (key == 'note') g.note = value;
    }
    if (g.title.isEmpty) g.title = name.substring(0, name.length - 4);
    out.add(g);
  }
  return out;
}

String bookGroup(int b) {
  if (b < 5) return 'the Law, the five books of Moses';
  if (b < 17) return 'the books of history';
  if (b < 22) return 'the books of poetry and wisdom';
  if (b < 27) return 'the major prophets';
  if (b < 39) return 'the minor prophets';
  if (b < 43) return 'the four Gospels';
  if (b == 43) return 'the history of the early church';
  if (b < 57) return 'the letters of Paul';
  if (b < 65) return 'the general letters';
  return 'the book of prophecy that closes the Bible';
}

String bookPlace(Pack pack, int book) => '${pack.books[book].name} is book ${book + 1} of 66, in the '
    '${book < 39 ? 'Old' : 'New'} Testament: ${bookGroup(book)}.';

// ------------------------------------------------------------ Daily Bread

class DailyVerse {
  final int book, chapter, first, last;
  const DailyVerse(this.book, this.chapter, this.first, this.last);
}

/// Soft card colours, one picked per draw (firmware/src/dailybread.cpp).
const dailyDayCards = [0xF5E1DC, 0xDFEAF2, 0xE2EED9, 0xF4ECCB, 0xEAE2F1, 0xF6E3CF];
const dailyNightCards = [0x30231F, 0x1E2830, 0x22291D, 0x2C2817, 0x28222F, 0x2E2419];

DailyVerse? _parseDaily(Pack pack, String ref) {
  final sp = ref.lastIndexOf(' ');
  if (sp < 0) return null;
  final b = pack.findBookName(ref.substring(0, sp));
  if (b < 0) return null;
  final m = RegExp(r'^(\d+):(\d+)(?:-(\d+))?$').firstMatch(ref.substring(sp + 1).trim());
  if (m == null) return null;
  final c = int.parse(m[1]!), a = int.parse(m[2]!), z = m[3] == null ? a : int.parse(m[3]!);
  if (c < 1 || c > pack.books[b].chapters) return null;
  if (a < 1 || z < a || z > pack.versesInChapter(b, c)) return null;
  return DailyVerse(b, c, a, z);
}

/// Draw a verse, never the same one twice running. [last] is the last draw's key.
(DailyVerse, int)? drawDaily(Pack pack, bool wholeBible, int last, Random rnd) {
  if (wholeBible) {
    int pick;
    do {
      pick = rnd.nextInt(pack.verseCount);
    } while (pick == last && pack.verseCount > 1);
    final (b, c, v) = pack.locate(pick);
    return (DailyVerse(b, c, v, v), pick);
  }
  final f = File('${pack.root}/dailybread.txt');
  if (!f.existsSync()) return null;
  final list = <DailyVerse>[];
  for (final line in f.readAsLinesSync()) {
    final t = line.trim();
    if (t.isEmpty || t.startsWith('#')) continue;
    final d = _parseDaily(pack, t);
    if (d != null) list.add(d);
  }
  if (list.isEmpty) return null;
  int pick;
  do {
    pick = rnd.nextInt(list.length);
  } while (pick == last && list.length > 1);
  return (list[pick], pick);
}

/// The references in dailybread.txt, as written (for Study's practice).
List<String> loadDailyLines(Pack pack) {
  final f = File('${pack.root}/dailybread.txt');
  if (!f.existsSync()) return const [];
  return f.readAsLinesSync().map((l) => l.trim()).where((l) => l.isNotEmpty && !l.startsWith('#')).toList();
}
