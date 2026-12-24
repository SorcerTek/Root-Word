// Waymarks: the words that name places, and the map screen.
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:root_word/app_state.dart';
import 'package:root_word/main.dart';
import 'package:root_word/pack.dart';
import 'package:root_word/screens/map_screen.dart';
import 'package:root_word/settings.dart';
import 'package:root_word/theme.dart';
import 'package:root_word/waymarks.dart';
import 'package:shared_preferences/shared_preferences.dart';

void main() {
  final root = Platform.environment['ROOTWORD'] ?? '';

  testWidgets('Waymarks', (tester) async {
    tester.view.physicalSize = const Size(1400, 1000);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);
    SharedPreferences.setMockInitialValues({});
    late Waymarks w;
    late AppState app;
    await tester.runAsync(() async {
      final font = FontLoader('Gentium');
      for (final f in ['Regular', 'Italic', 'Bold']) {
        font.addFont(rootBundle.load('assets/fonts/GentiumPlus-$f.ttf'));
      }
      await font.load();
      final icons = File('${Platform.environment['HOME']}/development/flutter/bin/cache/artifacts/material_fonts/MaterialIcons-Regular.otf');
      if (icons.existsSync()) {
        await (FontLoader('MaterialIcons')..addFont(Future.value(ByteData.sublistView(icons.readAsBytesSync())))).load();
      }
      w = await Waymarks.load();
      final settings = Settings();
      await settings.load();
      app = AppState(settings);
      app.pack = await Pack.open(root);
    });
    final p = app.pack!;
    Place? at(int b, int c, int v, String word) {
      final g = p.globalVerse(b, c, v), words = p.kjv.line(g).split(' ');
      return w.at(g, words.indexWhere((x) => x.startsWith(word)));
    }

    expect(at(40, 2, 1, 'Capernaum')!.spots.first.modern, 'Tell Hum');
    expect(at(40, 2, 1, 'days'), isNull);
    expect(at(43, 13, 14, 'Antioch')!.spots.first.lat, closeTo(38.3, 0.1)); // in Pisidia
    expect(at(43, 11, 26, 'Antioch')!.spots.first.lat, closeTo(36.2, 0.1)); // in Syria

    Future<void> show(String name, Place? place, bool night) async {
      app.settings.night = night;
      await tester.pumpWidget(AppScope(
          key: ValueKey(name),
          app: app,
          child: MaterialApp(
              debugShowCheckedModeBanner: false,
              theme: buildTheme(RwColors.of(night)),
              home: MapScreen(key: ValueKey(name), place: place?.id))));
      for (var i = 0; i < 25; i++) {
        await tester.runAsync(() => Future<void>.delayed(const Duration(milliseconds: 30)));
        await tester.pump();
      }
      await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/$name.png'));
    }

    await show('map_capernaum', at(40, 2, 1, 'Capernaum'), false);
    expect(find.text('Known today as Tell Hum.\n16 verses'), findsOneWidget);
    await show('map_holy_land', null, false);
    await show('map_night', at(39, 2, 1, 'Bethlehem'), true);
    // The old maps: the list, then one of them.
    await tester.tap(find.text('Old maps'));
    for (var i = 0; i < 40; i++) {
      await tester.runAsync(() => Future<void>.delayed(const Duration(milliseconds: 30)));
      await tester.pump(const Duration(milliseconds: 40));
    }
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/map_atlas.png'));
    await tester.tap(find.text('In the time of Saul'));
    for (var i = 0; i < 40; i++) {
      await tester.runAsync(() => Future<void>.delayed(const Duration(milliseconds: 30)));
      await tester.pump(const Duration(milliseconds: 40));
    }
    await expectLater(find.byType(MaterialApp), matchesGoldenFile('goldens/map_plate.png'));

    await show('map_ephesus', at(43, 18, 19, 'Ephesus'), false);

    // Finding a place by name, without its hyphen.
    await tester.tap(find.text('Find a place'));
    await tester.pumpAndSettle();
    await tester.enterText(find.byType(TextField), 'bethlehem');
    await tester.pumpAndSettle();
    await tester.tap(find.byType(ListTile).first);
    await tester.pumpAndSettle();
    expect(find.text('Known today as Bethlehem.\n48 verses'), findsOneWidget);
  }, skip: root.isEmpty);
}
