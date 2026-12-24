// Checks the data layer against a real rootword folder. Set ROOTWORD to the
// folder (e.g. an unzipped rootword-sdcard zip); the tests are skipped without it.
import 'dart:io';
import 'dart:math';

import 'package:flutter_test/flutter_test.dart';
import 'package:root_word/branches.dart';
import 'package:root_word/pack.dart';
import 'package:root_word/seek.dart';
import 'package:root_word/study.dart';
import 'package:root_word/verseref.dart';
import 'package:root_word/wellspring.dart';

void main() {
  final root = Platform.environment['ROOTWORD'];
  final skip = root == null ? 'Set ROOTWORD to a rootword folder' : null;

  late Pack pack;
  setUpAll(() async {
    if (root != null) pack = await Pack.open(root);
  });

  test('John 3:16', () {
    expect(pack.books.length, 66);
    expect(pack.verseCount, 31102);
    final v = pack.chapter(42, 3)[15];
    expect(v.text, startsWith('For God so loved the world'));
    expect(v.words.length, v.wordTags.length);
    expect(pack.locate(v.verse), (42, 3, 16));
    expect(pack.ref(18, 23, 1), 'Psalm 23:1');
    expect(pack.fileRef(18, 23, 1), 'Psalms 23:1');
    expect(pack.parseRefLine('Psalms 23:1'), (18, 23, 1));
  }, skip: skip);

  test('Branches', () async {
    TestWidgetsFlutterBinding.ensureInitialized();
    final data = await BranchData.bundled();
    final g = data.of(pack, pack.globalVerse(42, 3, 16));
    expect(g.map((x) => x.words), containsAllInOrder(['God', 'gave']));
    expect(g.firstWhere((x) => x.words == 'God').refs.map((r) => pack.locate(r.first)), contains((44, 5, 8))); // Romans 5:8
    // The whole verse comes first: the man let down through the roof, told by Luke.
    final roof = data.of(pack, pack.globalVerse(40, 2, 4));
    expect(roof.first.words, '');
    final luke = pack.globalVerse(41, 5, 19);
    expect(roof.first.refs.first.first <= luke && luke <= roof.first.refs.first.last, isTrue);
    final alms = data.of(pack, pack.globalVerse(39, 6, 1));
    expect(alms.firstWhere((x) => x.words == 'alms').note, 'or, righteousness.');
  }, skip: skip);

  test('references', () {
    final r = parseRef('1 cor 13:4-7', pack.books)!;
    expect([r.book, r.chapter, r.verse, r.lastVerse], [45, 13, 4, 7]);
    final j = parseRef('Jude 3', pack.books)!;
    expect([j.book, j.chapter, j.verse], [64, 1, 3]);
    expect(parseRef('ps 23', pack.books)!.book, 18);
    expect(parseRef('nonsense words', pack.books), isNull);
  }, skip: skip);

  test('Wellspring', () async {
    final v = pack.chapter(42, 3)[15];
    final doc = await buildWordStudy(pack, v.verse, v.words[3], v.wordTags[3]);
    final text = doc.map((p) => p.text).join('\n');
    expect(text, contains('“loved”'));
    expect(text, contains("Strong's G25"));
    expect(greekGrammar('V-AAI-3S'), 'verb, aorist active indicative, 3rd person singular');
    expect(hebrewGrammar('HVqp3ms'), 'verb, Qal perfect, 3rd person masculine singular');
  }, skip: skip);

  test('Seek', () async {
    final seek = await Seek.load(pack);
    final sw = Stopwatch()..start();
    final res = seek.search('the lord is my shepherd');
    // ignore: avoid_print
    print('Seek took ${sw.elapsedMilliseconds} ms; first: ${pack.ref(res.first.book, res.first.chapter, res.first.best)}');
    expect(res.first.book, 18);
    expect(res.first.chapter, 23);
    final love = seek.search('love is patient and kind');
    expect(love.take(3).any((r) => r.book == 45 && r.chapter == 13), isTrue);
  }, skip: skip);

  test('Daily Bread and Study', () {
    final d = drawDaily(pack, false, -1, Random(1));
    expect(d, isNotNull);
    expect(loadGuides(pack.root).length, greaterThanOrEqualTo(8));
  }, skip: skip);
}
