// Root Word for Mac and Android.
// Copyright (C) 2026 SorcerTek. Licensed under the GNU GPL, version 3 (see LICENSE).
import 'package:flutter/material.dart';

import 'app_state.dart';
import 'screens/boot_screen.dart';
import 'screens/reader_screen.dart';
import 'screens/setup_screen.dart';
import 'settings.dart';
import 'theme.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  final settings = Settings();
  await settings.load();
  final app = AppState(settings);
  runApp(RootWordApp(app));
}

/// Gives every screen the shared [AppState].
class AppScope extends InheritedNotifier<AppState> {
  const AppScope({super.key, required AppState app, required super.child}) : super(notifier: app);
  static AppState of(BuildContext context) => context.dependOnInheritedWidgetOfExactType<AppScope>()!.notifier!;
  static AppState read(BuildContext context) => context.getInheritedWidgetOfExactType<AppScope>()!.notifier!;
}

class RootWordApp extends StatefulWidget {
  final AppState app;
  const RootWordApp(this.app, {super.key});
  @override
  State<RootWordApp> createState() => _RootWordAppState();
}

class _RootWordAppState extends State<RootWordApp> {
  bool _booted = false;
  late final Future<void> _opening;

  @override
  void initState() {
    super.initState();
    // Look for the rootword folder while the animation plays (after the first frame).
    _opening = Future(() => widget.app.pack == null ? widget.app.openSaved() : null);
  }

  @override
  Widget build(BuildContext context) {
    return AppScope(
      app: widget.app,
      child: ListenableBuilder(
        listenable: widget.app,
        builder: (context, _) {
          final colors = RwColors.of(widget.app.settings.night);
          Widget home;
          if (!_booted) {
            home = BootScreen(
              animate: widget.app.settings.on(Feature.bootAnimation),
              ready: _opening,
              onDone: () => setState(() => _booted = true),
            );
          } else if (widget.app.pack == null) {
            home = const SetupScreen();
          } else {
            home = const ReaderScreen();
          }
          return MaterialApp(
            title: 'Root Word',
            debugShowCheckedModeBanner: false,
            theme: buildTheme(colors),
            // The startup picture fades into the reader.
            home: AnimatedSwitcher(
              duration: const Duration(milliseconds: 700),
              switchInCurve: Curves.easeOut,
              switchOutCurve: Curves.easeIn,
              child: KeyedSubtree(key: ValueKey(home.runtimeType), child: home),
            ),
          );
        },
      ),
    );
  }
}
