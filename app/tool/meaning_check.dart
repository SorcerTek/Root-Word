// Check the Dart sentence model against Python's: meaning_check.dart <seek dir> <qs.json> <qref.txt>
import 'dart:convert';
import 'dart:io';
import 'package:root_word/meaning.dart';

Future<void> main(List<String> a) async {
  final sw = Stopwatch()..start();
  final m = (await Meaning.load(a[0]))!;
  print('loaded in ${sw.elapsedMilliseconds} ms');
  final qs = (jsonDecode(File(a[1]).readAsStringSync()) as List).cast<String>();
  final ref = File(a[2]).readAsLinesSync().where((l) => l.trim().isNotEmpty).map((l) => l.trim().split(RegExp(r'\s+')).map(double.parse).toList()).toList();
  for (var i = 0; i < qs.length; i++) {
    print(m.tokens(m.prefix + qs[i]));
    sw.reset();
    final v = m.embed(qs[i]);
    final t = sw.elapsedMilliseconds;
    var c = 0.0;
    for (var j = 0; j < v.length; j++) {
      c += v[j] * ref[i][j];
    }
    sw.reset();
    m.scores(qs[i]);
    print('cosine to Python ${c.toStringAsFixed(4)}, embed $t ms, all verses ${sw.elapsedMilliseconds} ms');
  }
}
