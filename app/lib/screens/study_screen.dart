// Root Word - Study: two practices (Chapter and Verse, Books in Order) and the
// guides from rootword/study.
import 'dart:math';

import 'package:flutter/material.dart';

import '../app_state.dart';
import '../main.dart';
import '../study.dart';
import '../theme.dart';
import '../userdata.dart';
import '../verseref.dart';
import 'lists_screens.dart';

class StudyScreen extends StatelessWidget {
  const StudyScreen({super.key});
  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final c = RwColors.of(a.settings.night);
    final guides = loadGuides(a.pack!.root);
    Widget tile(String title, String about, IconData icon, VoidCallback onTap) => ListTile(
          leading: Icon(icon, color: c.verseNum),
          title: Text(title, style: TextStyle(fontWeight: FontWeight.bold, fontSize: 18, color: c.text)),
          subtitle: Text(about, style: TextStyle(fontSize: 15, color: c.heading)),
          onTap: onTap,
        );
    void push(Widget w) => Navigator.push(context, MaterialPageRoute(builder: (_) => w));
    return Scaffold(
      appBar: AppBar(title: const Text('Study')),
      body: Center(
        child: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 860),
          child: ListView(
            padding: const EdgeInsets.all(16),
            children: [
              _heading('Practice', c),
              tile('Chapter and Verse', 'A verse is shown: find its book, chapter and verse.', Icons.school,
                  () => push(const PracticeScreen(mode: 0))),
              tile('Books in Order', 'Which book comes next? Learn the 66 books in order.', Icons.format_list_numbered,
                  () => push(const PracticeScreen(mode: 1))),
              _heading('Ways to study', c),
              if (guides.isEmpty)
                Padding(
                  padding: const EdgeInsets.all(16),
                  child: Text('No guides yet. Copy the study folder into the rootword folder.',
                      style: TextStyle(color: c.heading, fontSize: 16)),
                ),
              for (final g in guides) tile(g.title, g.about, Icons.menu_book, () => push(GuideScreen(guide: g))),
            ],
          ),
        ),
      ),
    );
  }
}

Widget _heading(String t, RwColors c) => Padding(
      padding: const EdgeInsets.fromLTRB(16, 20, 16, 6),
      child: Text(t, style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold, color: c.heading)),
    );

class GuideScreen extends StatelessWidget {
  final Guide guide;
  const GuideScreen({super.key, required this.guide});

  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final c = RwColors.of(a.settings.night);
    final ref = guide.read.isEmpty ? null : parseRef(guide.read, a.pack!.books);
    final size = a.settings.textSize;
    final body = <Widget>[];
    final para = StringBuffer();
    void flush() {
      if (para.isEmpty) return;
      body.add(Padding(
        padding: const EdgeInsets.only(bottom: 14),
        child: Text(para.toString(), style: TextStyle(fontFamily: bodyFont, fontSize: size * 0.9, height: 1.5, color: c.text)),
      ));
      para.clear();
    }

