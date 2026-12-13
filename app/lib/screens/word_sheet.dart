// Root Word - Wellspring's word study, in a sheet over the reader.
import 'package:flutter/material.dart';

import '../app_state.dart';
import '../settings.dart';
import '../theme.dart';
import '../wellspring.dart';
import 'help_screen.dart';

final _hebrew = RegExp('[֐-׿]');

Future<void> showWordSheet(BuildContext context, AppState a, int verse, String english, String tag) {
  final c = RwColors.of(a.settings.night);
  final study = buildWordStudy(a.pack!, verse, english, tag, points: a.settings.on(Feature.hebrewPoints));
  final size = a.settings.textSize;
  return showModalBottomSheet(
    context: context,
    isScrollControlled: true,
    backgroundColor: c.bg,
    constraints: const BoxConstraints(maxWidth: 820),
    builder: (context) => DraggableScrollableSheet(
      expand: false,
      initialChildSize: 0.7,
      maxChildSize: 0.95,
      builder: (context, scroll) => FutureBuilder<List<WsPara>>(
        future: study,
        builder: (context, snap) {
          if (!snap.hasData) return const Center(child: CircularProgressIndicator());
          return ListView(
            controller: scroll,
            padding: const EdgeInsets.fromLTRB(32, 24, 32, 40),
            children: [
              for (final p in snap.data!) _para(p, c, size),
              const SizedBox(height: 24),
              Center(
                child: TextButton.icon(
                  icon: const Icon(Icons.help_outline),
                  label: const Text('How to use Wellspring'),
                  onPressed: () => Navigator.of(context)
                      .push(MaterialPageRoute(builder: (_) => const HelpScreen(topic: 'wellspring'))),
                ),
              ),
            ],
          );
        },
      ),
    ),
  );
}

Widget _para(WsPara p, RwColors c, double size) {
  if (p.style == WsStyle.rule) {
    return Padding(padding: EdgeInsets.only(top: p.gap), child: Divider(color: c.line, thickness: 1));
  }
  final hebrew = _hebrew.hasMatch(p.text);
  var st = TextStyle(fontFamily: bodyFont, fontSize: size * 0.9, height: 1.45, color: c.text);
  switch (p.style) {
    case WsStyle.title:
      st = st.copyWith(fontSize: size * 1.5, fontWeight: FontWeight.bold, color: c.verseNum);
    case WsStyle.big:
      st = st.copyWith(fontSize: size * 2.2, height: 1.3);
    case WsStyle.label:
      st = st.copyWith(fontSize: size * 0.8, fontWeight: FontWeight.bold, color: c.heading, letterSpacing: 0.5);
    case WsStyle.accent:
      st = st.copyWith(color: c.verseNum, fontSize: size);
    case WsStyle.muted:
      st = st.copyWith(color: c.heading);
    default:
      break;
  }
  if (hebrew) st = st.copyWith(fontFamilyFallback: const [hebrewFont]);
  return Padding(
    padding: EdgeInsets.only(top: p.gap * 0.7),
    child: SelectableText(p.text, style: st, textAlign: p.center ? TextAlign.center : TextAlign.start),
  );
}
