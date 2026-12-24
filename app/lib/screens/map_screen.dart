// Root Word - Waymarks: the map. Drag to move, scroll or pinch to zoom, click a
// place for its verses. The land is ready-made pictures (waymarks.map); the names
// are written here, the best-known places first, so that they never overlap.
import 'dart:math' as math;
import 'dart:ui' as ui;

import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';

import '../app_state.dart';
import '../main.dart';
import '../theme.dart';
import '../waymarks.dart';
import 'atlas_screen.dart';

void openMap(BuildContext context, {int? place}) =>
    Navigator.of(context).push(MaterialPageRoute(builder: (_) => MapScreen(place: place)));

class MapScreen extends StatefulWidget {
  final int? place; // opens on this place, or on the Holy Land
  const MapScreen({super.key, this.place});
  @override
  State<MapScreen> createState() => _MapScreenState();
}

class _MapScreenState extends State<MapScreen> with SingleTickerProviderStateMixin {
  Waymarks? _w;
  Object? _error;
  Offset _center = Offset((35.3 + 180) / 360, mapY(32.0)); // on the world map, 0 to 1
  double _zoom = 7.6;
  Place? _chosen;
  Size _size = Size.zero;
  List<(Rect, Place)> _drawn = const []; // what can be clicked
  final Map<int, ui.Image> _images = {}; // newest last
  final Set<int> _loading = {};
  late final AnimationController _fly =
      AnimationController(vsync: this, duration: const Duration(milliseconds: 700));

  late final List<Place> _byFame = [..._w!.places]..sort((a, b) => b.verses.length - a.verses.length);
  double _dpr = 1;

  static const _most = 12.6, _least = 3.6;

  @override
  void initState() {
    super.initState();
    Waymarks.load().then((w) {
      if (!mounted) return;
      setState(() {
        _w = w;
        if (widget.place != null) _choose(w.places[widget.place!], jump: true);
      });
    }).catchError((Object e) {
      if (mounted) setState(() => _error = e);
    });
  }

  @override
  void dispose() {
    _fly.dispose();
    for (final i in _images.values) {
      i.dispose();
    }
    super.dispose();
  }

  double get _scale => Waymarks.tileSize * math.pow(2, _zoom); // the whole world, in dots
  Offset _toScreen(Offset world) => (world - _center) * _scale + _size.center(Offset.zero);
  Offset _toWorld(Offset p) => (p - _size.center(Offset.zero)) / _scale + _center;

  void _hold() {
    _zoom = _zoom.clamp(_least, _most);
    _center = Offset(_center.dx.clamp((-8 + 180) / 360, (72 + 180) / 360), _center.dy.clamp(mapY(49), mapY(9)));
  }

  void _zoomAt(Offset p, double by) => setState(() {
        final keep = _toWorld(p);
        _zoom += by;
        _hold();
        _center += keep - _toWorld(p);
        _hold();
      });

  void _choose(Place p, {bool jump = false}) {
    _chosen = p;
    if (p.spots.isEmpty) return;
    final to = p.spots.first.world;
    // Far enough out to see all the places it may have been, or the land around a region.
    // Only the Holy Land has pictures sharp enough to go closer than about 8.
    final s = p.spots.first, near = s.lon > 33.3 && s.lon < 37.7 && s.lat > 29.3 && s.lat < 34.7;
    var z = p.kind == 'region' ? (near ? 7.6 : 6.0) : (near ? 9.6 : 7.8);
    if (p.sure == 1 && p.spots.length > 1) {
      final far = p.spots.map((s) => (s.world - to).distance).reduce(math.max);
      if (far > 0) z = math.min(z, math.log(260 / (far * Waymarks.tileSize)) / math.ln2);
    }
    if (jump) {
      _center = to;
      _zoom = z;
      _hold();
      return;
    }
    final from = _center, z0 = _zoom, z1 = math.max(z.clamp(_least, _most), math.min(_zoom, near ? 11.0 : 8.6));
    final curve = CurvedAnimation(parent: _fly, curve: Curves.easeInOutCubic);
    void step() => setState(() {
          _center = Offset.lerp(from, to, curve.value)!;
          _zoom = z0 + (z1 - z0) * curve.value;
          _hold();
        });
    curve.addListener(step);
    _fly.forward(from: 0).whenCompleteOrCancel(curve.dispose);
  }

