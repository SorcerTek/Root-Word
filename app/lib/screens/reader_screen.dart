// Root Word - the reader: one chapter, with Daily Bread above it, Shema and
// Lamplight, Wellspring (tap a word), and the verse menu (right-click or
// press and hold a verse) for bookmarks, notes and highlights.
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';
import 'package:scrollable_positioned_list/scrollable_positioned_list.dart';

import '../app_state.dart';
import '../main.dart';
import '../pack.dart';
import '../settings.dart';
import '../study.dart';
import '../theme.dart';
import '../userdata.dart';
import '../waymarks.dart';
import '../wellspring.dart';
import 'books_screen.dart';
import 'branches_screen.dart';
import 'help_screen.dart';
import 'lists_screens.dart';
import 'map_screen.dart';
import 'seek_screen.dart';
import 'settings_screen.dart';
import 'study_screen.dart';
import 'verse_sheet.dart';
import 'word_sheet.dart';

/// One run of text in a paragraph: a word (verse >= 0, word >= 0) or other text.
class _Seg {
  final String text;
  final int verse, word; // index within the chapter's verse list, word index; -1: not a word
  final TextStyle style;
  _Seg(this.text, this.verse, this.word, this.style);
}

/// One item of the list: a heading, a paragraph (one or more verses), or the Daily Bread card.
class _Item {
  final String kind; // daily, heading, para
  final String text; // heading text
  final List<int> verses; // indexes into the chapter's verses
  _Item(this.kind, {this.text = '', this.verses = const []});
}

class ReaderScreen extends StatefulWidget {
  const ReaderScreen({super.key});
  @override
  State<ReaderScreen> createState() => _ReaderScreenState();
}

class _ReaderScreenState extends State<ReaderScreen> {
  final _scroll = ItemScrollController();
  final _positions = ItemPositionsListener.create();
  List<VerseData> _verses = [];
  List<_Item> _items = [];
  int _shownBook = -1, _shownChapter = 0;
  bool _shownVpl = true, _shownDaily = false;
  int _lampVerse = -1;
  int _dir = 0; // which way the last chapter change went: -1 back, 1 on

