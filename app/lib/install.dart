// Root Word - the app's own data folder. The Bible data ships inside the app
// (assets/pack) and is copied on first start to the app's own folder
// (on a Mac: ~/Library/Application Support/com.sorcertek.rootWord/rootword).
// Bookmarks, notes, highlights and voices are kept there too, so each person
// who installs the app has their own.
import 'dart:convert';
import 'dart:io';

import 'package:flutter/services.dart';
import 'package:path_provider/path_provider.dart';

Future<String> dataDir() async => '${(await getApplicationSupportDirectory()).path}/rootword';

String _built(String manifest) =>
    const LineSplitter().convert(manifest).firstWhere((l) => l.startsWith('built='), orElse: () => '');

const _personal = {'bookmarks.txt', 'notes.txt', 'highlights.txt'};

/// Copy the bundled Bible data into [dir] if it is not there yet, or if the
/// app carries a newer build of it. The person's own files are never touched.
Future<void> installBundled(String dir) async {
  final bundled = await rootBundle.loadString('assets/pack/manifest.txt');
  final have = File('$dir/manifest.txt');
  final manifest = await AssetManifest.loadFromAssetBundle(rootBundle);
  final assets = manifest.listAssets().where((a) => a.startsWith('assets/pack/')).toList();
  final same = have.existsSync() && _built(have.readAsStringSync()) == _built(bundled);
  // The same build: only add files that a newer app brought (such as branches.txt).
  for (final asset in assets) {
    final rel = asset.substring('assets/pack/'.length);
    if (_personal.contains(rel)) continue; // never the person's own files
    final out = File('$dir/$rel');
    if (same && out.existsSync()) continue;
    await out.parent.create(recursive: true);
    final data = await rootBundle.load(asset);
    await out.writeAsBytes(data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes), flush: true);
  }
  // The manifest last, so a copy cut short is redone next time.
  await File('$dir/manifest.txt').writeAsString(bundled);
}

/// The sentence model for Seek by meaning ships inside the app (assets/meaning).
/// It is copied next to the data folder ([dataDir]/../meaning), so it works
/// whichever rootword folder is in use. Returns that folder.
Future<String> installMeaning() async {
  final dir = '${(await getApplicationSupportDirectory()).path}/meaning';
  final manifest = await AssetManifest.loadFromAssetBundle(rootBundle);
  for (final asset in manifest.listAssets().where((a) => a.startsWith('assets/meaning/'))) {
    final out = File('$dir/${asset.substring('assets/meaning/'.length)}');
    final data = await rootBundle.load(asset);
    if (out.existsSync() && out.lengthSync() == data.lengthInBytes) continue;
    await out.parent.create(recursive: true);
    await out.writeAsBytes(data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes), flush: true);
  }
  return dir;
}

/// Where the voice folders are in what someone chose: an unzipped voice zip
/// (rootword/shema/<voice>), a shema folder, or one voice folder.
List<Directory> findVoices(String chosen) {
  bool isVoice(Directory d) =>
      File('${d.path}/voice.txt').existsSync() ||
      d.listSync().whereType<Directory>().any((x) => RegExp(r'/\d\d$').hasMatch(x.path));
  final d = Directory(chosen);
  if (!d.existsSync()) return [];
  for (final shema in ['$chosen/rootword/shema', '$chosen/shema', chosen]) {
    final s = Directory(shema);
    if (!s.existsSync()) continue;
    final voices = s.listSync().whereType<Directory>().where((v) => !v.path.split('/').last.startsWith('.') && isVoice(v));
    if (voices.isNotEmpty) return voices.toList();
  }
  return isVoice(d) ? [d] : [];
}

/// Copy voice folders into [dir]/shema, adding to what is there (so the Old
/// and New Testament halves of a voice can be added one after the other).
/// Returns the names of the voices added. [progress] gets each file copied.
Future<List<String>> addVoices(String dir, List<Directory> voices, {void Function(int files)? progress}) async {
  final names = <String>[];
  var count = 0;
  for (final v in voices) {
    final name = v.path.split('/').where((s) => s.isNotEmpty).last;
    final dest = '$dir/shema/$name';
    await for (final e in v.list(recursive: true)) {
      if (e is! File) continue;
      final rel = e.path.substring(v.path.length + 1);
      if (rel.split('/').any((p) => p.startsWith('.'))) continue;
      final out = File('$dest/$rel');
      await out.parent.create(recursive: true);
      await e.copy(out.path);
      progress?.call(++count);
    }
    names.add(name);
  }
  return names;
}

/// On a Mac, unzip a voice zip into a temporary folder (with the system's own ditto).
Future<String?> unzipToTemp(String zip) async {
  if (!Platform.isMacOS) return null;
  final tmp = await Directory.systemTemp.createTemp('rootword-voice');
  final r = await Process.run('/usr/bin/ditto', ['-x', '-k', zip, tmp.path]);
  return r.exitCode == 0 ? tmp.path : null;
}