  ui.Image? _tile(int z, int x, int y) {
    final k = z << 24 | x << 12 | y, have = _images.remove(k);
    if (have != null) return _images[k] = have;
    if (_w!.hasTile(z, x, y) && _loading.add(k)) {
      _w!.tile(z, x, y).then((i) {
        _loading.remove(k);
        if (!mounted) return i.dispose();
        setState(() {
          _images[k] = i;
          while (_images.length > 400) {
            _images.remove(_images.keys.first)!.dispose();
          }
        });
      });
    }
    return null;
  }

  @override
  Widget build(BuildContext context) {
    final app = AppScope.of(context), c = RwColors.of(app.settings.night);
    return Scaffold(
      appBar: AppBar(title: const Text('Waymarks'), actions: [
        TextButton.icon(
          icon: Icon(Icons.search, color: c.barText),
          label: Text('Find a place', style: TextStyle(color: c.barText)),
          onPressed: _w == null
              ? null
              : () async {
                  final p = await showSearch<Place?>(context: context, delegate: _PlaceSearch(_byFame));
                  if (p != null && mounted) setState(() => _choose(p));
                },
        ),
        TextButton.icon(
          icon: Icon(Icons.auto_stories_outlined, color: c.barText),
          label: Text('Old maps', style: TextStyle(color: c.barText)),
          onPressed: () => Navigator.of(context).push(MaterialPageRoute(builder: (_) => const AtlasScreen())),
        ),
        const SizedBox(width: 10),
      ]),
      body: _w == null
          ? Center(
              child: _error == null
                  ? const CircularProgressIndicator()
                  : Text('The map could not be opened: $_error', style: TextStyle(color: c.text)))
          : LayoutBuilder(builder: (context, box) {
              final wide = box.maxWidth > 820;
              final map = _map(c), about = _chosen == null ? null : _about(c, app, _chosen!);
              if (about == null) return map;
              return wide
                  ? Row(children: [Expanded(child: map), SizedBox(width: 340, child: about)])
                  : Column(children: [Expanded(child: map), SizedBox(height: box.maxHeight * 0.36, child: about)]);
            }),
    );
  }

  Widget _map(RwColors c) => LayoutBuilder(builder: (context, box) {
        _size = box.biggest;
        _dpr = MediaQuery.devicePixelRatioOf(context);
        double last = 1;
        return Stack(children: [
          Listener(
            onPointerSignal: (e) {
              if (e is PointerScrollEvent) _zoomAt(e.localPosition, -e.scrollDelta.dy / 240);
            },
            child: GestureDetector(
              behavior: HitTestBehavior.opaque,
              onScaleStart: (_) {
                last = 1;
                _fly.stop();
              },
              onScaleUpdate: (d) => setState(() {
                _center -= d.focalPointDelta / _scale;
                if (d.scale != last) {
                  final keep = _toWorld(d.localFocalPoint);
                  _zoom += math.log(d.scale / last) / math.ln2;
                  _hold();
                  _center += keep - _toWorld(d.localFocalPoint);
                  last = d.scale;
                }
                _hold();
              }),
              onTapUp: (d) {
                final hit = _drawn.where((x) => x.$1.inflate(4).contains(d.localPosition));
                setState(() => hit.isEmpty ? _chosen = null : _choose(hit.first.$2));
              },
              child: ClipRect(child: CustomPaint(size: Size.infinite, painter: _MapPainter(this, c))),
            ),
          ),
          Positioned(
            right: 14,
            bottom: 14,
            child: Column(children: [
              for (final (icon, tip, by) in [(Icons.add, 'Closer', 0.7), (Icons.remove, 'Farther', -0.7)])
                Padding(
                  padding: const EdgeInsets.only(top: 8),
                  child: Material(
                    color: c.bar,
                    shape: const CircleBorder(),
                    elevation: 2,
                    child: IconButton(
                        tooltip: tip,
                        icon: Icon(icon, color: c.barText),
                        onPressed: () => _zoomAt(_size.center(Offset.zero), by)),
                  ),
                ),
            ]),
          ),
        ]);
      });

