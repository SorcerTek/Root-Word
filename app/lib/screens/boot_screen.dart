// Root Word - the startup animation and logo (made smooth for the
// computer: 60 frames a second, larger, and the logo
// fades in). A click or a key skips it.
import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/scheduler.dart';
import 'package:flutter/services.dart';

class BootScreen extends StatefulWidget {
  final bool animate;
  final Future<void> ready; // the data pack opening meanwhile
  final VoidCallback onDone;
  const BootScreen({super.key, required this.animate, required this.ready, required this.onDone});
  @override
  State<BootScreen> createState() => _BootScreenState();
}

class _BootScreenState extends State<BootScreen> with SingleTickerProviderStateMixin {
  int _frames = 172;
  double _fps = 60;
  Color _bg = const Color(0xFF02070E);
  int _frame = 0;
  bool _playing = false, _logo = false, _done = false;
  late final Ticker _ticker = createTicker(_tick);
  final List<ImageProvider> _images = [];

  @override
  void initState() {
    super.initState();
    _start();
  }

  Future<void> _start() async {
    try {
      final txt = await rootBundle.loadString('assets/boot/boot.txt');
      for (final line in txt.split('\n')) {
        final eq = line.indexOf('=');
        if (eq < 0) continue;
        final k = line.substring(0, eq).trim(), v = line.substring(eq + 1).trim();
        if (k == 'frames') _frames = int.tryParse(v) ?? _frames;
        if (k == 'fps') _fps = double.tryParse(v) ?? _fps;
        if (k == 'bg') _bg = Color(0xFF000000 | (int.tryParse(v, radix: 16) ?? 0x02070E));
      }
    } catch (_) {}
    if (!mounted) return;
    final logo = precacheImage(const AssetImage('assets/boot/logo.jpg'), context).catchError((_) {});
    if (!widget.animate) {
      await logo;
      if (!mounted) return;
      setState(() => _logo = true);
      await Future.wait([widget.ready, Future.delayed(const Duration(milliseconds: 900))]);
      _finish();
      return;
    }
    for (var i = 1; i <= _frames; i++) {
      _images.add(AssetImage('assets/boot/frame-${i.toString().padLeft(3, '0')}.jpg'));
    }
    // Load every frame first, so playback never stutters.
    await Future.wait([logo, ..._images.map((im) => precacheImage(im, context).catchError((_) {}))]);
    if (!mounted) return;
    setState(() => _playing = true);
    _ticker.start();
  }

  // Frames follow the clock, not a timer, so the pace stays even.
  void _tick(Duration t) {
    final f = (t.inMicroseconds * _fps / 1e6).floor();
    if (f >= _frames) {
      _ticker.stop();
      _showLogo();
    } else if (f != _frame) {
      setState(() => _frame = f);
    }
  }

  Future<void> _showLogo() async {
    if (!mounted || _done) return;
    setState(() => _logo = true);
    await Future.wait([widget.ready, Future.delayed(const Duration(milliseconds: 1800))]);
    _finish();
  }

  void _finish() {
    if (_done || !mounted) return;
    _done = true;
    if (_ticker.isActive) _ticker.stop();
    widget.onDone();
  }

  Future<void> _skip() async {
    if (_ticker.isActive) _ticker.stop();
    await widget.ready;
    _finish();
  }

  @override
  void dispose() {
    _ticker.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    Widget picture;
    if (_logo) {
      picture = const Image(
          key: ValueKey('logo'), image: AssetImage('assets/boot/logo.jpg'), fit: BoxFit.contain, filterQuality: FilterQuality.high);
    } else if (_playing) {
      picture = Image(
          key: const ValueKey('anim'),
          image: _images[_frame],
          fit: BoxFit.contain,
          gaplessPlayback: true,
          filterQuality: FilterQuality.high);
    } else {
      picture = const SizedBox.shrink(key: ValueKey('blank'));
    }
    return Focus(
      autofocus: true,
      onKeyEvent: (_, e) {
        if (e is KeyDownEvent) _skip();
        return KeyEventResult.handled;
      },
      child: GestureDetector(
        onTap: _skip,
        child: Container(
          color: _bg,
          alignment: Alignment.center,
          child: ConstrainedBox(
            constraints: const BoxConstraints(maxWidth: 1280),
            child: AspectRatio(
              aspectRatio: 16 / 9,
              // Fades in from the dark, and the last frame melts into the logo.
              child: AnimatedSwitcher(
                duration: const Duration(milliseconds: 900),
                switchInCurve: Curves.easeInOut,
                switchOutCurve: Curves.easeInOut,
                layoutBuilder: (cur, prev) => Stack(fit: StackFit.expand, children: [...prev, if (cur != null) cur]),
                child: picture,
              ),
            ),
          ),
        ),
      ),
    );
  }
}