  AppState get app => AppScope.read(context);

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    final a = AppScope.of(context);
    a.shema?.removeListener(_onShema);
    a.shema?.addListener(_onShema);
  }

  void _layout(AppState a) {
    final p = a.pack!;
    final vpl = a.settings.on(Feature.versePerLine);
    final daily = a.dailyShown && a.daily != null;
    if (_shownBook == a.book && _shownChapter == a.chapter && _shownVpl == vpl && _shownDaily == daily) return;
    final newChapter = _shownBook != a.book || _shownChapter != a.chapter;
    if (newChapter && _shownBook >= 0) {
      _dir = (a.book * 1000 + a.chapter) > (_shownBook * 1000 + _shownChapter) ? 1 : -1;
    }
    _shownBook = a.book;
    _shownChapter = a.chapter;
    _shownVpl = vpl;
    _shownDaily = daily;
    _verses = p.chapter(a.book, a.chapter);
    _items = [];
    if (daily) _items.add(_Item('daily'));
    List<int>? para;
    for (var i = 0; i < _verses.length; i++) {
      final v = _verses[i];
      if (v.flags & vfHeading != 0) {
        for (final h in p.headingsFor(v.verse).where((h) => h.kind != 'colophon')) {
          para = null;
          _items.add(_Item('heading', text: h.text));
        }
      }
      if (vpl || para == null || v.flags & vfParagraph != 0) {
        para = [i];
        _items.add(_Item('para', verses: para));
      } else {
        para.add(i);
      }
      if (v.flags & vfColophon != 0) {
        for (final h in p.headingsFor(v.verse).where((h) => h.kind == 'colophon')) {
          para = null;
          _items.add(_Item('heading', text: h.text));
        }
      }
    }
    if (newChapter && _scroll.isAttached) _scroll.jumpTo(index: 0);
  }

  int _itemOfVerse(int verseIndex) {
    for (var i = 0; i < _items.length; i++) {
      if (_items[i].kind == 'para' && _items[i].verses.contains(verseIndex)) return i;
    }
    return 0;
  }

  void _onShema() {
    final a = app;
    final s = a.shema;
    if (s == null || !mounted) return;
    final here = s.book == a.book && s.chapter == a.chapter;
    if (here && s.verse >= 0 && s.verse != _lampVerse) {
      _lampVerse = s.verse;
      if (a.settings.on(Feature.lamplight)) _follow(s.verse);
    }
    setState(() {});
  }

  /// Keep the verse being read on screen.
  void _follow(int verseIndex) {
    if (!_scroll.isAttached) return;
    final item = _itemOfVerse(verseIndex);
    final visible = _positions.itemPositions.value.where((p) => p.index == item);
    final fine = visible.isNotEmpty && visible.first.itemLeadingEdge >= 0 && visible.first.itemTrailingEdge <= 0.92;
    final para = _items[item];
    // A long paragraph: follow it once its verse is below the screen.
    if (fine || (visible.isNotEmpty && para.verses.first != verseIndex && visible.first.itemLeadingEdge < 0.5)) return;
    _scroll.scrollTo(
        index: item, alignment: 0.15, duration: const Duration(milliseconds: 450), curve: Curves.easeInOut);
  }

  void _jumpIfAsked(AppState a) {
    final v = a.goToVerse;
    if (v == null) return;
    a.goToVerse = null;
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (_scroll.isAttached) _scroll.jumpTo(index: _itemOfVerse(v - 1), alignment: 0.1);
    });
  }

  // ------------------------------------------------------------ actions

  void _openWord(int verseIndex, int word) {
    final a = app;
    if (!a.settings.on(Feature.wellspring)) return;
    final v = _verses[verseIndex];
    final words = v.words, tags = v.wordTags;
    if (word >= words.length) return;
    showWordSheet(context, a, v.verse, words[word], word < tags.length ? tags[word] : '');
  }

  void _openVerse(int verseIndex) {
    final v = _verses[verseIndex];
    showVerseSheet(context, app, app.book, app.chapter, v.number,
        onReadFromHere: () => app.readAloud(startVerse: verseIndex));
  }

  /// The word menu (a click on a computer): Wellspring for the word, then the verse.
  Future<void> _wordMenu(int verseIndex, int word, Offset global) async {
    final a = app;
    final c = RwColors.of(a.settings.night);
    final v = _verses[verseIndex];
    final key = VerseKey(a.book, a.chapter, v.number);
    final user = a.user!;
    final ref = a.pack!.ref(a.book, a.chapter, v.number);
    final english = word >= 0 && word < v.words.length ? bareEnglish(v.words[word]) : '';
    final greek = a.pack!.books[a.book].nt ? 'Greek' : 'Hebrew';
    final place = a.settings.on(Feature.waymarks) && word >= 0
        ? await Waymarks.load().then<Place?>((w) => w.at(v.verse, word)).catchError((_) => null)
        : null;
    if (!mounted) return;
    final overlay = Overlay.of(context).context.findRenderObject() as RenderBox;
    PopupMenuItem<String> item(String value, IconData icon, String text, {Color? color}) => PopupMenuItem(
          value: value,
          height: 40,
          child: Row(children: [
            Icon(icon, size: 20, color: color ?? c.verseNum),
            const SizedBox(width: 12),
            Flexible(child: Text(text, style: TextStyle(fontSize: 15, color: c.text))),
          ]),
        );
    final choice = await showMenu<String>(
      context: context,
      color: c.bg,
      constraints: const BoxConstraints(minWidth: 280, maxWidth: 360),
      position: RelativeRect.fromRect(global & const Size(1, 1), Offset.zero & overlay.size),
      items: [
        PopupMenuItem(
          enabled: false,
          height: 34,
          child: Text(english.isEmpty ? ref : '\u201C$english\u201D  \u00B7  $ref',
              style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: c.heading)),
        ),
        if (english.isNotEmpty && a.settings.on(Feature.wellspring))
          item('well', Icons.water_drop, 'Wellspring: the $greek behind \u201C$english\u201D'),
        if (place != null) item('map', Icons.place, 'Waymarks: ${place.name} on the map', color: c.red),
        if (a.settings.on(Feature.branches))
          item('branch', Icons.account_tree, 'Branches: the same story or meaning elsewhere'),
        const PopupMenuDivider(),
        if (a.settings.on(Feature.bookmarks))
          item('mark', user.isBookmarked(key) ? Icons.bookmark_remove : Icons.bookmark_add,
              user.isBookmarked(key) ? 'Remove bookmark' : 'Bookmark this verse',
              color: c.red),
        if (a.settings.on(Feature.notes))
          item('note', Icons.sticky_note_2, user.noteFor(key) == null ? 'Write a note' : 'Edit the note',
              color: c.noteRibbon),
        if (a.settings.on(Feature.highlights))
          PopupMenuItem(
            enabled: false,
            height: 48,
            child: Row(children: [
              for (var i = 0; i < highlightColors.length; i++)
                Padding(
                  padding: const EdgeInsets.only(right: 8),
                  child: Tooltip(
                    message: i == 0 ? 'No highlight' : 'Highlight ${highlightColors[i].name.toLowerCase()}',
                    child: InkWell(
                      customBorder: const CircleBorder(),
                      onTap: () {
                        user.setHighlight(key, i);
                        Navigator.pop(context);
                      },
                      child: Container(
                        width: 28,
                        height: 28,
                        decoration: BoxDecoration(
                          shape: BoxShape.circle,
                          color: c.highlight(i) ?? c.button,
                          border: Border.all(
                              color: user.highlightOf(key) == i ? c.verseNum : c.line,
                              width: user.highlightOf(key) == i ? 2.5 : 1),
                        ),
                        child: i == 0 ? Icon(Icons.block, size: 14, color: c.heading) : null,
                      ),
                    ),
                  ),
                ),
            ]),
          ),
        if (a.settings.on(Feature.shema)) item('read', Icons.record_voice_over, 'Read aloud from this verse'),
        item('copy', Icons.copy, 'Copy the verse'),
      ],
    );
    if (!mounted) return;
    switch (choice) {
      case 'well':
        _openWord(verseIndex, word);
      case 'map':
        openMap(context, place: place!.id);
      case 'branch':
        openBranches(context, a, v.verse);
      case 'mark':
        final now = user.toggleBookmark(key);
        ScaffoldMessenger.of(context)
            .showSnackBar(SnackBar(content: Text('${now ? 'Bookmark added' : 'Bookmark removed'}: $ref')));
      case 'note':
        editNote(context, a, key);
      case 'read':
        a.readAloud(startVerse: verseIndex);
      case 'copy':
        Clipboard.setData(ClipboardData(text: '${v.text}\n$ref (KJV)'));
        ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('Copied $ref')));
    }
  }

  void _push(Widget page) => Navigator.of(context).push(MaterialPageRoute(builder: (_) => page));

  Future<void> _toggleShema() async {
    final a = app;
    final s = a.shema!;
    if (s.active && s.book == a.book && s.chapter == a.chapter) {
      s.playing ? s.pause() : s.resume();
    } else {
      await a.readAloud();
      if (s.error != null && mounted) {
        ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(s.error!)));
      }
    }
  }

  // ------------------------------------------------------------ drawing

  TextStyle _base(AppState a, RwColors c) =>
      TextStyle(fontFamily: bodyFont, fontSize: a.settings.textSize, height: 1.55, color: c.text);

  Widget _paragraph(AppState a, RwColors c, _Item item) {
    final user = a.user!;
    final s = a.shema;
    final lamp =
        a.settings.on(Feature.lamplight) && s != null && s.active && s.book == a.book && s.chapter == a.chapter;
    final (lampFill, lampText) = c.lamp(a.settings.lampColor);
    final base = _base(a, c);
    final vpl = a.settings.on(Feature.versePerLine);
    final segs = <_Seg>[];
    final marks = <Widget>[];
    for (final vi in item.verses) {
      final v = _verses[vi];
      final key = VerseKey(a.book, a.chapter, v.number);
      final hl = a.settings.on(Feature.highlights) ? c.highlight(user.highlightOf(key)) : null;
      final flash = a.flashFirst > 0 && v.number >= a.flashFirst && v.number <= a.flashLast;
      final marked = a.settings.on(Feature.bookmarks) && user.isBookmarked(key);
      final noted = a.settings.on(Feature.notes) && user.noteFor(key) != null;
      if (vpl) {
        if (marked) marks.add(Icon(Icons.bookmark, size: 18, color: c.red));
        if (noted) marks.add(Icon(Icons.sticky_note_2, size: 18, color: c.noteRibbon));
      } else {
        if (segs.isNotEmpty) segs.add(_Seg(' ', -1, -1, base));
        final num = TextStyle(
            fontSize: base.fontSize! * 0.62,
            color: marked
                ? c.red
                : noted
                    ? c.noteRibbon
                    : c.verseNum,
            fontWeight: FontWeight.bold,
            fontFeatures: const [FontFeature.superscripts()]);
        segs.add(_Seg('${v.number}${marked || noted ? '•' : ''} ', vi, -1, base.merge(num)));
      }
      final words = v.words, tags = v.wordTags;
      for (var w = 0; w < words.length; w++) {
        final f = w < tags.length ? tags[w].split(';')[0] : '';
        final red = a.settings.on(Feature.redLetters) && f.contains('r');
        final italic = f.contains('i');
        var color = red
            ? c.red
            : italic
                ? c.italic
                : c.text;
        if (hl != null && c.night) {
          color = red
              ? RwColors.hlNightRed
              : italic
                  ? RwColors.hlNightItalic
                  : RwColors.hlNightText;
        }
        Color? bg = hl ?? (flash ? c.line : null);
        if (lamp && s.verse == vi && s.word == w) {
          bg = lampFill;
          color = lampText;
        }
        final st = base.copyWith(
          color: color,
          fontStyle: italic ? FontStyle.italic : FontStyle.normal,
          background: _fill(bg),
        );
        if (w > 0) segs.add(_Seg(' ', vi, -1, base.copyWith(background: _fill(hl ?? (flash ? c.line : null)))));
        segs.add(_Seg(words[w], vi, w, st));
      }
    }
    final para = _TappableText(
      segs: segs,
      hover: c.night ? const Color(0xFF3A3328) : const Color(0xFFEDE3CC),
      onTapWord: _openWord,
      onVerse: _openVerse,
      onMenu: _wordMenu,
    );
    if (!vpl) return Padding(padding: const EdgeInsets.only(bottom: 14), child: para);
    final v = _verses[item.verses.first];
    return Padding(
      padding: const EdgeInsets.only(bottom: 10),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          SizedBox(
            width: 46,
            child: GestureDetector(
              onTap: () => _openVerse(item.verses.first),
              child: Padding(
                padding: EdgeInsets.only(top: a.settings.textSize * 0.25),
                child: Column(children: [
                  Text('${v.number}',
                      style: TextStyle(
                          color: c.verseNum, fontWeight: FontWeight.bold, fontSize: a.settings.textSize * 0.7)),
                  ...marks,
                ]),
              ),
            ),
          ),
          Expanded(child: para),
        ],
      ),
    );
  }

  Widget _dailyCard(AppState a, RwColors c) {
    final p = a.pack!, d = a.daily!;
    final text = [for (var v = d.first; v <= d.last; v++) p.kjv.line(p.globalVerse(d.book, d.chapter, v))].join(' ');
    final bg = rgb((c.night ? dailyNightCards : dailyDayCards)[a.dailyCard % dailyDayCards.length]);
    final wide = MediaQuery.sizeOf(context).width >= 700;
    final card = Container(
      key: ValueKey('${d.book}:${d.chapter}:${d.first}:${a.dailyCard}'),
      margin: const EdgeInsets.only(bottom: 28),
      decoration: BoxDecoration(
        borderRadius: BorderRadius.circular(20),
        gradient: LinearGradient(
          begin: Alignment.topLeft,
          end: Alignment.bottomRight,
          colors: [Color.lerp(bg, Colors.white, c.night ? 0.06 : 0.35)!, bg],
        ),
        border: Border.all(color: Color.lerp(bg, c.heading, 0.18)!),
        boxShadow: [
          BoxShadow(
              color: Colors.black.withValues(alpha: c.night ? 0.35 : 0.08), blurRadius: 18, offset: const Offset(0, 6)),
        ],
      ),
      child: Padding(
        padding: const EdgeInsets.fromLTRB(22, 16, 12, 16),
        child: Row(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            if (wide)
              Padding(
                padding: const EdgeInsets.only(top: 8, right: 20),
                child: Image.asset('assets/art/promise_box.png', width: 120, filterQuality: FilterQuality.high),
              ),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Row(children: [
                    Text('DAILY BREAD',
                        style:
                            TextStyle(color: c.heading, fontSize: 13, fontWeight: FontWeight.bold, letterSpacing: 2)),
                    const Spacer(),
                    IconButton(tooltip: 'Another verse', icon: const Icon(Icons.refresh), onPressed: a.drawDailyAgain),
                    IconButton(tooltip: 'Close', icon: const Icon(Icons.close), onPressed: a.closeDaily),
                  ]),
                  Text('\u201C$text\u201D',
                      style: _base(a, c).copyWith(fontSize: a.settings.textSize * 1.08, height: 1.55)),
                  const SizedBox(height: 10),
                  Row(children: [
                    Text(p.ref(d.book, d.chapter, d.first, d.last),
                        style: TextStyle(
                            color: c.verseNum, fontWeight: FontWeight.bold, fontSize: a.settings.textSize * 0.85)),
                    const Spacer(),
                    FilledButton.tonalIcon(
                      icon: const Icon(Icons.menu_book, size: 18),
                      onPressed: () => a.openChapter(d.book, d.chapter, verse: d.first, lastVerse: d.last),
                      label: const Text('Read the chapter'),
                    ),
                  ]),
                ],
              ),
            ),
          ],
        ),
      ),
    );
    // Another verse cross-fades in.
    return AnimatedSwitcher(
      duration: const Duration(milliseconds: 450),
      transitionBuilder: (child, anim) => FadeTransition(
        opacity: anim,
        child: SlideTransition(
            position: Tween(begin: const Offset(0, 0.04), end: Offset.zero).animate(anim), child: child),
      ),
      layoutBuilder: (cur, prev) => Stack(alignment: Alignment.topCenter, children: [...prev, if (cur != null) cur]),
      child: card,
    );
  }

  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final p = a.pack!;
    final c = RwColors.of(a.settings.night);
    _layout(a);
    _jumpIfAsked(a);
    final s = a.shema;
    final reading = s != null && s.active && s.book == a.book && s.chapter == a.chapter;
    final shemaOn = a.settings.on(Feature.shema);
    final book = p.books[a.book];

    return CallbackShortcuts(
      bindings: {
        const SingleActivator(LogicalKeyboardKey.arrowRight, alt: true): () => a.step(1),
        const SingleActivator(LogicalKeyboardKey.arrowLeft, alt: true): () => a.step(-1),
        const SingleActivator(LogicalKeyboardKey.bracketRight, meta: true): () => a.step(1),
        const SingleActivator(LogicalKeyboardKey.bracketLeft, meta: true): () => a.step(-1),
        const SingleActivator(LogicalKeyboardKey.keyF, meta: true): () {
          if (a.settings.on(Feature.seek)) _push(const SeekScreen());
        },
        const SingleActivator(LogicalKeyboardKey.keyB, meta: true): () => _push(const BooksScreen()),
        const SingleActivator(LogicalKeyboardKey.equal, meta: true): () => a.settings.textSize += 2,
        const SingleActivator(LogicalKeyboardKey.minus, meta: true): () => a.settings.textSize -= 2,
        const SingleActivator(LogicalKeyboardKey.comma, meta: true): () => _push(const SettingsScreen()),
        const SingleActivator(LogicalKeyboardKey.keyR, meta: true): () {
          if (shemaOn) _toggleShema();
        },
      },
      child: Focus(
        autofocus: true,
        child: Scaffold(
          appBar: AppBar(
            toolbarHeight: 62,
            leading: IconButton(
              tooltip: 'Previous chapter',
              icon: const Icon(Icons.chevron_left),
              onPressed: a.atStart ? null : () => a.step(-1),
            ),
            title: TextButton(
              onPressed: () => _push(const BooksScreen()),
              child: Text(
                book.chapters == 1 ? book.name : '${book.name} ${a.chapter}',
                style: TextStyle(fontFamily: bodyFont, fontSize: 24, fontWeight: FontWeight.bold, color: c.barText),
              ),
            ),
            actions: [
              if (shemaOn) ...[
                IconButton(
                  tooltip: reading && s.playing ? 'Pause' : 'Read aloud',
                  icon: Icon(reading && s.playing ? Icons.pause_circle : Icons.play_circle, size: 30),
                  onPressed: _toggleShema,
                ),
                if (reading)
                  IconButton(tooltip: 'Stop', icon: const Icon(Icons.stop_circle_outlined), onPressed: s.stop),
              ],
              const SizedBox(width: 6),
              if (a.settings.on(Feature.seek))
                _BarButton(icon: Icons.search, label: 'Seek', color: c.barText, onTap: () => _push(const SeekScreen())),
              if (a.settings.on(Feature.study))
                _BarButton(
                    icon: Icons.school, label: 'Study', color: c.barText, onTap: () => _push(const StudyScreen())),
              if (a.settings.on(Feature.waymarks))
                _BarButton(icon: Icons.map_outlined, label: 'Maps', color: c.barText, onTap: () => openMap(context)),
              if (a.settings.on(Feature.notes))
                _BarButton(
                    icon: Icons.sticky_note_2,
                    label: 'Notes',
                    color: c.barText,
                    onTap: () => _push(const NotesScreen())),
              _BarButton(
                  icon: Icons.help_outline, label: 'Help', color: c.barText, onTap: () => _push(const HelpScreen())),
              _BarButton(
                icon: a.settings.night ? Icons.light_mode : Icons.dark_mode,
                label: a.settings.night ? 'Day' : 'Night',
                color: c.barText,
                onTap: () => a.settings.night = !a.settings.night,
              ),
              PopupMenuButton<String>(
                tooltip: 'More',
                onSelected: (v) {
                  switch (v) {
                    case 'books':
                      _push(const BooksScreen());
                    case 'bookmarks':
                      _push(const BookmarksScreen());
                    case 'notes':
                      _push(const NotesScreen());
                    case 'study':
                      _push(const StudyScreen());
                    case 'daily':
                      a.drawDailyAgain();
                    case 'night':
                      a.settings.night = !a.settings.night;
                    case 'settings':
                      _push(const SettingsScreen());
                  }
                },
                itemBuilder: (_) => [
                  const PopupMenuItem(value: 'books', child: Text('Books')),
                  if (a.settings.on(Feature.bookmarks))
                    const PopupMenuItem(value: 'bookmarks', child: Text('Bookmarks')),
                  if (a.settings.on(Feature.dailyBread))
                    const PopupMenuItem(value: 'daily', child: Text('Daily Bread')),
                  const PopupMenuItem(value: 'settings', child: Text('Settings')),
                ],
              ),
              IconButton(
                tooltip: 'Next chapter',
                icon: const Icon(Icons.chevron_right),
                onPressed: a.atEnd ? null : () => a.step(1),
              ),
            ],
          ),
          body: TweenAnimationBuilder<double>(
            // A new chapter slides gently in from the side it comes from.
            key: ValueKey('${a.book}:${a.chapter}'),
            tween: Tween(begin: _dir == 0 ? 1.0 : 0.0, end: 1.0),
            duration: const Duration(milliseconds: 380),
            curve: Curves.easeOutCubic,
            builder: (context, t, child) => Opacity(
              opacity: t,
              child: Transform.translate(offset: Offset(_dir * 48 * (1 - t), 0), child: child),
            ),
            child: Center(
              child: ConstrainedBox(
                constraints: const BoxConstraints(maxWidth: 900),
                child: ScrollablePositionedList.builder(
                  key: ValueKey('${a.book}:${a.chapter}:${_items.length}'),
                  itemScrollController: _scroll,
                  itemPositionsListener: _positions,
                  padding: const EdgeInsets.fromLTRB(28, 24, 28, 80),
                  itemCount: _items.length + 1,
                  itemBuilder: (context, i) {
                    if (i == _items.length) {
                      return _ChapterEnd(colors: c, onNext: a.atEnd ? null : () => a.step(1));
                    }
                    final it = _items[i];
                    if (it.kind == 'daily') return _dailyCard(a, c);
                    if (it.kind == 'heading') {
                      return Padding(
                        padding: const EdgeInsets.only(bottom: 14),
                        child: Text(it.text,
                            style: _base(a, c).copyWith(
                                color: c.heading, fontStyle: FontStyle.italic, fontSize: a.settings.textSize * 0.9)),
                      );
                    }
                    return _paragraph(a, c, it);
                  },
                ),
              ),
            ),
          ),
        ),
      ),
    );
  }
}