    for (final line in guide.body) {
      final t = line.trim();
      if (t.isEmpty) {
        flush();
      } else if (t.startsWith('## ')) {
        flush();
        body.add(Padding(
          padding: const EdgeInsets.only(top: 10, bottom: 8),
          child: Text(t.substring(3),
              style: TextStyle(fontFamily: bodyFont, fontSize: size, fontWeight: FontWeight.bold, color: c.verseNum)),
        ));
      } else if (t.startsWith('- ')) {
        flush();
        body.add(Padding(
          padding: const EdgeInsets.only(left: 12, bottom: 6),
          child: Text('•  ${t.substring(2)}',
              style: TextStyle(fontFamily: bodyFont, fontSize: size * 0.9, height: 1.45, color: c.text)),
        ));
      } else {
        if (para.isNotEmpty) para.write(' ');
        para.write(t);
      }
    }
    flush();
    return Scaffold(
      appBar: AppBar(title: Text(guide.title)),
      body: Center(
        child: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 820),
          child: ListView(
            padding: const EdgeInsets.fromLTRB(28, 24, 28, 40),
            children: [
              ...body,
              if (ref != null) ...[
                const SizedBox(height: 12),
                Wrap(spacing: 12, runSpacing: 12, children: [
                  FilledButton.icon(
                    icon: const Icon(Icons.menu_book),
                    label: Text('Read ${guide.read}'),
                    onPressed: () {
                      a.openChapter(ref.book, ref.chapter, verse: ref.verse, lastVerse: ref.lastVerse);
                      Navigator.of(context).popUntil((r) => r.isFirst);
                    },
                  ),
                  if (guide.note.isNotEmpty && ref.verse > 0)
                    OutlinedButton.icon(
                      icon: Icon(Icons.sticky_note_2, color: c.noteRibbon),
                      label: const Text('Start a note'),
                      onPressed: () => editNote(context, a, VerseKey(ref.book, ref.chapter, ref.verse),
                          start: guide.note.split('|').map((h) => '$h\n').join('\n')),
                    ),
                ]),
              ],
            ],
          ),
        ),
      ),
    );
  }
}

// ------------------------------------------------------------ practice

const _famous = [
  'Genesis 1:1', 'Joshua 1:9', 'Psalm 23:1', 'Psalm 119:105', 'Proverbs 3:5-6', 'Isaiah 40:31', 'Jeremiah 29:11',
  'Micah 6:8', 'Matthew 6:33', 'Matthew 28:19', 'John 1:1', 'John 3:16', 'John 14:6', 'Romans 3:23', 'Romans 8:28',
  '1 Corinthians 13:4', 'Galatians 5:22', 'Ephesians 2:8-9', 'Philippians 4:13', 'Hebrews 11:1', 'James 1:5',
  '1 John 1:9', 'Revelation 21:4',
];

class _Q {
  final int book, chapter, first, last;
  const _Q(this.book, this.chapter, this.first, this.last);
}

class PracticeScreen extends StatefulWidget {
  final int mode; // 0: Chapter and Verse, 1: Books in Order
  const PracticeScreen({super.key, required this.mode});
  @override
  State<PracticeScreen> createState() => _PracticeScreenState();
}

class _PracticeScreenState extends State<PracticeScreen> {
  final _rnd = Random();
  final List<_Q> _pool = [];
  int _step = 0, _lastPick = -1, _misses = 0, _asked = 0, _firstTry = 0;
  _Q _q = const _Q(0, 1, 1, 1);
  String _text = '', _msg = '';
  bool _good = true;
  List<int> _choices = [];
  final Set<int> _wrong = {};
  late AppState a;

  @override
  void initState() {
    super.initState();
    a = AppScope.read(context);
    if (widget.mode == 0) _buildPool();
    _next();
  }

  void _buildPool() {
    void add(int b, int c, int f, int l) {
      if (_pool.any((p) => p.book == b && p.chapter == c && p.first == f)) return;
      _pool.add(_Q(b, c, f, l));
    }

    final u = a.user!;
    for (final m in u.bookmarks) {
      add(m.book, m.chapter, m.verse, m.verse);
    }
    for (final n in u.notes) {
      if (n.key != null) add(n.key!.book, n.key!.chapter, n.key!.verse, n.key!.verse);
    }
    for (final k in u.highlights.keys) {
      add(k.book, k.chapter, k.verse, k.verse);
    }
    void addRef(String s) {
      final r = parseRef(s, a.pack!.books);
      if (r != null && r.verse > 0 && r.chapter <= a.pack!.books[r.book].chapters) {
        add(r.book, r.chapter, r.verse, r.lastVerse > r.verse ? r.lastVerse : r.verse);
      }
    }

    try {
      for (final line in loadDailyLines(a.pack!)) {
        addRef(line);
      }
    } catch (_) {}
    if (_pool.length < 10) _famous.forEach(addRef);
  }

