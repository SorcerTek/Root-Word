import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:root_word/install.dart';
import 'package:root_word/pack.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  test('the Bible data inside the app installs and opens, and keeps the person\'s files', () async {
    final dir = (await Directory.systemTemp.createTemp('rw')).path;
    await installBundled(dir);
    final pack = await Pack.open(dir);
    expect(pack.verseCount, 31102);
    expect(File('$dir/seek/vocab.bin').existsSync(), isTrue);
    File('$dir/bookmarks.txt').writeAsStringSync('John 3:16\n');
    File('$dir/manifest.txt').writeAsStringSync('built=old\n');
    await installBundled(dir); // a newer app: data refreshed, bookmarks kept
    expect(File('$dir/bookmarks.txt').readAsStringSync(), 'John 3:16\n');
    Directory(dir).deleteSync(recursive: true);
  });

  test('finds voices in an unzipped voice zip', () async {
    final dir = (await Directory.systemTemp.createTemp('rw')).path;
    Directory('$dir/rootword/shema/kokoro-bella/43').createSync(recursive: true);
    File('$dir/rootword/shema/kokoro-bella/43/001.mp3').writeAsStringSync('x');
    final v = findVoices(dir);
    expect(v.single.path.endsWith('kokoro-bella'), isTrue);
    final dest = (await Directory.systemTemp.createTemp('rw')).path;
    expect(await addVoices(dest, v), ['kokoro-bella']);
    expect(File('$dest/shema/kokoro-bella/43/001.mp3').existsSync(), isTrue);
  });
}