class _ChapterEnd extends StatelessWidget {
  final RwColors colors;
  final VoidCallback? onNext;
  const _ChapterEnd({required this.colors, this.onNext});
  @override
  Widget build(BuildContext context) => Padding(
        padding: const EdgeInsets.only(top: 24),
        child: Center(
          child: onNext == null
              ? Text('The end of the Bible.', style: TextStyle(color: colors.heading))
              : OutlinedButton.icon(
                  onPressed: onNext, icon: const Icon(Icons.arrow_forward), label: const Text('Next chapter')),
        ),
      );
}

/// A paragraph of words.
/// On a computer: a word lights up under the mouse, and a click (or a
/// right-click) opens the word menu: Wellspring first, then the verse's own
/// choices. On a touch screen: a tap opens Wellspring, a long press the verse.
class _TappableText extends StatefulWidget {
  final List<_Seg> segs;
  final Color hover;
  final void Function(int verse, int word) onTapWord;
  final void Function(int verse) onVerse;
  final Future<void> Function(int verse, int word, Offset global) onMenu;
  const _TappableText(
      {required this.segs, required this.hover, required this.onTapWord, required this.onVerse, required this.onMenu});
  @override
  State<_TappableText> createState() => _TappableTextState();
}

bool get _desktop =>
    defaultTargetPlatform == TargetPlatform.macOS ||
    defaultTargetPlatform == TargetPlatform.windows ||
    defaultTargetPlatform == TargetPlatform.linux;

