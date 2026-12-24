// Root Word - Waymarks: the places the Bible names, and the map they stand on.
// "Set thee up waymarks" (Jeremiah 31:21). places.txt and placewords.txt are made
// by tools/make_waymarks.py from OpenBible.info's data, waymarks.map by
// tools/make_maptiles.swift; tools/FORMAT.md describes them. They ship inside the
// app and are read from there, whichever data folder is in use.
import 'dart:math' as math;
import 'dart:typed_data';
import 'dart:ui' as ui;

import 'package:flutter/services.dart';

import 'pack.dart';

/// One place a site may have been.
class Spot {
  final double lon, lat;
  final int score; // 0 to 1000: how many scholars, and how sure
  final String modern; // its name today
  const Spot(this.lon, this.lat, this.score, this.modern);

  /// Where it is on the world map, 0 to 1 from the west and from the north.
  Offset get world => Offset((lon + 180) / 360, mapY(lat));
}

double mapY(double lat) {
  final r = lat * math.pi / 180;
  return (1 - math.log(math.tan(r) + 1 / math.cos(r)) / math.pi) / 2;
}

class Place {
  final int id;
  final String name, kind; // town, region, mountain, river, water, island, valley or place
  final int sure; // 3 agreed, 2 likely, 1 one of several guesses, 0 not known
  final List<Spot> spots; // the likeliest first
  final List<int> verses; // global verse numbers
  const Place(this.id, this.name, this.kind, this.sure, this.spots, this.verses);

  static Place parse(int id, String line) {
    final f = line.split('|');
    return Place(id, f[0], f[1], int.parse(f[2]), [
      for (final s in f[3].split(';'))
        if (s.isNotEmpty)
          () {
            final p = s.split(',');
            return Spot(double.parse(p[0]), double.parse(p[1]), int.parse(p[2]), p.sublist(3).join(','));
          }()
    ], [
      for (final v in f[4].split(',')) int.parse(v)
    ]);
  }

  String get about => switch (sure) {
        3 => spots.first.modern.isEmpty || spots.first.modern == name ? 'The site is well known.' : 'Known today as ${spots.first.modern}.',
        2 => 'Probably at ${_modern(spots.first)}.',
        1 when spots.length > 1 => 'The site is not certain. It may have been at ${_list(spots.map(_modern).toList())}.',
        1 => 'The site is not certain. It may have been at ${_modern(spots.first)}.',
        _ => 'No one knows today where this was.',
      };
  static String _modern(Spot s) => s.modern.isEmpty ? 'the place shown' : s.modern;
  static String _list(List<String> a) => a.length < 2 ? a.join() : '${a.sublist(0, a.length - 1).join(', ')} or ${a.last}';
}

/// The words [first] to [last] of a verse name [place].
class PlaceWord {
  final int first, last, place;
  const PlaceWord(this.first, this.last, this.place);
}

/// A file of map pictures: 256-pixel JPEG tiles by key (zoom << 24 | x << 12 | y).
class Tiles {
  final Uint8List _bytes;
  final Map<int, (int, int)> _at = {}; // key -> offset, length
  Tiles(this._bytes) {
    final d = ByteData.sublistView(_bytes);
    for (var i = 0, o = 8; i < d.getUint32(4, Endian.little); i++, o += 12) {
      _at[d.getUint32(o, Endian.little)] = (d.getUint32(o + 4, Endian.little), d.getUint32(o + 8, Endian.little));
    }
  }
  bool has(int z, int x, int y) => _at.containsKey(z << 24 | x << 12 | y);
  Future<ui.Image> image(int z, int x, int y) async {
    final (at, len) = _at[z << 24 | x << 12 | y]!;
    final codec = await ui.instantiateImageCodec(Uint8List.sublistView(_bytes, at, at + len));
    return (await codec.getNextFrame()).image;
  }
}

/// One of the old maps, from George Adam Smith's atlas of 1915.
class Plate {
  final int id;
  final String title, years;
  final int width, height; // at level 4; each level below is half the size
  const Plate(this.id, this.title, this.years, this.width, this.height);
}

class Atlas {
  final List<Plate> plates;
  final Tiles _tiles;
  Atlas._(this.plates, this._tiles);

  static Future<Atlas>? _loaded;
  static Future<Atlas> load() => _loaded ??= () async {
        final lines = (await rootBundle.loadString('assets/waymarks/atlas.txt')).trim().split('\n');
        return Atlas._([
          for (final (i, l) in lines.indexed)
            () {
              final f = l.split('|');
              return Plate(i, f[0], f[1], int.parse(f[2]), int.parse(f[3]));
            }()
        ], Tiles(await _asset('atlas.map')));
      }();

  static const levels = 5;

  /// A whole map, put together from its tiles.
  Future<ui.Image> picture(Plate p, int level) async {
    final d = 1 << (levels - 1 - level), w = p.width ~/ d, h = p.height ~/ d;
    final rec = ui.PictureRecorder(), canvas = ui.Canvas(rec);
    final parts = await Future.wait([
      for (var y = 0; y * 256 < h; y++)
        for (var x = 0; x * 256 < w; x++)
          _tiles.image(p.id * 8 + level, x, y).then((i) => (Offset(x * 256.0, y * 256.0), i))
    ]);
    for (final (at, i) in parts) {
      canvas.drawImage(i, at, ui.Paint());
    }
    final done = rec.endRecording(), out = await done.toImage(w, h);
    done.dispose();
    for (final (_, i) in parts) {
      i.dispose();
    }
    return out;
  }
}

Future<Uint8List> _asset(String f) async {
  final d = await rootBundle.load('assets/waymarks/$f');
  return d.buffer.asUint8List(d.offsetInBytes, d.lengthInBytes);
}

class Waymarks {
  final List<Place> places;
  final IndexedText _words;
  final Tiles _tiles;
  Waymarks._(this.places, this._words, this._tiles);

  static Future<Waymarks>? _loaded;
  static Future<Waymarks> load() => _loaded ??= _load();

  static Future<Waymarks> _load() async {
    final idx = u32(await _asset('places.idx')), text = IndexedText(idx, await _asset('places.txt'));
    final words = IndexedText(u32(await _asset('placewords.idx')), await _asset('placewords.txt'));
    return Waymarks._([for (var i = 0; i < idx.length - 1; i++) Place.parse(i, text.line(i))], words,
        Tiles(await _asset('waymarks.map')));
  }

  List<PlaceWord> inVerse(int verse) => [
        for (final w in _words.line(verse).split(','))
          if (w.isNotEmpty)
            () {
              final a = w.split(RegExp('[-:]'));
              return PlaceWord(int.parse(a[0]), int.parse(a[1]), int.parse(a[2]));
            }()
      ];

  /// The place that word [word] of a verse names, or null.
  Place? at(int verse, int word) {
    for (final w in inVerse(verse)) {
      if (word >= w.first && word <= w.last) return places[w.place];
    }
    return null;
  }

  static const minZoom = 3, maxZoom = 11, tileSize = 256.0;
  bool hasTile(int z, int x, int y) => _tiles.has(z, x, y);
  Future<ui.Image> tile(int z, int x, int y) => _tiles.image(z, x, y);
}
