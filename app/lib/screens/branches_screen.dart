// Root Word - Branches: the passages that tell the same story as a verse or say
// the same thing, then links from its single words. Click a verse to read it; click its branch button to follow it on.
import 'package:flutter/material.dart';

import '../app_state.dart';
import '../branches.dart';
import '../main.dart';
import '../theme.dart';
import 'help_screen.dart';

void openBranches(BuildContext context, AppState a, int verse) =>
    Navigator.of(context).push(MaterialPageRoute(builder: (_) => BranchesScreen(verse: verse)));

class BranchesScreen extends StatefulWidget {
  final int verse; // global verse number
  const BranchesScreen({super.key, required this.verse});
  @override
  State<BranchesScreen> createState() => _BranchesScreenState();
}

class _BranchesScreenState extends State<BranchesScreen> {
  static const _shown = 3; // verses shown for a word before "Show all"
  late final Future<List<BranchGroup>> _groups;
  bool _started = false;
  final Set<int> _open = {};

  AppState get app => AppScope.of(context);

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (_started) return;
    _started = true;
    final a = app;
    _groups = BranchData.bundled().then((d) => d.of(a.pack!, widget.verse));
  }

  String _refOf(BranchRef r) {
    final p = app.pack!;
    final (b, c, v) = p.locate(r.first);
    return p.ref(b, c, v, v + r.last - r.first);
  }

  String _textOf(BranchRef r) {
    final p = app.pack!;
    return [for (var v = r.first; v <= r.last; v++) p.kjv.line(v)].join(' ');
  }

  void _read(BranchRef r) {
    final a = app;
    final (b, c, v) = a.pack!.locate(r.first);
    a.openChapter(b, c, verse: v, lastVerse: v + r.last - r.first);
    Navigator.of(context).popUntil((route) => route.isFirst);
  }

  Widget _tile(RwColors c, BranchRef r) => ListTile(
        contentPadding: const EdgeInsets.only(left: 16, right: 4),
        title: Text(_refOf(r),
            style: TextStyle(fontFamily: bodyFont, fontWeight: FontWeight.bold, fontSize: 17, color: c.verseNum)),
        subtitle: Text(_textOf(r),
            maxLines: 3,
            overflow: TextOverflow.ellipsis,
            style: TextStyle(fontFamily: bodyFont, fontSize: 16, height: 1.35, color: c.text)),
        trailing: IconButton(
          tooltip: 'Branches of ${_refOf(BranchRef(r.first, r.first))}',
          icon: Icon(Icons.account_tree, color: c.heading),
          onPressed: () => openBranches(context, app, r.first),
        ),
        onTap: () => _read(r),
      );

  /// The verse, with the words that have branches in bold.
  Widget _verse(RwColors c, String text, List<BranchGroup> groups) {
    final lower = text.toLowerCase();
    final marks = <(int, int)>[];
    for (final g in groups.where((g) => g.words.isNotEmpty)) {
      final at = RegExp('\\b${RegExp.escape(g.words.toLowerCase())}\\b').firstMatch(lower);
      if (at != null && !marks.any((m) => at.start < m.$2 && m.$1 < at.end)) marks.add((at.start, at.end));
    }
    marks.sort((x, y) => x.$1.compareTo(y.$1));
    final spans = <TextSpan>[];
    var i = 0;
    for (final (s, e) in marks) {
      spans.add(TextSpan(text: text.substring(i, s)));
      spans.add(TextSpan(
          text: text.substring(s, e), style: TextStyle(fontWeight: FontWeight.bold, color: c.verseNum)));
      i = e;
    }
    spans.add(TextSpan(text: text.substring(i)));
    return Text.rich(TextSpan(children: spans),
        style: TextStyle(fontFamily: bodyFont, fontSize: 20, height: 1.5, color: c.text));
  }

  @override
  Widget build(BuildContext context) {
    final a = app;
    final c = RwColors.of(a.settings.night);
    final p = a.pack!;
    final (b, ch, v) = p.locate(widget.verse);
    final ref = p.ref(b, ch, v);
    return Scaffold(
      backgroundColor: c.bg,
      appBar: AppBar(
        title: Text('Branches of $ref'),
        actions: [
          IconButton(
            tooltip: 'How to use Branches',
            icon: const Icon(Icons.help_outline),
            onPressed: () => Navigator.of(context)
                .push(MaterialPageRoute(builder: (_) => const HelpScreen(topic: 'branches'))),
          ),
        ],
      ),
      body: FutureBuilder<List<BranchGroup>>(
        future: _groups,
        builder: (context, snap) {
          if (snap.hasError) {
            return Center(child: Text('Branches could not be opened: ${snap.error}', style: TextStyle(color: c.text)));
          }
          if (!snap.hasData) return const Center(child: CircularProgressIndicator());
          final groups = snap.data!;
          return Center(
            child: ConstrainedBox(
              constraints: const BoxConstraints(maxWidth: 860),
              child: ListView(
                padding: const EdgeInsets.fromLTRB(20, 16, 20, 32),
                children: [
                  _verse(c, p.kjv.line(widget.verse), groups),
                  const SizedBox(height: 6),
                  Text(
                      groups.isEmpty
                          ? 'No related verses were found for this one.'
                          : 'Click a passage to read it, or its branch button to follow it on.',
                      style: TextStyle(fontSize: 14, color: c.heading)),
                  for (var gi = 0; gi < groups.length; gi++) ...[
                    if (groups[gi].words.isNotEmpty && (gi == 0 || groups[gi - 1].words.isEmpty)) ...[
                      const SizedBox(height: 34),
                      Text('Word by word',
                          style: TextStyle(
                              fontFamily: bodyFont, fontSize: 24, fontWeight: FontWeight.bold, color: c.verseNum)),
                      Text('Other verses linked to single words of this one, from the Treasury of Scripture Knowledge.',
                          style: TextStyle(fontSize: 14, color: c.heading)),
                    ],
                    const SizedBox(height: 18),
                    Text.rich(
                      TextSpan(children: [
                        TextSpan(
                            text: groups[gi].words.isEmpty ? 'The same story or meaning' : '\u201C${groups[gi].words}\u201D',
                            style: TextStyle(
                                fontFamily: bodyFont,
                                fontSize: groups[gi].words.isEmpty ? 24 : 20,
                                fontWeight: FontWeight.bold,
                                color: groups[gi].words.isEmpty ? c.verseNum : c.text)),
                        TextSpan(
                            text: '   ${groups[gi].refs.length} ${groups[gi].refs.length == 1 ? 'passage' : 'passages'}',
                            style: TextStyle(fontSize: 14, color: c.heading)),
                      ]),
                    ),
                    if (groups[gi].note.isNotEmpty)
                      Text('In the margin: ${groups[gi].note}',
                          style: TextStyle(fontStyle: FontStyle.italic, fontSize: 14, color: c.heading)),
                    Divider(color: c.line),
                    for (final r in _open.contains(gi) || groups[gi].words.isEmpty ? groups[gi].refs : groups[gi].refs.take(_shown)) _tile(c, r),
                    if (groups[gi].refs.length > _shown && !_open.contains(gi) && groups[gi].words.isNotEmpty)
                      Align(
                        alignment: Alignment.centerLeft,
                        child: TextButton(
                          onPressed: () => setState(() => _open.add(gi)),
                          child: Text('Show all ${groups[gi].refs.length}'),
                        ),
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
}