class _TappableTextState extends State<_TappableText> {
  final _key = GlobalKey();
  int _hover = -1; // segment under the mouse
  int _active = -1; // segment whose menu is open

  int _segAt(Offset local) {
    final box = _key.currentContext?.findRenderObject();
    if (box is! RenderParagraph) return -1;
    final pos = box.getPositionForOffset(local).offset;
    var at = 0;
    for (var i = 0; i < widget.segs.length; i++) {
      final s = widget.segs[i];
      if (pos >= at && pos < at + s.text.length) return i;
      at += s.text.length;
    }
    return -1;
  }

  Future<void> _menu(int i, Offset global) async {
    final s = widget.segs[i];
    setState(() => _active = i);
    await widget.onMenu(s.verse, s.word, global);
    if (mounted) setState(() => _active = -1);
  }

  /// The spans to draw: neighbouring runs that look the same are joined, so a
  /// highlighted verse is painted as one block (no seams between the words).
  List<TextSpan> _merged(int lit) {
    final out = <TextSpan>[];
    final buf = StringBuffer();
    TextStyle? style;
    for (var i = 0; i < widget.segs.length; i++) {
      final s = widget.segs[i];
      final st = i == lit && s.word >= 0
          ? s.style.copyWith(
              background: _fill(widget.hover), decoration: TextDecoration.underline, decorationColor: s.style.color)
          : s.style;
      if (style != null && st != style) {
        out.add(TextSpan(text: buf.toString(), style: style));
        buf.clear();
      }
      style = st;
      buf.write(s.text);
    }
    if (style != null) out.add(TextSpan(text: buf.toString(), style: style));
    return out;
  }

