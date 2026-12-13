// Root Word - read a reference as people type it ("jn 3:16", "1 Cor 13:4-7",
// "Ps 23", "Jude 3"). A port of firmware/src/verseref.cpp.
import 'pack.dart';

class Ref {
  int book = 0, chapter = 0, verse = 0, lastVerse = 0; // verse 0: the whole chapter
}

String _key(String s) => s.toLowerCase().replaceAll(RegExp(r'[^a-z0-9]'), '');

const _aliases = {
  'psalm': 'Ps', 'psa': 'Ps', 'pss': 'Ps', 'jn': 'John', 'jhn': 'John', 'mt': 'Matt', 'mk': 'Mark',
  'mrk': 'Mark', 'lk': 'Luke', 'luk': 'Luke', 'songofsongs': 'Song', 'canticles': 'Song', 'sos': 'Song',
  'revelations': 'Rev', 'phm': 'Phlm', 'philem': 'Phlm', 'jdg': 'Judg', 'jg': 'Judg', 'dt': 'Deut',
  'ex': 'Exod', 'gn': 'Gen', 'lv': 'Lev', 'nm': 'Num', 'qoh': 'Eccl', 'qoheleth': 'Eccl', 'ezk': 'Ezek',
  'is': 'Isa', 'jm': 'Jas', 'rm': 'Rom',
};

String _ordinals(String lower) {
  const words = [['first ', '1 '], ['second ', '2 '], ['third ', '3 '], ['iii ', '3 '], ['ii ', '2 '], ['i ', '1 ']];
  for (final w in words) {
    if (lower.startsWith(w[0])) return w[1] + lower.substring(w[0].length);
  }
  return lower;
}

int _findBook(String k, List<Book> books) {
  if (k.isEmpty) return -1;
  for (final b in books) {
    if (k == _key(b.name) || k == _key(b.shortName) || k == _key(b.osis)) return b.index;
  }
  final osis = _aliases[k];
  if (osis != null) {
    for (final b in books) {
      if (b.osis == osis) return b.index;
    }
  }
  if (k.length >= 3) {
    for (final b in books) {
      if (_key(b.name).startsWith(k)) return b.index;
    }
  }
  return -1;
}

bool _isNumChar(String c) => RegExp(r'[0-9:.\- ,]').hasMatch(c);

Ref? parseRef(String text, List<Book> books) {
  var s = text.toLowerCase().trim();
  while (s.endsWith('.')) {
    s = s.substring(0, s.length - 1).trimRight();
  }
  if (s.isEmpty) return null;
  s = _ordinals(s);
  var i = s.length;
  while (i > 0 && _isNumChar(s[i - 1])) {
    i--;
  }
  final bookPart = s.substring(0, i), numPart = s.substring(i);
  final book = _findBook(_key(bookPart), books);
  if (book < 0) return null;
  final nums = <int>[];
  final seps = <String>[];
  int cur = -1;
  for (final c in numPart.split('')) {
    final d = int.tryParse(c);
    if (d != null) {
      cur = (cur < 0 ? 0 : cur * 10) + d;
      if (cur > 999) return null;
    } else {
      if (cur >= 0) {
        nums.add(cur);
        cur = -1;
      }
      if (c != ' ') seps.add(c);
    }
  }
  if (cur >= 0) nums.add(cur);
  if (nums.isEmpty || nums.length > 3 || nums.any((n) => n < 1)) return null;
  final r = Ref()..book = book;
  final oneChapter = books[book].chapters == 1;
  if (nums.length == 1) {
    if (oneChapter) {
      r.chapter = 1;
      r.verse = nums[0];
    } else {
      r.chapter = nums[0];
    }
  } else if (nums.length == 2) {
    final range = seps.isNotEmpty && seps.last == '-';
    if (range && oneChapter) {
      r.chapter = 1;
      r.verse = nums[0];
      r.lastVerse = nums[1];
    } else if (range) {
      r.chapter = nums[0];
    } else {
      r.chapter = nums[0];
      r.verse = nums[1];
    }
  } else {
    r.chapter = nums[0];
    r.verse = nums[1];
    r.lastVerse = nums[2];
  }
  if (r.lastVerse != 0 && r.lastVerse < r.verse) r.lastVerse = 0;
  return r;
}
