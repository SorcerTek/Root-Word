// Root Word - Settings: a switch for every feature, then the reader, Shema,
// the Root Word folder, and About.
import 'dart:io';

import 'package:file_picker/file_picker.dart';
import 'package:flutter/material.dart';

import '../install.dart';

import '../main.dart';
import '../settings.dart';
import '../shema.dart';
import '../theme.dart';
import '../version.dart';
import 'setup_screen.dart';

class SettingsScreen extends StatelessWidget {
  const SettingsScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final s = a.settings;
    final c = RwColors.of(s.night);
    final voices = a.pack == null ? <Voice>[] : listVoices(a.pack!.root);
    final voice = voices.where((v) => v.folder == s.voice).firstOrNull ?? voices.firstOrNull;

    Widget head(String t) => Padding(
          padding: const EdgeInsets.fromLTRB(16, 26, 16, 6),
          child: Text(t, style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold, color: c.heading)),
        );

    final rows = <Widget>[
      head('Features'),
      for (final f in Feature.values)
        if (f.parent == null || s.on(f.parent!))
          Padding(
            padding: EdgeInsets.only(left: f.parent == null ? 0 : 32),
            child: SwitchListTile(
              title: Text(f.title, style: TextStyle(fontSize: 18, color: c.text, fontWeight: FontWeight.w600)),
              subtitle: Text(f.about, style: TextStyle(fontSize: 15, color: c.heading)),
              value: s.switchOn(f),
              onChanged: (v) => s.set(f, v),
            ),
          ),
      head('Reading'),
      SwitchListTile(
        title: Text('Night', style: TextStyle(fontSize: 18, color: c.text)),
        subtitle: Text('Light text on a dark page.', style: TextStyle(color: c.heading)),
        value: s.night,
        onChanged: (v) => s.night = v,
      ),
      ListTile(
        title: Text('Text size', style: TextStyle(fontSize: 18, color: c.text)),
        subtitle: Slider(
          min: 14,
          max: 48,
          divisions: 17,
          value: s.textSize,
          label: s.textSize.round().toString(),
          onChanged: (v) => s.textSize = v,
        ),
        trailing: Text('${s.textSize.round()}', style: TextStyle(color: c.text, fontSize: 16)),
      ),
      if (s.on(Feature.shema)) ...[
        head('Shema'),
        ListTile(
          title: Text('Voice', style: TextStyle(fontSize: 18, color: c.text)),
          subtitle: Text(
            voices.isEmpty
                ? 'No voices yet. Copy a voice folder into rootword/shema.'
                : '${voice!.about}\n${voice.credit}',
            style: TextStyle(color: c.heading),
          ),
          trailing: voices.isEmpty
              ? null
              : DropdownButton<String>(
                  value: voice!.folder,
                  items: [for (final v in voices) DropdownMenuItem(value: v.folder, child: Text(v.name))],
                  onChanged: (v) => s.voice = v ?? '',
                ),
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 4),
          child: Wrap(spacing: 10, runSpacing: 10, children: [
            OutlinedButton.icon(
              icon: const Icon(Icons.record_voice_over),
              label: const Text('Add a voice from a folder\u2026'),
              onPressed: () => addVoice(context, zip: false),
            ),
            if (Platform.isMacOS)
              OutlinedButton.icon(
                icon: const Icon(Icons.folder_zip),
                label: const Text('Add a voice from a zip\u2026'),
                onPressed: () => addVoice(context, zip: true),
              ),
          ]),
        ),
        ListTile(
          title: Text('Stop reading after', style: TextStyle(fontSize: 18, color: c.text)),
          trailing: DropdownButton<int>(
            value: s.sleep,
            items: [
              for (var i = 0; i < sleepMinutes.length; i++)
                DropdownMenuItem(value: i, child: Text(sleepMinutes[i] == 0 ? 'Never' : '${sleepMinutes[i]} minutes')),
            ],
            onChanged: (v) => s.sleep = v ?? 0,
          ),
        ),
        if (s.on(Feature.lamplight))
          ListTile(
            title: Text('Lamplight colour', style: TextStyle(fontSize: 18, color: c.text)),
            subtitle: Text('Auto is dark green by day and orange at night.', style: TextStyle(color: c.heading)),
            trailing: DropdownButton<int>(
              value: s.lampColor,
              items: [
                for (var i = 0; i < lampColors.length; i++)
                  DropdownMenuItem(
                    value: i,
                    child: Row(children: [
                      Container(
                        width: 16,
                        height: 16,
                        margin: const EdgeInsets.only(right: 8),
                        decoration: BoxDecoration(shape: BoxShape.circle, color: c.lamp(i).$1),
                      ),
                      Text(lampColors[i].name),
                    ]),
                  ),
              ],
              onChanged: (v) => s.lampColor = v ?? 0,
            ),
          ),
      ],
      head('Bible data'),
      ListTile(
        title: Text(a.settings.packDir == null ? "Root Word's own folder" : 'Another folder',
            style: TextStyle(fontSize: 18, color: c.text)),
        subtitle: SelectableText('${a.pack?.root ?? ''}\nThe Bible, voices, bookmarks, notes and highlights are kept here.',
            style: TextStyle(color: c.heading)),
      ),
      Padding(
        padding: const EdgeInsets.symmetric(horizontal: 16),
        child: Wrap(spacing: 10, runSpacing: 10, children: [
          if (Platform.isMacOS && a.pack != null)
            OutlinedButton.icon(
              icon: const Icon(Icons.folder_open),
              label: const Text('Show in Finder'),
              onPressed: () => Process.run('/usr/bin/open', [a.pack!.root]),
            ),
          OutlinedButton(onPressed: () => SetupScreen.choose(context), child: const Text('Use another folder\u2026')),
          if (a.settings.packDir != null)
            OutlinedButton(onPressed: a.useOwnFolder, child: const Text("Use Root Word's own folder")),
        ]),
      ),
      head('About'),
      Padding(
        padding: const EdgeInsets.symmetric(horizontal: 16),
        child: Text(_about(a.pack?.root), style: TextStyle(fontSize: 15, height: 1.45, color: c.text)),
      ),
      const SizedBox(height: 40),
    ];
    return Scaffold(
      appBar: AppBar(title: const Text('Settings')),
      body: Center(
        child: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 860),
          child: ListView(padding: const EdgeInsets.symmetric(vertical: 8), children: rows),
        ),
      ),
    );
  }
}

