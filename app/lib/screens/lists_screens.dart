// Root Word - Bookmarks and Notes, and the note editor.
import 'package:flutter/material.dart';

import '../app_state.dart';
import '../main.dart';
import '../theme.dart';
import '../userdata.dart';

/// Write or change the note on a verse. [start] fills a new note (Study's headings).
Future<void> editNote(BuildContext context, AppState a, VerseKey key, {String start = ''}) async {
  final user = a.user!;
  final p = a.pack!;
  final c = RwColors.of(a.settings.night);
  final had = user.noteFor(key);
  final text = TextEditingController(text: had?.text ?? start);
  final verse = p.kjv.line(p.globalVerse(key.book, key.chapter, key.verse));
  final saved = await showDialog<bool>(
    context: context,
    builder: (dialog) => AlertDialog(
      backgroundColor: c.bg,
      title: Text('Note on ${p.ref(key.book, key.chapter, key.verse)}',
          style: TextStyle(color: c.verseNum, fontFamily: bodyFont, fontWeight: FontWeight.bold)),
      content: SizedBox(
        width: 640,
        child: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(verse, style: TextStyle(color: c.heading, fontFamily: bodyFont, fontSize: 16, height: 1.4)),
            const SizedBox(height: 14),
            TextField(
              controller: text,
              autofocus: true,
              minLines: 6,
              maxLines: 16,
              style: TextStyle(fontFamily: bodyFont, fontSize: 18, color: c.text),
              decoration: const InputDecoration(border: OutlineInputBorder(), hintText: 'Write your note'),
            ),
          ],
        ),
      ),
      actions: [
        if (had != null)
          TextButton(
            onPressed: () {
              text.text = '';
              Navigator.pop(dialog, true);
            },
            child: Text('Delete note', style: TextStyle(color: c.red)),
          ),
        TextButton(onPressed: () => Navigator.pop(dialog, false), child: const Text('Cancel')),
        FilledButton(onPressed: () => Navigator.pop(dialog, true), child: const Text('Save')),
      ],
    ),
  );
  if (saved == true) user.setNote(key, text.text);
  if (user.error != null && context.mounted) {
    ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(user.error!)));
  }
}

class BookmarksScreen extends StatelessWidget {
  const BookmarksScreen({super.key});
  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final c = RwColors.of(a.settings.night);
    final p = a.pack!;
    final marks = a.user!.bookmarks;
    return Scaffold(
      appBar: AppBar(title: const Text('Bookmarks')),
      body: marks.isEmpty
          ? _empty(c, 'No bookmarks yet. Right-click or press and hold a verse, then choose Bookmark.')
          : _list(
              c,
              [
                for (final k in marks)
                  ListTile(
                    leading: Icon(Icons.bookmark, color: c.red),
                    title: Text(p.ref(k.book, k.chapter, k.verse),
                        style: TextStyle(fontWeight: FontWeight.bold, color: c.verseNum, fontFamily: bodyFont, fontSize: 18)),
                    subtitle: Text(p.kjv.line(p.globalVerse(k.book, k.chapter, k.verse)),
                        maxLines: 2, overflow: TextOverflow.ellipsis, style: TextStyle(color: c.text, fontFamily: bodyFont, fontSize: 16)),
                    trailing: IconButton(
                      tooltip: 'Remove',
                      icon: const Icon(Icons.close),
                      onPressed: () => a.user!.toggleBookmark(k),
                    ),
                    onTap: () {
                      a.openChapter(k.book, k.chapter, verse: k.verse);
                      Navigator.pop(context);
                    },
                  ),
              ],
            ),
    );
  }
}

class NotesScreen extends StatelessWidget {
  const NotesScreen({super.key});
  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final c = RwColors.of(a.settings.night);
    final p = a.pack!;
    final notes = a.user!.notes;
    return Scaffold(
      appBar: AppBar(title: const Text('Notes')),
      body: notes.isEmpty
          ? _empty(c, 'No notes yet. Right-click or press and hold a verse, then choose Note.')
          : _list(
              c,
              [
                for (final n in notes)
                  ListTile(
                    leading: Icon(Icons.sticky_note_2, color: c.noteRibbon),
                    title: Text(n.key == null ? n.rawRef : p.ref(n.key!.book, n.key!.chapter, n.key!.verse),
                        style: TextStyle(fontWeight: FontWeight.bold, color: c.verseNum, fontFamily: bodyFont, fontSize: 18)),
                    subtitle: Text(n.text,
                        maxLines: 3, overflow: TextOverflow.ellipsis, style: TextStyle(color: c.text, fontFamily: bodyFont, fontSize: 16)),
                    trailing: n.key == null
                        ? null
                        : IconButton(tooltip: 'Edit', icon: const Icon(Icons.edit), onPressed: () => editNote(context, a, n.key!)),
                    onTap: n.key == null
                        ? null
                        : () {
                            a.openChapter(n.key!.book, n.key!.chapter, verse: n.key!.verse);
                            Navigator.pop(context);
                          },
                  ),
              ],
            ),
    );
  }
}

Widget _empty(RwColors c, String text) => Center(
      child: Padding(
        padding: const EdgeInsets.all(40),
        child: Text(text, textAlign: TextAlign.center, style: TextStyle(fontSize: 18, color: c.heading)),
      ),
    );

Widget _list(RwColors c, List<Widget> tiles) => Center(
      child: ConstrainedBox(
        constraints: const BoxConstraints(maxWidth: 860),
        child: ListView.separated(
          padding: const EdgeInsets.all(16),
          itemCount: tiles.length,
          separatorBuilder: (_, __) => Divider(color: c.line),
          itemBuilder: (_, i) => tiles[i],
        ),
      ),
    );
