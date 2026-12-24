// Root Word - reader for the data pack (the rootword folder, see tools/FORMAT.md).
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

class Book {
  final int index;
  final String osis, name, shortName;
  final bool nt;
  final int firstChapter; // global chapter number (0..1188)
  final int chapters;
  const Book(this.index, this.osis, this.name, this.shortName, this.nt, this.firstChapter, this.chapters);
}

class Heading {
  final int verse; // global verse number
  final String kind; // psalm, acrostic, colophon (after the verse)
  final String text;
  const Heading(this.verse, this.kind, this.text);
}

const vfParagraph = 0x01;
const vfHeading = 0x02;
const vfColophon = 0x04;

class VerseData {
  final int verse; // global verse number
  final int number; // verse number in the chapter (1-based)
  final int flags;
  final String text; // kjv.txt line
  final String tags; // kjv_tags.txt line
  const VerseData(this.verse, this.number, this.flags, this.text, this.tags);
  List<String> get words => text.isEmpty ? const [] : text.split(' ');
  List<String> get wordTags => tags.isEmpty ? const [] : tags.split(' ');
}

/// One indexed text file (X.txt with X.idx), kept in memory.
class IndexedText {
  final Uint32List idx;
  final Uint8List bytes;
  IndexedText(this.idx, this.bytes);
  int get count => idx.length - 1;
  String line(int n) {
    if (n < 0 || n >= count) return '';
    var a = idx[n], z = idx[n + 1];
    while (z > a && (bytes[z - 1] == 10 || bytes[z - 1] == 13)) {
      z--;
    }
    return utf8.decode(Uint8List.sublistView(bytes, a, z), allowMalformed: true);
  }
}

Uint32List u32(Uint8List b) => _u32(b);

Uint32List _u32(Uint8List b) {
  final out = Uint32List(b.length ~/ 4);
  final bd = ByteData.sublistView(b);
  for (var i = 0; i < out.length; i++) {
    out[i] = bd.getUint32(i * 4, Endian.little);
  }
  return out;
}

class Pack {
  final String root; // the rootword folder
  final List<Book> books;
  final Uint32List chapters; // first global verse of each chapter, plus the total
  final Uint8List verseFlags;
  final List<Heading> headings;
  final IndexedText kjv, tags;
  final Map<String, IndexedText> _lazy = {};

  Pack._(this.root, this.books, this.chapters, this.verseFlags, this.headings, this.kjv, this.tags);

  int get verseCount => chapters.last;

  static Future<IndexedText> _indexed(String root, String name) async {
    final idx = _u32(await File('$root/$name.idx').readAsBytes());
    final txt = await File('$root/$name.txt').readAsBytes();
    return IndexedText(idx, txt);
  }

  /// Is this folder a Root Word data pack?
  static bool looksLikePack(String dir) =>
      File('$dir/books.tsv').existsSync() && File('$dir/kjv.txt').existsSync() && File('$dir/chapters.bin').existsSync();

  /// Opens a pack. Throws a [PackError] with a message for people if it can't.
  static Future<Pack> open(String root) async {
    if (!looksLikePack(root)) {
      throw PackError('$root is not a Root Word folder. Choose the rootword folder '
          '(or a copy of it): it holds books.tsv, kjv.txt and the other Bible files.');
    }
    try {
      final books = <Book>[];
      for (final line in await File('$root/books.tsv').readAsLines()) {
        if (line.isEmpty || line.startsWith('#')) continue;
        final f = line.split('\t');
        if (f.length < 7) continue;
        books.add(Book(int.parse(f[0]), f[1], f[2], f[3], f[4] == 'NT', int.parse(f[5]), int.parse(f[6])));
      }
      final chapters = _u32(await File('$root/chapters.bin').readAsBytes());
      final flags = await File('$root/verseflags.bin').readAsBytes();
      final headings = <Heading>[];
      final hf = File('$root/headings.txt');
      if (hf.existsSync()) {
        for (final line in await hf.readAsLines()) {
          final f = line.split('\t');
          if (f.length >= 3) headings.add(Heading(int.parse(f[0]), f[1], f[2]));
        }
      }
      final kjv = await _indexed(root, 'kjv');
      final tags = await _indexed(root, 'kjv_tags');
      return Pack._(root, books, chapters, flags, headings, kjv, tags);
    } catch (e) {
      throw PackError('Could not read the Root Word folder at $root: $e');
    }
  }

