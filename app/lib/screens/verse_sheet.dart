// Root Word - the verse page: its reference in large type, then Bookmark,
// Note, Highlight, read aloud from here, and Copy.
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../app_state.dart';
import '../settings.dart';
import '../theme.dart';
import '../userdata.dart';
import '../waymarks.dart';
import 'branches_screen.dart';
import 'lists_screens.dart';
import 'map_screen.dart';

Future<void> showVerseSheet(BuildContext context, AppState a, int book, int chapter, int verse,
    {VoidCallback? onReadFromHere}) async {
  final c = RwColors.of(a.settings.night);
  final p = a.pack!;
  final key = VerseKey(book, chapter, verse);
  final text = p.kjv.line(p.globalVerse(book, chapter, verse));
  // The places the verse names, each once.
  final places = a.settings.on(Feature.waymarks)
      ? await Waymarks.load().then((w) =>
          {for (final m in w.inVerse(p.globalVerse(book, chapter, verse))) m.place: w.places[m.place]}.values.toList()).catchError((_) => <Place>[])
      : <Place>[];
  if (!context.mounted) return;
  return showModalBottomSheet(
    context: context,
    backgroundColor: c.bg,
    isScrollControlled: true,
    constraints: const BoxConstraints(maxWidth: 720),
    builder: (sheet) => ListenableBuilder(
      listenable: a,
      builder: (sheet, _) {
        final user = a.user!;
        final marked = user.isBookmarked(key);
        final hl = user.highlightOf(key);
        final s = a.settings;
        return SafeArea(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(28, 24, 28, 24),
            child: Column(
              mainAxisSize: MainAxisSize.min,
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                Text(p.ref(book, chapter, verse),
                    textAlign: TextAlign.center,
                    style: TextStyle(fontFamily: bodyFont, fontSize: 40, fontWeight: FontWeight.bold, color: c.verseNum)),
                const SizedBox(height: 12),
                Text(text, style: TextStyle(fontFamily: bodyFont, fontSize: 19, height: 1.45, color: c.text)),
                const SizedBox(height: 20),
                if (s.on(Feature.bookmarks))
                  FilledButton.icon(
                    style: FilledButton.styleFrom(backgroundColor: c.red, padding: const EdgeInsets.all(16)),
                    icon: Icon(marked ? Icons.bookmark_remove : Icons.bookmark_add),
                    label: Text(marked ? 'Remove bookmark' : 'Bookmark', style: const TextStyle(fontSize: 18)),
                    onPressed: () {
                      final now = user.toggleBookmark(key);
                      ScaffoldMessenger.of(context).showSnackBar(SnackBar(
                          content: Text('${now ? 'Bookmark added' : 'Bookmark removed'}: ${p.ref(book, chapter, verse)}')));
                      Navigator.pop(sheet);
                    },
                  ),
                const SizedBox(height: 10),
                Wrap(
                  spacing: 10,
                  runSpacing: 10,
                  alignment: WrapAlignment.center,
                  children: [
                    if (s.on(Feature.notes))
                      OutlinedButton.icon(
                        icon: Icon(Icons.sticky_note_2, color: c.noteRibbon),
                        label: Text(user.noteFor(key) == null ? 'Note' : 'Edit note'),
                        onPressed: () {
                          Navigator.pop(sheet);
                          editNote(context, a, key);
                        },
                      ),
                    if (s.on(Feature.branches))
                      OutlinedButton.icon(
                        icon: Icon(Icons.account_tree, color: c.verseNum),
                        label: const Text('Branches'),
                        onPressed: () {
                          Navigator.pop(sheet);
                          openBranches(context, a, p.globalVerse(book, chapter, verse));
                        },
                      ),
                    for (final w in places)
                      OutlinedButton.icon(
                        icon: Icon(Icons.place, color: c.red),
                        label: Text(w.name),
                        onPressed: () {
                          Navigator.pop(sheet);
                          openMap(context, place: w.id);
                        },
                      ),
                    if (s.on(Feature.shema) && onReadFromHere != null)
                      OutlinedButton.icon(
                        icon: const Icon(Icons.record_voice_over),
                        label: const Text('Read aloud from here'),
                        onPressed: () {
                          Navigator.pop(sheet);
                          onReadFromHere();
                        },
                      ),
                    OutlinedButton.icon(
                      icon: const Icon(Icons.copy),
                      label: const Text('Copy'),
                      onPressed: () {
                        Clipboard.setData(ClipboardData(text: '$text\n${p.ref(book, chapter, verse)} (KJV)'));
                        Navigator.pop(sheet);
                      },
                    ),
                  ],
                ),
                if (s.on(Feature.highlights)) ...[
                  const SizedBox(height: 18),
                  Row(
                    mainAxisAlignment: MainAxisAlignment.center,
                    children: [
                      for (var i = 0; i < highlightColors.length; i++)
                        Padding(
                          padding: const EdgeInsets.symmetric(horizontal: 6),
                          child: Tooltip(
                            message: i == 0 ? 'No highlight' : highlightColors[i].name,
                            child: InkWell(
                              customBorder: const CircleBorder(),
                              onTap: () => user.setHighlight(key, i),
                              child: Container(
                                width: 44,
                                height: 44,
                                decoration: BoxDecoration(
                                  shape: BoxShape.circle,
                                  color: c.highlight(i) ?? c.button,
                                  border: Border.all(color: hl == i ? c.verseNum : c.line, width: hl == i ? 3 : 1),
                                ),
                                child: i == 0 ? Icon(Icons.block, color: c.heading, size: 20) : null,
                              ),
                            ),
                          ),
                        ),
                    ],
                  ),
                ],
              ],
            ),
          ),
        );
      },
    ),
  );
}