  @override
  Widget build(BuildContext context) {
    final lit = _active >= 0 ? _active : _hover;
    return MouseRegion(
      cursor: _hover >= 0 ? SystemMouseCursors.click : MouseCursor.defer,
      onHover: (e) {
        var i = _segAt(e.localPosition);
        if (i >= 0 && widget.segs[i].verse < 0) i = -1;
        if (i != _hover) setState(() => _hover = i);
      },
      onExit: (_) => setState(() => _hover = -1),
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTapUp: (d) {
          final i = _segAt(d.localPosition);
          if (i < 0) return;
          final s = widget.segs[i];
          if (s.verse < 0) return;
          if (_desktop) {
            _menu(i, d.globalPosition);
          } else if (s.word >= 0) {
            widget.onTapWord(s.verse, s.word);
          } else {
            widget.onVerse(s.verse); // the verse number
          }
        },
        onLongPressStart: (d) {
          final i = _segAt(d.localPosition);
          if (i >= 0 && widget.segs[i].verse >= 0) widget.onVerse(widget.segs[i].verse);
        },
        onSecondaryTapUp: (d) {
          final i = _segAt(d.localPosition);
          if (i >= 0 && widget.segs[i].verse >= 0) _menu(i, d.globalPosition);
        },
        child: RichText(
          key: _key,
          textScaler: MediaQuery.textScalerOf(context),
          text: TextSpan(children: _merged(lit)),
        ),
      ),
    );
  }
}