String _about(String? root) {
  final b = StringBuffer('Root Word $appVersion (build $appBuild) for computers and phones. Free software under the GNU GPL, version 3: '
      'github.com/SorcerTek/Root-Word\n\n'
      'Fonts: Gentium Plus and Noto Serif Hebrew (SIL Open Font License).\n\n'
      'Seek by meaning and Branches: the sentence model bge-base-en-v1.5 by BAAI (MIT License).\n\n'
      'Branches: the Treasury of Scripture Knowledge (public domain).\n\n'
      'Waymarks. Places: Bible Geocoding Data by OpenBible.info (CC BY 4.0), matched here to the words of the KJV. Coasts, rivers and lakes: Natural Earth (public domain). Hills of the Holy Land: produced using Copernicus WorldDEM\u2122-90 \u00a9 DLR e.V. 2010-2014 and \u00a9 Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved. The organisations in charge of the Copernicus programme by law or by delegation do not incur any liability for any use of the Copernicus WorldDEM\u2122-90. Old maps: Atlas of the Historical Geography of the Holy Land, George Adam Smith and J. G. Bartholomew, 1915, scanned by the Internet Archive.\n\n');
  if (root != null) {
    for (final name in ['LICENSES.txt', 'seek/LICENSES.txt']) {
      final f = File('$root/$name');
      if (f.existsSync()) {
        try {
          b.write('${f.readAsStringSync().trim()}\n\n');
        } catch (_) {}
      }
    }
  }
  return b.toString().trim();
}


/// Add a Shema voice: an unzipped voice zip from the Root Word release (or the
/// zip itself, on a Mac), copied into the Bible data folder. Voices are made
/// elsewhere; this only copies them in.
Future<void> addVoice(BuildContext context, {required bool zip}) async {
  final a = AppScope.read(context);
  final pack = a.pack;
  if (pack == null) return;
  String? chosen;
  if (zip) {
    final r = await FilePicker.platform.pickFiles(dialogTitle: 'Choose a Shema voice zip', type: FileType.custom, allowedExtensions: ['zip']);
    final path = r?.files.single.path;
    if (path == null) return;
    chosen = path;
  } else {
    chosen = await FilePicker.platform.getDirectoryPath(dialogTitle: 'Choose the voice folder (or the unzipped voice zip)');
    if (chosen == null) return;
  }
  if (!context.mounted) return;
  final count = ValueNotifier<int>(0);
  showDialog(
    context: context,
    barrierDismissible: false,
    builder: (_) => AlertDialog(
      title: const Text('Adding the voice'),
      content: ValueListenableBuilder<int>(
        valueListenable: count,
        builder: (_, n, __) => Text(zip && n == 0 ? 'Unzipping\u2026 (this can take a few minutes)' : '$n files copied\u2026'),
      ),
    ),
  );
  String message;
  try {
    var from = chosen;
    if (zip) {
      final tmp = await unzipToTemp(chosen);
      if (tmp == null) throw 'could not unzip it';
      from = tmp;
    }
    final voices = findVoices(from);
    if (voices.isEmpty) {
      message = 'No voice found there. Choose a voice folder, or the folder a voice zip unzipped to.';
    } else {
      final names = await addVoices(pack.root, voices, progress: (n) => count.value = n);
      message = 'Added ${names.join(', ')}.';
    }
    if (zip) Directory(from).deleteSync(recursive: true);
  } catch (e) {
    message = 'Could not add the voice: $e';
  }
  if (!context.mounted) return;
  Navigator.of(context, rootNavigator: true).pop();
  ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(message)));
  a.settings.voice = a.settings.voice; // redraw the voice list
}