  void _pick(int answer, int lo, int hi, int spread) {
    final c = <int>{answer};
    if (hi - lo + 1 <= 4) {
      c
        ..clear()
        ..addAll([for (var i = lo; i <= hi; i++) i]);
    } else {
      for (var tries = 0; c.length < 4 && tries < 200; tries++) {
        final x = tries < 40 ? max(lo, answer - spread) : lo, y = tries < 40 ? min(hi, answer + spread) : hi;
        c.add(x + _rnd.nextInt(y - x + 1));
      }
    }
    _choices = c.toList()..sort();
    _wrong.clear();
  }

  void _next() {
    _misses = 0;
    _msg = '';
    _step = 0;
    if (widget.mode == 1) {
      int t;
      do {
        t = 1 + _rnd.nextInt(65);
      } while (t == _lastPick);
      _lastPick = t;
      _q = _Q(t, 1, 1, 1);
      _pick(t, 0, 65, 6);
    } else {
      if (_pool.isEmpty) return;
      int i;
      do {
        i = _rnd.nextInt(_pool.length);
      } while (i == _lastPick && _pool.length > 1);
      _lastPick = i;
      _q = _pool[i];
      final p = a.pack!;
      _text = [
        for (var v = _q.first; v <= _q.last && v < _q.first + 3; v++) p.kjv.line(p.globalVerse(_q.book, _q.chapter, v))
      ].join(' ');
      _pick(_q.book, 0, 65, 8);
    }
    setState(() {});
  }

  String _label(int v) {
    if (widget.mode == 1 || _step == 0) return a.pack!.books[v].name;
    return _step == 1 ? 'Chapter $v' : 'Verse $v';
  }

  void _choose(int i) {
    final v = _choices[i];
    final p = a.pack!;
    final q = _q;
    setState(() {
      if (widget.mode == 1) {
        if (v == q.book) {
          _step = 1;
          _asked++;
          if (_misses == 0) _firstTry++;
          _msg = 'Yes. ${bookPlace(p, v)}';
          _good = true;
        } else {
          _wrong.add(i);
          _misses++;
          _msg = 'Not quite. ${p.books[v].name} is book ${v + 1}, so look ${v < q.book ? 'further on.' : 'further back.'}';
          _good = false;
        }
        return;
      }
      final answer = _step == 0 ? q.book : _step == 1 ? q.chapter : q.first;
      if (v != answer) {
        _wrong.add(i);
        _misses++;
        _good = false;
        if (_step == 0) {
          _msg = (v < 39) != (q.book < 39)
              ? 'Not quite. A hint: it is in the ${q.book < 39 ? 'Old' : 'New'} Testament.'
              : 'Not quite. A hint: it is in ${bookGroup(q.book)}.';
        } else {
          _msg = 'Not quite: it is a ${answer > v ? 'later' : 'earlier'} ${_step == 1 ? 'chapter' : 'verse'}.';
        }
        return;
      }
      _good = true;
      final b = p.books[q.book];
      if (_step == 0) {
        _msg = 'Yes, ${b.name}. ${bookPlace(p, q.book)}';
        if (b.chapters == 1) {
          _msg += ' It has only one chapter, so people just say the verse.';
          _step = 2;
          _pick(q.first, 1, p.versesInChapter(q.book, 1), 5);
        } else {
          _step = 1;
          _pick(q.chapter, 1, b.chapters, 6);
        }
      } else if (_step == 1) {
        _msg = 'Yes, chapter ${q.chapter} of ${b.chapters}.';
        _step = 2;
        _pick(q.first, 1, p.versesInChapter(q.book, q.chapter), 5);
      } else {
        _step = 3;
        _asked++;
        if (_misses == 0) _firstTry++;
        _msg = 'Say it: ${p.sayRef(q.book, q.chapter, q.first)}${q.last > q.first ? ' to ${q.last}' : ''}.';
      }
    });
  }

  String _soFar() {
    final p = a.pack!;
    final book = _step >= 1 ? p.books[_q.book].name : '____';
    final ch = _step >= 2 ? '${_q.chapter}' : '__';
    final v = _step >= 3 ? '${_q.first}${_q.last > _q.first ? '-${_q.last}' : ''}' : '__';
    return '$book $ch:$v';
  }

