// Root Word - shown only if the Bible data could not be set up: try again, or choose a rootword folder.
import 'package:file_picker/file_picker.dart';
import 'package:flutter/material.dart';

import '../main.dart';
import '../theme.dart';

class SetupScreen extends StatelessWidget {
  const SetupScreen({super.key});

  static Future<void> choose(BuildContext context) async {
    final app = AppScope.read(context);
    final dir = await FilePicker.platform.getDirectoryPath(dialogTitle: 'Choose the rootword folder');
    if (dir != null) await app.openPack(dir);
  }

  @override
  Widget build(BuildContext context) {
    final app = AppScope.of(context);
    final c = RwColors.of(app.settings.night);
    return Scaffold(
      body: Center(
        child: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 620),
          child: Padding(
            padding: const EdgeInsets.all(32),
            child: Column(
              mainAxisSize: MainAxisSize.min,
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('Welcome to Root Word', style: TextStyle(fontSize: 34, fontWeight: FontWeight.bold, color: c.verseNum)),
                const SizedBox(height: 20),
                Text(
                  'Root Word could not set up its Bible data. You can try again, or choose a rootword folder '
                  '(from the Root Word downloads on GitHub).',
                  style: TextStyle(fontSize: 19, height: 1.45, color: c.text),
                ),
                if (app.packError != null) ...[
                  const SizedBox(height: 20),
                  Text(app.packError!, style: TextStyle(fontSize: 17, color: c.red)),
                ],
                const SizedBox(height: 28),
                if (app.loading)
                  const CircularProgressIndicator()
                else
                  FilledButton.icon(
                    onPressed: () => choose(context),
                    icon: const Icon(Icons.folder_open),
                    label: const Padding(
                      padding: EdgeInsets.symmetric(vertical: 12, horizontal: 6),
                      child: Text('Choose the rootword folder', style: TextStyle(fontSize: 18)),
                    ),
                  ),
                const SizedBox(height: 12),
                TextButton(onPressed: app.openSaved, child: const Text('Try again')),
              ],
            ),
          ),
        ),
      ),
    );
  }
}