  Widget _about(RwColors c, AppState app, Place p) {
    final pack = app.pack!;
    return Material(
      color: c.bg,
      child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        Padding(
          padding: const EdgeInsets.fromLTRB(18, 12, 6, 0),
          child: Row(children: [
            Expanded(
                child: Text(p.name,
                    style: TextStyle(fontFamily: bodyFont, fontSize: 28, fontWeight: FontWeight.bold, color: c.verseNum))),
            IconButton(tooltip: 'Close', icon: const Icon(Icons.close), onPressed: () => setState(() => _chosen = null)),
          ]),
        ),
        Padding(
          padding: const EdgeInsets.fromLTRB(18, 0, 18, 10),
          child: Text('${p.about}\n${p.verses.length} verse${p.verses.length == 1 ? '' : 's'}',
              style: TextStyle(fontSize: 15, height: 1.4, color: c.heading)),
        ),
        Divider(height: 1, color: c.line),
        Expanded(
          child: ListView.builder(
            key: ValueKey(p.id),
            itemCount: p.verses.length,
            itemBuilder: (_, i) {
              final (b, ch, v) = pack.locate(p.verses[i]);
              return ListTile(
                title: Text(pack.ref(b, ch, v),
                    style: TextStyle(fontFamily: bodyFont, fontWeight: FontWeight.bold, fontSize: 16, color: c.verseNum)),
                subtitle: Text(pack.kjv.line(p.verses[i]),
                    maxLines: 3,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(fontFamily: bodyFont, fontSize: 15, height: 1.3, color: c.text)),
                onTap: () {
                  app.openChapter(b, ch, verse: v);
                  Navigator.of(context).popUntil((r) => r.isFirst);
                },
              );
            },
          ),
        ),
      ]),
    );
  }
}

/// Find a place by its name. The ones in the most verses come first.
class _PlaceSearch extends SearchDelegate<Place?> {
  final List<Place> places;
  _PlaceSearch(this.places) : super(searchFieldLabel: 'Find a place');

  // "bethlehem" finds Beth-lehem.
  static String _plain(String s) => s.toLowerCase().replaceAll(RegExp('[^a-z\u00e6 ]'), '').replaceAll('\u00e6', 'ae');

  @override
  List<Widget> buildActions(BuildContext context) =>
      [IconButton(tooltip: 'Clear', icon: const Icon(Icons.clear), onPressed: () => query = '')];
  @override
  Widget buildLeading(BuildContext context) =>
      IconButton(tooltip: 'Back', icon: const Icon(Icons.arrow_back), onPressed: () => close(context, null));
  @override
  Widget buildResults(BuildContext context) => buildSuggestions(context);
  @override
  Widget buildSuggestions(BuildContext context) {
    final q = _plain(query.trim());
    final all = places.where((p) => _plain(p.name).contains(q)).toList();
    return ListView.builder(
      itemCount: all.length,
      itemBuilder: (_, i) => ListTile(
        title: Text(all[i].name),
        subtitle: Text('${all[i].about}  ${all[i].verses.length} verse${all[i].verses.length == 1 ? '' : 's'}',
            maxLines: 1, overflow: TextOverflow.ellipsis),
        onTap: () => close(context, all[i]),
      ),
    );
  }
}

class _MapPainter extends CustomPainter {
  final _MapScreenState s;
  final RwColors c;
  _MapPainter(this.s, this.c);

