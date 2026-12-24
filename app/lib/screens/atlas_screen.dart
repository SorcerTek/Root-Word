// Root Word - Waymarks: the old maps, from George Adam Smith's Atlas of the
// Historical Geography of the Holy Land (1915), like those in the back of a Bible.
import 'dart:ui' as ui;

import 'package:flutter/material.dart';

import '../main.dart';
import '../theme.dart';
import '../waymarks.dart';

class AtlasScreen extends StatelessWidget {
  const AtlasScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final c = RwColors.of(AppScope.of(context).settings.night);
    return Scaffold(
      appBar: AppBar(title: const Text('Old maps')),
      body: FutureBuilder(
        future: Atlas.load(),
        builder: (context, snap) {
          final atlas = snap.data;
          if (atlas == null) {
            return Center(
                child: snap.hasError
                    ? Text('The old maps could not be opened: ${snap.error}', style: TextStyle(color: c.text))
                    : const CircularProgressIndicator());
          }
          return CustomScrollView(slivers: [
            SliverPadding(
              padding: const EdgeInsets.fromLTRB(28, 20, 28, 0),
              sliver: SliverToBoxAdapter(
                child: Text(
                    'From the Atlas of the Historical Geography of the Holy Land, by George Adam Smith and J. G. '
                    'Bartholomew, 1915. Dates and some places have been studied further since then.',
                    style: TextStyle(fontSize: 15, height: 1.4, color: c.heading)),
              ),
            ),
            SliverPadding(
              padding: const EdgeInsets.all(28),
              sliver: SliverGrid.builder(
                gridDelegate: const SliverGridDelegateWithMaxCrossAxisExtent(
                    maxCrossAxisExtent: 260, mainAxisExtent: 330, crossAxisSpacing: 20, mainAxisSpacing: 20),
                itemCount: atlas.plates.length,
                itemBuilder: (context, i) {
                  final p = atlas.plates[i];
                  return InkWell(
                    borderRadius: BorderRadius.circular(8),
                    onTap: () => Navigator.of(context)
                        .push(MaterialPageRoute(builder: (_) => _PlateScreen(atlas: atlas, plate: p))),
                    child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
                      Expanded(child: _Picture(atlas: atlas, plate: p, level: 1, dim: c.night)),
                      const SizedBox(height: 8),
                      Text(p.title,
                          maxLines: 2,
                          textAlign: TextAlign.center,
                          style: TextStyle(
                              fontFamily: bodyFont, fontSize: 17, fontWeight: FontWeight.bold, color: c.verseNum)),
                      Text(p.years, textAlign: TextAlign.center, style: TextStyle(fontSize: 13, color: c.heading)),
                    ]),
                  );
                },
              ),
            ),
          ]);
        },
      ),
    );
  }
}

class _PlateScreen extends StatelessWidget {
  final Atlas atlas;
  final Plate plate;
  const _PlateScreen({required this.atlas, required this.plate});

  @override
  Widget build(BuildContext context) => Scaffold(
        appBar: AppBar(title: Text(plate.title)),
        body: InteractiveViewer(
          maxScale: 8,
          child: SizedBox.expand(
              child: _Picture(
                  atlas: atlas, plate: plate, level: 4, dim: AppScope.of(context).settings.night)),
        ),
      );
}

class _Picture extends StatefulWidget {
  final Atlas atlas;
  final Plate plate;
  final int level;
  final bool dim; // softer at night
  const _Picture({required this.atlas, required this.plate, required this.level, required this.dim});
  @override
  State<_Picture> createState() => _PictureState();
}

class _PictureState extends State<_Picture> {
  ui.Image? _image;

  @override
  void initState() {
    super.initState();
    widget.atlas.picture(widget.plate, widget.level).then((i) {
      if (!mounted) return i.dispose();
      setState(() => _image = i);
    });
  }

  @override
  void dispose() {
    _image?.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => _image == null
      ? const Center(child: SizedBox(width: 28, height: 28, child: CircularProgressIndicator(strokeWidth: 2)))
      : RawImage(
          image: _image,
          fit: BoxFit.contain,
          filterQuality: FilterQuality.medium,
          color: widget.dim ? const Color(0xFFA0A0A0) : null,
          colorBlendMode: BlendMode.modulate);
}
