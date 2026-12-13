// Root Word - Shema: the chapter read aloud, from the voices in
// rootword/shema/<voice>/ (see firmware/src/shema.h):
//     voice.txt                         name, one-line description, credit
//     <book 01-66>/<chapter 001-150>.mp3
//     <book 01-66>/<chapter 001-150>.tim  "SHT1", u32 count, then count records of
//                                         u16 verse, u16 word, u32 start ms
// Voices are never made here: they are rendered on the server and copied in.
import 'dart:async';
import 'dart:io';

import 'package:flutter/foundation.dart';
import 'package:just_audio/just_audio.dart';

class Voice {
  final String folder, name, about, credit;
  const Voice(this.folder, this.name, this.about, this.credit);
}

List<Voice> listVoices(String root) {
  final dir = Directory('$root/shema');
  if (!dir.existsSync()) return [];
  final out = <Voice>[];
  for (final d in dir.listSync().whereType<Directory>()) {
    final folder = d.uri.pathSegments.where((s) => s.isNotEmpty).last;
    if (folder.startsWith('.') || folder.startsWith('_')) continue;
    final info = File('${d.path}/voice.txt');
    var lines = <String>[];
    if (info.existsSync()) {
      try {
        lines = info.readAsLinesSync().map((l) => l.trim()).toList();
      } catch (_) {}
    }
    String at(int i) => i < lines.length ? lines[i] : '';
    out.add(Voice(folder, at(0).isEmpty ? folder : at(0), at(1), at(2)));
  }
  out.sort((a, b) => a.name.toLowerCase().compareTo(b.name.toLowerCase()));
  return out;
}

class _Timing {
  final int verse, word, ms;
  const _Timing(this.verse, this.word, this.ms);
}

List<_Timing> _readTimings(File f) {
  if (!f.existsSync()) return const [];
  try {
    final b = f.readAsBytesSync();
    final d = ByteData.sublistView(b);
    if (b.length < 8 || String.fromCharCodes(b.sublist(0, 4)) != 'SHT1') return const [];
    final n = d.getUint32(4, Endian.little);
    final out = <_Timing>[];
    for (var i = 0; i < n && 8 + 8 * i + 8 <= b.length; i++) {
      final o = 8 + 8 * i;
      out.add(_Timing(d.getUint16(o, Endian.little), d.getUint16(o + 2, Endian.little), d.getUint32(o + 4, Endian.little)));
    }
    return out;
  } catch (_) {
    return const [];
  }
}

/// Reads one chapter at a time and says which word is being read.
class Shema extends ChangeNotifier {
  final String root;
  final AudioPlayer _player = AudioPlayer();
  List<_Timing> _timings = const [];
  StreamSubscription<Duration>? _pos;
  StreamSubscription<PlayerState>? _state;
  Timer? _sleepTimer;

  int book = -1, chapter = 0; // what is loaded
  int verse = -1, word = -1; // the word being read now (0-based)
  String voice = '';
  String? error;
  bool _finished = false;

  /// Called when a chapter has been read to the end.
  void Function()? onChapterEnd;

  Shema(this.root) {
    _state = _player.playerStateStream.listen((s) {
      if (s.processingState == ProcessingState.completed && !_finished) {
        _finished = true;
        verse = word = -1;
        notifyListeners();
        onChapterEnd?.call();
      } else {
        notifyListeners();
      }
    });
    _pos = _player
        .createPositionStream(minPeriod: const Duration(milliseconds: 30), maxPeriod: const Duration(milliseconds: 60))
        .listen(_onPosition);
  }

  bool get active => book >= 0;
  bool get playing => _player.playing;

  String _folder(List<Voice> all) {
    if (voice.isNotEmpty && all.any((v) => v.folder == voice)) return voice;
    return all.isEmpty ? '' : all.first.folder;
  }

  String _path(String folder, int book, int chapter, String ext) =>
      '$root/shema/$folder/${(book + 1).toString().padLeft(2, '0')}/${chapter.toString().padLeft(3, '0')}.$ext';

  bool available(int book, int chapter) {
    final f = _folder(listVoices(root));
    return f.isNotEmpty && File(_path(f, book, chapter, 'mp3')).existsSync();
  }

  /// Start reading a chapter at a verse (0-based).
  Future<bool> play(int book, int chapter, {int startVerse = 0}) async {
    final all = listVoices(root);
    final folder = _folder(all);
    if (folder.isEmpty) {
      error = 'No voices yet. Copy a voice folder into rootword/shema.';
      notifyListeners();
      return false;
    }
    final mp3 = File(_path(folder, book, chapter, 'mp3'));
    if (!mp3.existsSync()) {
      error = 'This voice has no reading of this chapter.';
      notifyListeners();
      return false;
    }
    error = null;
    _timings = _readTimings(File(_path(folder, book, chapter, 'tim')));
    this.book = book;
    this.chapter = chapter;
    verse = word = -1;
    _finished = false;
    try {
      await _player.setFilePath(mp3.path);
      var start = Duration.zero;
      if (startVerse > 0) {
        for (final t in _timings) {
          if (t.verse >= startVerse) {
            start = Duration(milliseconds: t.ms);
            break;
          }
        }
      }
      if (start > Duration.zero) await _player.seek(start);
      _player.play();
    } catch (e) {
      error = 'Could not play ${mp3.path}: $e';
      this.book = -1;
      notifyListeners();
      return false;
    }
    notifyListeners();
    return true;
  }

  void pause() {
    _player.pause();
    notifyListeners();
  }

  void resume() {
    _player.play();
    notifyListeners();
  }

  Future<void> stop() async {
    _sleepTimer?.cancel();
    await _player.stop();
    book = -1;
    verse = word = -1;
    notifyListeners();
  }


  /// Stop reading after this many minutes (0: no timer).
  void sleepAfter(int minutes) {
    _sleepTimer?.cancel();
    if (minutes > 0) _sleepTimer = Timer(Duration(minutes: minutes), stop);
  }

  void _onPosition(Duration p) {
    if (_timings.isEmpty || book < 0) return;
    final ms = p.inMilliseconds;
    var lo = 0, hi = _timings.length - 1, at = -1;
    while (lo <= hi) {
      final mid = (lo + hi) >> 1;
      if (_timings[mid].ms <= ms) {
        at = mid;
        lo = mid + 1;
      } else {
        hi = mid - 1;
      }
    }
    final v = at < 0 ? -1 : _timings[at].verse, w = at < 0 ? -1 : _timings[at].word;
    if (v != verse || w != word) {
      verse = v;
      word = w;
      notifyListeners();
    }
  }

  @override
  void dispose() {
    _sleepTimer?.cancel();
    _pos?.cancel();
    _state?.cancel();
    _player.dispose();
    super.dispose();
  }
}
