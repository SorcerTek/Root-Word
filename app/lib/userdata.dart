// Root Word - bookmarks, notes and highlights, kept as plain text files in the
// rootword folder:
//   bookmarks.txt   one "Book chapter:verse" per line, newest first
//   notes.txt       each note starts with "== Book chapter:verse"
//   highlights.txt  "Book chapter:verse colour"
import 'dart:io';

import 'package:flutter/foundation.dart';

import 'pack.dart';

class VerseKey {
  final int book, chapter, verse;
  const VerseKey(this.book, this.chapter, this.verse);
  @override
  bool operator ==(Object other) => other is VerseKey && other.book == book && other.chapter == chapter && other.verse == verse;
  @override
  int get hashCode => Object.hash(book, chapter, verse);
  int compareTo(VerseKey o) => compareRefs(book, chapter, verse, o.book, o.chapter, o.verse);
}

class Note {
  VerseKey? key; // null: the reference could not be read (rawRef keeps it)
  String rawRef;
  String text;
  Note(this.key, this.text, [this.rawRef = '']);
}

/// Highlight colours: name, day colour, night colour (firmware/src/ui.h).
class HighlightColor {
  final String name;
  final int day, night;
  const HighlightColor(this.name, this.day, this.night);
}

const highlightColors = [
  HighlightColor('None', 0, 0),
  HighlightColor('Yellow', 0xFFE45C, 0xE6C531),
  HighlightColor('Green', 0xA6E08A, 0x62BF58),
  HighlightColor('Blue', 0x9CC8F2, 0x6AA6E8),
  HighlightColor('Pink', 0xF5A8C8, 0xEE8DB8),
];

class UserData extends ChangeNotifier {
  final Pack pack;
  final List<VerseKey> bookmarks = [];
  final List<Note> notes = [];
  final Map<VerseKey, int> highlights = {};
  String? error; // the last save that failed

  UserData(this.pack) {
    _loadBookmarks();
    _loadNotes();
    _loadHighlights();
  }

  File _file(String name) => File('${pack.root}/$name');

  List<String> _lines(String name) {
    final f = _file(name);
    if (!f.existsSync()) return const [];
    try {
      return f.readAsStringSync().split('\n').map((l) => l.endsWith('\r') ? l.substring(0, l.length - 1) : l).toList();
    } catch (_) {
      return const [];
    }
  }

  void _write(String name, String text) {
    try {
      _file(name).writeAsStringSync(text);
      error = null;
    } catch (e) {
      error = 'Could not save $name: $e';
    }
    notifyListeners();
  }

  // ------------------------------------------------------------ bookmarks

  void _loadBookmarks() {
    bookmarks.clear();
    for (final line in _lines('bookmarks.txt')) {
      final r = pack.parseRefLine(line);
      if (r != null) bookmarks.add(VerseKey(r.$1, r.$2, r.$3));
    }
  }

  bool isBookmarked(VerseKey k) => bookmarks.contains(k);

  /// Returns true if the verse is now bookmarked.
  bool toggleBookmark(VerseKey k) {
    final had = bookmarks.remove(k);
    if (!had) bookmarks.insert(0, k);
    _write('bookmarks.txt', bookmarks.map((b) => '${pack.fileRef(b.book, b.chapter, b.verse)}\n').join());
    return !had;
  }

  // ------------------------------------------------------------ notes

  void _loadNotes() {
    notes.clear();
    var inNote = false;
    for (final line in _lines('notes.txt')) {
      if (line.startsWith('== ')) {
        final r = pack.parseRefLine(line.substring(3));
        notes.add(r == null ? Note(null, '', line.substring(3)) : Note(VerseKey(r.$1, r.$2, r.$3), ''));
        inNote = true;
        continue;
      }
      if (!inNote) continue; // the explanation at the top of the file
      final n = notes.last;
      n.text = n.text.isEmpty ? line : '${n.text}\n$line';
    }
    for (final n in notes) {
      n.text = n.text.trim();
    }
    _sortNotes();
  }

  void _sortNotes() {
    notes.sort((a, b) {
      if (a.key == null || b.key == null) return (a.key == null ? 1 : 0) - (b.key == null ? 1 : 0);
      return a.key!.compareTo(b.key!);
    });
  }

  Note? noteFor(VerseKey k) {
    for (final n in notes) {
      if (n.key == k) return n;
    }
    return null;
  }

  /// Save a note's text; empty text deletes the note.
  void setNote(VerseKey k, String text) {
    text = text.trim();
    final n = noteFor(k);
    if (text.isEmpty) {
      if (n != null) notes.remove(n);
    } else if (n != null) {
      n.text = text;
    } else {
      notes.add(Note(k, text));
      _sortNotes();
    }
    final b = StringBuffer('# Root Word notes. Each note starts with a line "== Book chapter:verse"\n'
        '# (== John 3:16) and runs to the next such line. You can read and edit\n'
        '# this file on a computer.\n');
    for (final n in notes) {
      final ref = n.key == null ? n.rawRef : pack.fileRef(n.key!.book, n.key!.chapter, n.key!.verse);
      b.write('\n== $ref\n${n.text}\n');
    }
    _write('notes.txt', b.toString());
  }

  // ------------------------------------------------------------ highlights

  void _loadHighlights() {
    highlights.clear();
    for (var line in _lines('highlights.txt')) {
      line = line.trim();
      if (line.isEmpty || line.startsWith('#')) continue;
      final sp = line.lastIndexOf(' ');
      if (sp <= 0) continue;
      final name = line.substring(sp + 1).toLowerCase();
      final color = highlightColors.indexWhere((c) => c.name.toLowerCase() == name);
      final r = pack.parseRefLine(line.substring(0, sp));
      if (color > 0 && r != null) highlights[VerseKey(r.$1, r.$2, r.$3)] = color;
    }
  }

  int highlightOf(VerseKey k) => highlights[k] ?? 0;

  void setHighlight(VerseKey k, int color) {
    if (color <= 0) {
      highlights.remove(k);
    } else {
      highlights[k] = color;
    }
    final keys = highlights.keys.toList()..sort((a, b) => a.compareTo(b));
    final b = StringBuffer('# Root Word highlights: one verse per line, then its colour (yellow, green, blue or pink).\n');
    for (final k in keys) {
      b.write('${pack.fileRef(k.book, k.chapter, k.verse)} ${highlightColors[highlights[k]!].name}\n');
    }
    _write('highlights.txt', b.toString());
  }
}
