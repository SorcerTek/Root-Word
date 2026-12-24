// Drives the app's screens with a real rootword folder (set ROOTWORD), without sound.
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:root_word/app_state.dart';
import 'package:root_word/main.dart';
import 'package:root_word/screens/branches_screen.dart';
import 'package:root_word/screens/map_screen.dart';
import 'package:root_word/waymarks.dart';
import 'package:root_word/study.dart';
import 'package:root_word/settings.dart';
import 'package:root_word/userdata.dart';
import 'package:flutter/foundation.dart';
import 'package:shared_preferences/shared_preferences.dart';

void main() {
  final root = Platform.environment['ROOTWORD'];
  final skip = root == null ? 'Set ROOTWORD to a rootword folder' : null;

  testWidgets('boot, read, Wellspring, verse menu, Seek, settings', (tester) async {
    tester.view.physicalSize = const Size(1400, 1000);
    tester.view.devicePixelRatio = 1;
    SharedPreferences.setMockInitialValues({'custom_pack': root!, 'f_boot': false, 'f_shema': false});
    await tester.runAsync(() async {
      for (final fam in {'Gentium': ['GentiumPlus-Regular', 'GentiumPlus-Italic', 'GentiumPlus-Bold'], 'NotoSerifHebrew': ['NotoSerifHebrew']}.entries) {
        final l = FontLoader(fam.key);
        for (final f in fam.value) {
          l.addFont(Future.value(ByteData.sublistView(File('assets/fonts/$f.ttf').readAsBytesSync())));
        }
        await l.load();
      }
      final icons = FontLoader('MaterialIcons');
      final home = Platform.environment['HOME'];
      final f = File('$home/development/flutter/bin/cache/artifacts/material_fonts/MaterialIcons-Regular.otf');
      if (f.existsSync()) {
        icons.addFont(Future.value(ByteData.sublistView(f.readAsBytesSync())));
        await icons.load();
      }
    });
    final settings = Settings();
    await settings.load();
    final app = AppState(settings);
    await tester.runAsync(() => app.openPack(root));
    expect(app.pack, isNotNull);
    await tester.pumpWidget(RootWordApp(app));
    await tester.runAsync(() => Future.delayed(const Duration(milliseconds: 200)));
    await tester.pumpAndSettle();
    await tester.tap(find.byType(GestureDetector).first); // skip the logo
    await tester.pumpAndSettle();

    // The reader opens at John 1.
    expect(find.text('John 1'), findsOneWidget);
    expect(find.text('DAILY BREAD'), findsWidgets);

    // A fixed Daily Bread card for the picture: Psalm 23:1, the first colour.
    app.daily = const DailyVerse(18, 23, 1, 1);
    app.dailyCard = 0;
    app.closeDaily();
    await tester.pumpAndSettle();
    app.dailyShown = true;
    app.settings.textSize += 1; // anything that redraws
    app.settings.textSize -= 1;
    await tester.pumpAndSettle();
    await tester.runAsync(() =>
        precacheImage(const AssetImage('assets/art/promise_box.png'), tester.element(find.byType(Scaffold).first)));
    await tester.pumpAndSettle();
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/daily_bread.png'));

    app.closeDaily(); // it draws a different verse each time
    await tester.pumpAndSettle();
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/reader_john1.png'));

    // Wellspring: tap "Word" in John 1:1.
    final verse1 = find.byWidgetPredicate((w) => w is RichText && w.text.toPlainText().startsWith('In the beginning'));
    // (Real file reads don't finish inside the test's fake clock, so read them first.)
    await tester.runAsync(() => app.pack!.extra('orig').then((_) => app.pack!.extra('lex_greek')));
    await tester.tapAt(tester.getTopLeft(verse1) + const Offset(230, 15));
    await tester.pumpAndSettle();
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/wellspring.png'));
    expect(find.textContaining('G3056'), findsWidgets);
    Navigator.of(tester.element(find.textContaining('G3056').first)).pop();
    await tester.pumpAndSettle();

    // On a Mac a click opens the word menu, Wellspring first.
    debugDefaultTargetPlatformOverride = TargetPlatform.macOS;
    await tester.tapAt(tester.getTopLeft(verse1) + const Offset(230, 15));
    await tester.pumpAndSettle();
    expect(find.textContaining('Wellspring: the Greek behind'), findsOneWidget);
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/word_menu.png'));
    await tester.tap(find.textContaining('Wellspring: the Greek behind'));
    await tester.pumpAndSettle();
    expect(find.textContaining('G3056'), findsWidgets);
    Navigator.of(tester.element(find.textContaining('G3056').first)).pop();
    await tester.pumpAndSettle();
    debugDefaultTargetPlatformOverride = null;

    // Long press a verse: the verse page.
    await tester.longPressAt(tester.getTopLeft(verse1) + const Offset(230, 15));
    await tester.pumpAndSettle();
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/verse_menu.png'));
    await tester.tap(find.text('Bookmark'));
    await tester.pumpAndSettle();
    expect(app.user!.isBookmarked(const VerseKey(42, 1, 1)), isTrue);
    app.user!.toggleBookmark(const VerseKey(42, 1, 1)); // leave the folder as it was

    // A highlighted verse is one solid block, with no lines between the words.
    app.user!.setHighlight(const VerseKey(42, 1, 3), 1);
    await tester.pumpAndSettle();
    final verse3 = find.byWidgetPredicate((w) => w is RichText && w.text.toPlainText().startsWith('All things'));
    await expectLater(verse3, matchesGoldenFile('goldens/highlight.png'));
    app.user!.setHighlight(const VerseKey(42, 1, 3), 0);
    await tester.pumpAndSettle();

    // Branches of John 1:1: related passages first, then links word by word.
    openBranches(tester.element(find.text('John 1')), app, app.pack!.globalVerse(42, 1, 1));
    await tester.pump();
    await tester.pump();
    for (var i = 0; i < 40 && find.byType(CircularProgressIndicator).evaluate().isNotEmpty; i++) {
      await tester.runAsync(() => Future.delayed(const Duration(milliseconds: 50)));
      await tester.pump();
    }
    await tester.pumpAndSettle();
    expect(find.text('Branches of John 1:1'), findsOneWidget);
    expect(find.text('The same story or meaning', findRichText: true), findsNothing); // it has its count beside it
    expect(find.textContaining('The same story or meaning', findRichText: true), findsWidgets);
    expect(find.text('Genesis 1:1'), findsWidgets);
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/branches.png'));
    await tester.tap(find.text('Genesis 1:1').first);
    await tester.pumpAndSettle();
    expect(find.text('Genesis 1'), findsOneWidget);
    app.openChapter(42, 1);
    await tester.pumpAndSettle();

    // Help: How to use Wellspring.
    await tester.tap(find.byTooltip('Help'));
    await tester.pumpAndSettle();
    expect(find.text('Wellspring: the Greek and Hebrew'), findsWidgets);
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/help.png'));
    await tester.pageBack();
    await tester.pumpAndSettle();

    // Next chapter.
    await tester.tap(find.byTooltip('Next chapter'));
    await tester.pumpAndSettle();
    expect(find.text('John 2'), findsOneWidget);

    // Waymarks: click "Cana" in John 2:1 and see it on the map; its neighbours name no place.
    await tester.runAsync(Waymarks.load);
    final cana = find.byWidgetPredicate((w) => w is RichText && w.text.toPlainText().startsWith('And the third day'));
    Offset word(String s) {
      final box = tester.renderObject<RenderParagraph>(cana);
      final at = box.text.toPlainText().indexOf(s);
      return box.localToGlobal(
          box.getBoxesForSelection(TextSelection(baseOffset: at, extentOffset: at + s.length)).first.toRect().center);
    }

    debugDefaultTargetPlatformOverride = TargetPlatform.macOS;
    await tester.tapAt(word('marriage'));
    await tester.pumpAndSettle();
    expect(find.textContaining('Wellspring: '), findsOneWidget);
    expect(find.textContaining('Waymarks: '), findsNothing);
    await tester.tapAt(const Offset(5, 500));
    await tester.pumpAndSettle();
    await tester.tapAt(word('Cana'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Waymarks: Cana on the map'));
    for (var i = 0; i < 10; i++) {
      await tester.runAsync(() => Future.delayed(const Duration(milliseconds: 30)));
      await tester.pump(const Duration(milliseconds: 100));
    }
    expect(find.byType(MapScreen), findsOneWidget);
    expect(find.text('John 2:11'), findsOneWidget);
    await tester.tap(find.text('John 2:11')); // back to the reader, at that verse
    await tester.pumpAndSettle();
    expect(find.byType(MapScreen), findsNothing);
    debugDefaultTargetPlatformOverride = null;

    // The verse page offers each place the verse names.
    app.openChapter(42, 2, verse: 1); // back to the top of the chapter
    await tester.pumpAndSettle();
    await tester.longPressAt(word('marriage'));
    await tester.pumpAndSettle();
    expect(find.text('Cana'), findsOneWidget);
    expect(find.text('Galilee'), findsOneWidget);
    Navigator.of(tester.element(find.text('Galilee'))).pop();
    await tester.pumpAndSettle();

    // Settings lists every feature switch.
    app.settings.set(Feature.dailyBread, false);
    await tester.pumpAndSettle();
    await tester.tap(find.byTooltip('More'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Settings').last);
    await tester.pumpAndSettle();
    expect(find.text('Wellspring'), findsOneWidget);
    await tester.pageBack();
    await tester.pumpAndSettle();

    // Seek: a reference goes straight there.
    await tester.tap(find.byTooltip('Seek'));
    await tester.pumpAndSettle();
    await tester.enterText(find.byType(TextField), 'John 3:16');
    await tester.testTextInput.receiveAction(TextInputAction.search);
    await tester.pumpAndSettle();
    expect(find.text('John 3'), findsOneWidget);
    expect(app.flashFirst, 16);
  }, skip: skip != null);
}