  @override
  Widget build(BuildContext context) {
    final c = RwColors.of(a.settings.night);
    final p = a.pack!;
    final found = (widget.mode == 0 && _step == 3) || (widget.mode == 1 && _step == 1);
    final children = <Widget>[];
    if (widget.mode == 0 && _pool.isEmpty) {
      children.add(Text('No verses to practise with. Copy dailybread.txt into the rootword folder.',
          style: TextStyle(color: c.heading, fontSize: 18)));
    } else if (widget.mode == 0) {
      const ask = ['Which book is it in?', 'Which chapter?', 'Which verse?', 'Found it!'];
      children.addAll([
        Text(_soFar(), textAlign: TextAlign.center, style: TextStyle(fontSize: 34, fontWeight: FontWeight.bold, color: c.verseNum)),
        const SizedBox(height: 10),
        Text(ask[_step], textAlign: TextAlign.center, style: TextStyle(fontSize: 22, fontWeight: FontWeight.bold, color: c.heading)),
        const SizedBox(height: 18),
        Text('“$_text”', style: TextStyle(fontFamily: bodyFont, fontSize: a.settings.textSize, height: 1.5, color: c.text)),
      ]);
    } else {
      final before = [for (var b = max(0, _q.book - 3); b < _q.book; b++) p.books[b].name].join(',  ');
      children.addAll([
        Text(found ? '$before,  ${p.books[_q.book].name}' : '$before,  ...',
            textAlign: TextAlign.center, style: TextStyle(fontSize: 28, fontWeight: FontWeight.bold, color: c.verseNum)),
        const SizedBox(height: 10),
        Text(found ? 'Found it!' : 'Which book comes next?',
            textAlign: TextAlign.center, style: TextStyle(fontSize: 22, fontWeight: FontWeight.bold, color: c.heading)),
      ]);
    }
    if (_msg.isNotEmpty) {
      children.addAll([
        const SizedBox(height: 18),
        Text(_msg, style: TextStyle(fontSize: 18, color: _good ? c.verseNum : c.red)),
      ]);
    }
    if (_asked > 0) {
      children.addAll([
        const SizedBox(height: 10),
        Text('$_firstTry of $_asked found on the first try.', style: TextStyle(fontSize: 15, color: c.heading)),
      ]);
    }
    children.add(const SizedBox(height: 26));
    if (found) {
      children.add(Wrap(spacing: 12, alignment: WrapAlignment.center, children: [
        if (widget.mode == 0)
          OutlinedButton(
            onPressed: () {
              a.openChapter(_q.book, _q.chapter, verse: _q.first, lastVerse: _q.last);
              Navigator.of(context).popUntil((r) => r.isFirst);
            },
            child: const Padding(padding: EdgeInsets.all(12), child: Text('Open it', style: TextStyle(fontSize: 18))),
          ),
        FilledButton(
          onPressed: _next,
          child: Padding(
              padding: const EdgeInsets.all(12),
              child: Text(widget.mode == 0 ? 'Next verse' : 'Next book', style: const TextStyle(fontSize: 18))),
        ),
      ]));
    } else if (!(widget.mode == 0 && _pool.isEmpty)) {
      children.add(Wrap(
        spacing: 12,
        runSpacing: 12,
        alignment: WrapAlignment.center,
        children: [
          for (var i = 0; i < _choices.length; i++)
            SizedBox(
              width: 300,
              child: OutlinedButton(
                onPressed: _wrong.contains(i) ? null : () => _choose(i),
                child: Padding(padding: const EdgeInsets.all(14), child: Text(_label(_choices[i]), style: const TextStyle(fontSize: 18))),
              ),
            ),
        ],
      ));
    }
    return Scaffold(
      appBar: AppBar(title: Text(widget.mode == 0 ? 'Chapter and Verse' : 'Books in Order')),
      body: Center(
        child: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 760),
          child: ListView(padding: const EdgeInsets.all(28), children: children),
        ),
      ),
    );
  }
}