  @override
  void paint(Canvas canvas, Size size) {
    final all = Offset.zero & size;
    final paint = Paint()..filterQuality = FilterQuality.medium;
    if (c.night) canvas.saveLayer(all, Paint()..colorFilter = const ColorFilter.matrix(
        [0.42, 0, 0, 0, 0, 0, 0.42, 0, 0, 0, 0, 0, 0.44, 0, 0, 0, 0, 0, 1, 0]));
    canvas.drawRect(all, Paint()..color = const Color(0xFFB0CBD1));
    // The pictures: the sharpest that are ready, over coarser ones.
    final want = (s._zoom + math.log(s._dpr) / math.ln2 * 0.7).round().clamp(Waymarks.minZoom, Waymarks.maxZoom);
    final a = s._toWorld(Offset.zero), b = s._toWorld(size.bottomRight(Offset.zero));
    for (var z = Waymarks.minZoom; z <= want; z++) {
      if (z != want && z != Waymarks.minZoom && z != 5 && z != 7 && z != want - 1) continue;
      final n = 1 << z;
      for (var y = (a.dy * n).floor(); y <= (b.dy * n).floor(); y++) {
        for (var x = (a.dx * n).floor(); x <= (b.dx * n).floor(); x++) {
          if (x < 0 || y < 0) continue;
          final img = s._tile(z, x, y);
          if (img == null) continue;
          final p = s._toScreen(Offset(x / n, y / n)), e = s._scale / n;
          canvas.drawImageRect(img, const Rect.fromLTWH(0, 0, 256, 256), Rect.fromLTWH(p.dx, p.dy, e + 0.6, e + 0.6), paint);
        }
      }
    }
    if (c.night) canvas.restore();

    // The names, those in the most verses first.
    final ink = c.night ? const Color(0xFFEDE3CF) : const Color(0xFF3A2C1C);
    final glow = c.night ? const Color(0xD0181818) : const Color(0xD0FBF5E4);
    final water = c.night ? const Color(0xFF9CC7D6) : const Color(0xFF2B5F73);
    final taken = <Rect>[], drawn = <(Rect, Place)>[];
    final sel = s._chosen;
    void name(Place p, Offset at, bool chosen) {
      final wet = p.kind == 'river' || p.kind == 'water', area = p.kind == 'region' || p.kind == 'valley' || wet;
      final mount = p.kind == 'mountain';
      final color = chosen ? (c.night ? const Color(0xFFFF9C8F) : const Color(0xFFA3201A)) : wet ? water : ink;
      final fs = chosen ? 19.0 : p.kind == 'region' ? 16.0 : p.verses.length > 60 ? 16.0 : 14.0;
      final t = TextPainter(
        text: TextSpan(
            text: p.sure == 1 && !chosen ? '${p.name} ?' : p.name,
            style: TextStyle(
                fontFamily: bodyFont,
                fontSize: fs,
                letterSpacing: p.kind == 'region' ? 1.6 : 0,
                fontWeight: chosen || p.verses.length > 60 ? FontWeight.bold : FontWeight.normal,
                fontStyle: area ? FontStyle.italic : FontStyle.normal,
                color: color,
                shadows: [for (final o in const [Offset(1, 1), Offset(-1, 1), Offset(1, -1), Offset(-1, -1)]) Shadow(color: glow, offset: o, blurRadius: 2)])),
        textDirection: TextDirection.ltr,
      )..layout();
      final dot = !area || chosen;
      final box = dot
          ? Rect.fromLTWH(at.dx - 5, at.dy - t.height / 2, t.width + 14, t.height)
          : Rect.fromCenter(center: at, width: t.width, height: t.height);
      if (!chosen && (taken.any(box.overlaps))) return t.dispose();
      taken.add(box.inflate(3));
      drawn.add((box, p));
      if (chosen) {
        canvas.drawCircle(at, 9, Paint()..color = glow);
        canvas.drawCircle(at, 6.5, Paint()..color = color);
        canvas.drawCircle(at, 2.5, Paint()..color = glow);
      } else if (mount) {
        canvas.drawPath(Path()..addPolygon([at + const Offset(0, -5), at + const Offset(5, 4), at + const Offset(-5, 4)], true), Paint()..color = color);
      } else if (dot) {
        canvas.drawCircle(at, 4.2, Paint()..color = glow);
        canvas.drawCircle(at, 3, p.sure == 1 ? (Paint()..color = color..style = PaintingStyle.stroke..strokeWidth = 1.3) : (Paint()..color = color));
      }
      t.paint(canvas, dot ? Offset(at.dx + (chosen ? 13 : 8), at.dy - t.height / 2) : box.topLeft);
      t.dispose();
    }

    if (sel != null && sel.spots.isNotEmpty) {
      // the other places it may have been
      if (sel.sure == 1) {
        for (final o in sel.spots.skip(1)) {
          final at = s._toScreen(o.world);
          canvas.drawCircle(at, 7, Paint()..color = glow);
          canvas.drawCircle(at, 5, Paint()..color = const Color(0xFFA3201A)..style = PaintingStyle.stroke..strokeWidth = 2);
          taken.add(Rect.fromCircle(center: at, radius: 8));
        }
      }
      name(sel, s._toScreen(sel.spots.first.world), true);
    }
    // Fewer names from far away: only places in enough verses.
    final least = s._zoom >= 9.3 ? 1 : math.pow(2, (9.3 - s._zoom) * 0.9);
    for (final p in s._byFame) {
      if (p.verses.length < least) break;
      if (p == sel || p.spots.isEmpty) continue;
      final at = s._toScreen(p.spots.first.world);
      if (all.inflate(20).contains(at)) name(p, at, false);
    }
    s._drawn = drawn;
  }

  @override
  bool shouldRepaint(_MapPainter old) => true;
}