/// A button in the top bar: an icon with its name under it (the name is left
/// out when the window is narrow).
class _BarButton extends StatelessWidget {
  final IconData icon;
  final String label;
  final Color color;
  final VoidCallback onTap;
  const _BarButton({required this.icon, required this.label, required this.color, required this.onTap});

  @override
  Widget build(BuildContext context) {
    final wide = MediaQuery.sizeOf(context).width >= 760;
    return Tooltip(
      message: label,
      child: InkWell(
        borderRadius: BorderRadius.circular(10),
        onTap: onTap,
        child: Padding(
          padding: EdgeInsets.symmetric(horizontal: wide ? 10 : 8, vertical: 6),
          child: Column(
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              Icon(icon, color: color, size: 24),
              if (wide) Text(label, style: TextStyle(fontSize: 12, color: color, fontWeight: FontWeight.w600)),
            ],
          ),
        ),
      ),
    );
  }
}

final _fills = <int, Paint>{};

/// A background colour for text, drawn without soft edges (soft edges leave
/// hairlines between words). One Paint per colour, so equal styles compare equal.
Paint? _fill(Color? c) => c == null
    ? null
    : _fills.putIfAbsent(
        c.toARGB32(),
        () => Paint()
          ..color = c
          ..isAntiAlias = false);