  /// orig, lex_greek, lex_hebrew: read the first time they are needed.
  Future<IndexedText?> extra(String name) async {
    final have = _lazy[name];
    if (have != null) return have;
    if (!File('$root/$name.idx').existsSync()) return null;
    final t = await _indexed(root, name);
    _lazy[name] = t;
    return t;
  }

  int chapterIndex(int book, int chapter) => books[book].firstChapter + chapter - 1;
  int chapterFirstVerse(int globalChapter) => chapters[globalChapter];
  int versesInChapter(int book, int chapter) {
    final c = chapterIndex(book, chapter);
    return chapters[c + 1] - chapters[c];
  }

  int globalVerse(int book, int chapter, int verse) => chapters[chapterIndex(book, chapter)] + verse - 1;

  List<VerseData> chapter(int book, int chapter) {
    final c = chapterIndex(book, chapter);
    final out = <VerseData>[];
    for (var v = chapters[c]; v < chapters[c + 1]; v++) {
      out.add(VerseData(v, v - chapters[c] + 1, verseFlags[v], kjv.line(v), tags.line(v)));
    }
    return out;
  }

  List<Heading> headingsFor(int verse) => headings.where((h) => h.verse == verse).toList();

  /// Global verse number -> (book, chapter, verse).
  (int, int, int) locate(int v) {
    var lo = 0, hi = chapters.length - 2;
    while (lo < hi) {
      final mid = (lo + hi + 1) ~/ 2;
      if (chapters[mid] <= v) {
        lo = mid;
      } else {
        hi = mid - 1;
      }
    }
    final gc = lo;
    var b = books.length - 1;
    while (b > 0 && books[b].firstChapter > gc) {
      b--;
    }
    return (b, gc - books[b].firstChapter + 1, v - chapters[gc] + 1);
  }

  /// "John 3:16" (Psalms is "Psalm" for one verse).
  String ref(int book, int chapter, [int verse = 0, int last = 0]) {
    var name = books[book].name;
    if (verse > 0 && name == 'Psalms') name = 'Psalm';
    var r = '$name $chapter';
    if (verse > 0) r += ':$verse';
    if (last > verse) r += '–$last';
    return r;
  }

  /// "Psalms 23:1": the form written in bookmarks.txt, notes.txt and highlights.txt.
  String fileRef(int book, int chapter, int verse) => '${books[book].name} $chapter:$verse';

  /// "John, chapter 3, verse 16".
  String sayRef(int book, int chapter, int verse) {
    final b = books[book];
    if (b.chapters == 1) return '${b.name}, verse $verse';
    return '${b.name}, chapter $chapter, verse $verse';
  }

  /// Book index for a name as written in the user files (name, short name or osis id).
  int findBookName(String name) {
    var n = name.trim().toLowerCase();
    if (n == 'psalm') n = 'psalms';
    for (final b in books) {
      if (n == b.name.toLowerCase() || n == b.shortName.toLowerCase() || n == b.osis.toLowerCase()) return b.index;
    }
    return -1;
  }

  /// "John 3:16" as written by [ref] or found in the user files -> (book, chapter, verse).
  (int, int, int)? parseRefLine(String line) {
    line = line.trim();
    final sp = line.lastIndexOf(' '), colon = line.lastIndexOf(':');
    if (sp <= 0 || colon < sp) return null;
    final b = findBookName(line.substring(0, sp));
    final c = int.tryParse(line.substring(sp + 1, colon)) ?? 0;
    final v = int.tryParse(line.substring(colon + 1)) ?? 0;
    if (b < 0 || c < 1 || c > books[b].chapters || v < 1) return null;
    return (b, c, v);
  }
}

class PackError implements Exception {
  final String message;
  PackError(this.message);
  @override
  String toString() => message;
}

/// Compare two references in Bible order.
int compareRefs(int b1, int c1, int v1, int b2, int c2, int v2) {
  if (b1 != b2) return b1 - b2;
  if (c1 != c2) return c1 - c2;
  return v1 - v2;
}
