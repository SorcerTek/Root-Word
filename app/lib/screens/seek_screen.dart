// Root Word - Seek: type what you remember of a passage, or a reference.
import 'package:flutter/material.dart';

import '../main.dart';
import '../seek.dart';
import '../settings.dart';
import '../theme.dart';
import '../verseref.dart';

class SeekScreen extends StatefulWidget {
  const SeekScreen({super.key});
  @override
  State<SeekScreen> createState() => _SeekScreenState();
}

class _SeekScreenState extends State<SeekScreen> {
  final _text = TextEditingController();
  List<SeekResult> _results = [];
  String _note = 'Type what you remember, such as "the Lord is my shepherd" or "love is patient", '
      'or a reference such as John 3:16.';
  bool _busy = false;

  Future<void> _run() async {
    final a = AppScope.read(context);
    final q = _text.text.trim();
    if (q.isEmpty) return;
    if (a.settings.on(Feature.seekGoto)) {
      final r = parseRef(q, a.pack!.books);
      if (r != null && r.chapter <= a.pack!.books[r.book].chapters) {
        final n = a.pack!.versesInChapter(r.book, r.chapter);
        a.openChapter(r.book, r.chapter, verse: r.verse.clamp(0, n), lastVerse: r.lastVerse.clamp(0, n));
        Navigator.pop(context);
        return;
      }
    }
    setState(() {
      _busy = true;
      _note = 'Seeking…';
    });
    try {
      final seek = await a.seek();
      await Future<void>.delayed(const Duration(milliseconds: 16)); // let "Seeking" show
      final res = seek.search(q, byMeaning: a.settings.on(Feature.seekMeaning));
      setState(() {
        _results = res;
        _note = res.isEmpty ? 'Nothing found. Try other words.' : '';
      });
    } catch (e) {
      setState(() => _note = e.toString());
    } finally {
      setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final c = RwColors.of(a.settings.night);
    final p = a.pack!;
    return Scaffold(
      appBar: AppBar(title: const Text('Seek')),
      body: Center(
        child: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 860),
          child: Column(
            children: [
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 20, 20, 8),
                child: TextField(
                  controller: _text,
                  autofocus: true,
                  textInputAction: TextInputAction.search,
                  onSubmitted: (_) => _run(),
                  style: const TextStyle(fontSize: 20),
                  decoration: InputDecoration(
                    hintText: 'What do you remember of it?',
                    border: const OutlineInputBorder(),
                    suffixIcon: IconButton(icon: const Icon(Icons.search), onPressed: _busy ? null : _run),
                  ),
                ),
              ),
              if (_note.isNotEmpty)
                Padding(
                  padding: const EdgeInsets.all(20),
                  child: Text(_note, style: TextStyle(fontSize: 17, color: c.heading)),
                ),
              Expanded(
                child: ListView.separated(
                  padding: const EdgeInsets.fromLTRB(20, 0, 20, 30),
                  itemCount: _results.length,
                  separatorBuilder: (_, __) => Divider(color: c.line),
                  itemBuilder: (context, i) {
                    final r = _results[i];
                    final ref = p.ref(r.book, r.chapter, r.first, r.last);
                    return ListTile(
                      title: Text(ref,
                          style: TextStyle(fontWeight: FontWeight.bold, color: c.verseNum, fontSize: 18, fontFamily: bodyFont)),
                      subtitle: Text(
                        r.text,
                        style: TextStyle(fontSize: 17, color: c.text, fontFamily: bodyFont, height: 1.35),
                      ),
                      onTap: () {
                        a.openChapter(r.book, r.chapter, verse: r.first, lastVerse: r.last);
                        Navigator.pop(context);
                      },
                    );
                  },
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}
