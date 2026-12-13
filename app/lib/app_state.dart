// Root Word - what the whole app shares: settings, the open data pack, the
// reader's place, Shema, and the user's bookmarks, notes and highlights.
import 'dart:math';

import 'package:flutter/foundation.dart';

import 'install.dart';
import 'pack.dart';
import 'seek.dart';
import 'settings.dart';
import 'shema.dart';
import 'study.dart';
import 'userdata.dart';

class AppState extends ChangeNotifier {
  final Settings settings;
  Pack? pack;
  UserData? user;
  Shema? shema;
  Seek? _seek;
  String? packError;
  bool loading = false;

  int book = 42, chapter = 1;
  int? goToVerse; // the reader scrolls here once (1-based), then clears it
  int flashFirst = 0, flashLast = 0; // verses to mark after a jump (Seek, bookmarks)

  DailyVerse? daily;
  int dailyCard = 0;
  bool dailyShown = false;

  AppState(this.settings) {
    settings.addListener(_settingsChanged);
  }

  void _settingsChanged() {
    shema?.voice = settings.voice;
    if (!settings.on(Feature.dailyBread)) dailyShown = false;
    notifyListeners();
  }

  /// Open the app's own data folder (filling it from the copy inside the app
  /// the first time), or the folder the person chose in Settings instead.
  Future<void> openSaved() async {
    final custom = settings.packDir;
    if (custom != null && Pack.looksLikePack(custom)) {
      await openPack(custom);
      return;
    }
    loading = true;
    notifyListeners();
    try {
      final dir = await dataDir();
      await installBundled(dir);
      await openPack(dir, custom: false);
    } catch (e) {
      packError = 'Could not set up the Bible data: $e';
      loading = false;
      notifyListeners();
    }
  }

  /// Go back to the app's own data folder after using another one.
  Future<void> useOwnFolder() async {
    settings.packDir = null;
    await openSaved();
  }

  Future<String> ownFolder() => dataDir();

  Future<bool> openPack(String dir, {bool custom = true}) async {
    // Picking the folder that holds rootword is fine too.
    if (!Pack.looksLikePack(dir) && Pack.looksLikePack('$dir/rootword')) dir = '$dir/rootword';
    loading = true;
    packError = null;
    notifyListeners();
    try {
      final p = await Pack.open(dir);
      await shema?.stop();
      shema?.dispose();
      pack = p;
      user = UserData(p)..addListener(notifyListeners);
      shema = Shema(p.root)
        ..voice = settings.voice
        ..onChapterEnd = _chapterRead;
      _seek = null;
      if (custom) settings.packDir = dir;
      book = settings.book.clamp(0, p.books.length - 1);
      chapter = settings.chapter.clamp(1, p.books[book].chapters);
      _drawDaily();
      loading = false;
      notifyListeners();
      return true;
    } catch (e) {
      packError = e.toString();
      loading = false;
      notifyListeners();
      return false;
    }
  }

  void _drawDaily() {
    final p = pack;
    if (p == null || !settings.on(Feature.dailyBread)) return;
    final rnd = Random();
    final got = drawDaily(p, settings.on(Feature.dailyWhole), settings.lastDaily, rnd);
    if (got == null) return;
    daily = got.$1;
    settings.lastDaily = got.$2;
    dailyCard = rnd.nextInt(dailyDayCards.length);
    dailyShown = true;
  }

  void drawDailyAgain() {
    _drawDaily();
    notifyListeners();
  }

  void closeDaily() {
    dailyShown = false;
    notifyListeners();
  }

  void openChapter(int b, int c, {int verse = 0, int lastVerse = 0, bool keepReading = false}) {
    final p = pack;
    if (p == null) return;
    b = b.clamp(0, p.books.length - 1);
    c = c.clamp(1, p.books[b].chapters);
    if (!keepReading && (b != book || c != chapter) && (shema?.active ?? false)) shema!.stop();
    if (b != book || c != chapter) dailyShown = false;
    book = b;
    chapter = c;
    goToVerse = verse > 0 ? verse : null;
    flashFirst = verse;
    flashLast = lastVerse > verse ? lastVerse : verse;
    settings.setPlace(b, c);
    notifyListeners();
  }

  /// The next or previous chapter, across books.
  void step(int delta, {bool keepReading = false}) {
    final p = pack;
    if (p == null) return;
    final g = p.chapterIndex(book, chapter) + delta;
    if (g < 0 || g >= p.chapters.length - 1) return;
    var b = book;
    while (b > 0 && p.books[b].firstChapter > g) {
      b--;
    }
    while (b < p.books.length - 1 && p.books[b + 1].firstChapter <= g) {
      b++;
    }
    openChapter(b, g - p.books[b].firstChapter + 1, keepReading: keepReading);
  }

  bool get atStart => book == 0 && chapter == 1;
  bool get atEnd => pack != null && book == pack!.books.length - 1 && chapter == pack!.books[book].chapters;

  // ------------------------------------------------------------ Shema

  Future<void> readAloud({int startVerse = 0}) async {
    final s = shema;
    if (s == null) return;
    await s.play(book, chapter, startVerse: startVerse);
    s.sleepAfter(sleepMinutes[settings.sleep]);
  }

  void _chapterRead() {
    if (!settings.on(Feature.shemaNext) || atEnd) {
      shema?.stop();
      return;
    }
    final s = shema!;
    final wasBook = book, wasChapter = chapter;
    step(1, keepReading: true);
    if (book != wasBook || chapter != wasChapter) s.play(book, chapter);
  }

  // ------------------------------------------------------------ Seek

  Future<Seek> seek() async {
    if (_seek != null) return _seek!;
    String? meaningDir;
    try {
      meaningDir = await installMeaning();
    } catch (_) {} // Seek works without it
    return _seek ??= await Seek.load(pack!, meaningDir: meaningDir);
  }

  @override
  void dispose() {
    shema?.dispose();
    super.dispose();
  }
}
