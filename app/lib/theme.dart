// Root Word - colours (as in firmware/src/ui.h).
import 'package:flutter/material.dart';

import 'settings.dart';
import 'userdata.dart';

Color rgb(int v) => Color(0xFF000000 | v);

class RwColors {
  final Color bg, text, italic, red, verseNum, heading, bar, barText, button, buttonText, line;
  final bool night;
  const RwColors(this.night, this.bg, this.text, this.italic, this.red, this.verseNum, this.heading, this.bar,
      this.barText, this.button, this.buttonText, this.line);

  static const day = RwColors(false, Color(0xFFFBF8F1), Color(0xFF232323), Color(0xFF4A4A4A), Color(0xFFB3261E),
      Color(0xFFA0522D), Color(0xFF6B5E4B), Color(0xFFEFE6D3), Color(0xFF3A3226), Color(0xFFFFFFFF),
      Color(0xFF3A3226), Color(0xFFD8CDB6));
  static const dark = RwColors(true, Color(0xFF121212), Color(0xFFDCDCDC), Color(0xFFB5B5B5), Color(0xFFEF7B73),
      Color(0xFFD4A373), Color(0xFFA89F91), Color(0xFF1E1E1E), Color(0xFFE0D6C2), Color(0xFF2C2C2C),
      Color(0xFFE0D6C2), Color(0xFF333333));

  static RwColors of(bool night) => night ? dark : day;

  /// The note ribbon (the bookmark ribbon is [red]).
  Color get noteRibbon => night ? const Color(0xFF6FA0E8) : const Color(0xFF2F6FD6);

  Color? highlight(int i) {
    if (i <= 0 || i >= highlightColors.length) return null;
    return rgb(night ? highlightColors[i].night : highlightColors[i].day);
  }

  /// Text on a highlighted verse at night (dark ink, like under a real highlighter).
  static const hlNightText = Color(0xFF161616), hlNightItalic = Color(0xFF383838), hlNightRed = Color(0xFF9E1B14);

  (Color, Color) lamp(int i) {
    final c = (i <= 0 || i >= lampColors.length) ? lampColors[night ? 1 : 4] : lampColors[i];
    return (rgb(c.fill), rgb(c.text));
  }
}

const bodyFont = 'Gentium';
const hebrewFont = 'NotoSerifHebrew';

ThemeData buildTheme(RwColors c) {
  final base = c.night ? ThemeData.dark(useMaterial3: true) : ThemeData.light(useMaterial3: true);
  final scheme = ColorScheme.fromSeed(
    seedColor: c.verseNum,
    brightness: c.night ? Brightness.dark : Brightness.light,
    surface: c.bg,
  );
  return base.copyWith(
    colorScheme: scheme,
    scaffoldBackgroundColor: c.bg,
    appBarTheme: AppBarTheme(backgroundColor: c.bar, foregroundColor: c.barText, elevation: 0, centerTitle: true),
    dividerColor: c.line,
    textTheme: base.textTheme.apply(fontFamily: bodyFont, bodyColor: c.text, displayColor: c.text),
    // Pages glide in and out.
    pageTransitionsTheme: const PageTransitionsTheme(builders: {
      TargetPlatform.macOS: FadeForwardsPageTransitionsBuilder(),
      TargetPlatform.windows: FadeForwardsPageTransitionsBuilder(),
      TargetPlatform.linux: FadeForwardsPageTransitionsBuilder(),
      TargetPlatform.android: FadeForwardsPageTransitionsBuilder(),
    }),
    popupMenuTheme: PopupMenuThemeData(
      color: c.bg,
      surfaceTintColor: Colors.transparent,
      elevation: 10,
      shadowColor: Colors.black.withValues(alpha: 0.35),
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(14), side: BorderSide(color: c.line)),
    ),
    tooltipTheme: TooltipThemeData(
      waitDuration: const Duration(milliseconds: 400),
      decoration: BoxDecoration(color: c.barText.withValues(alpha: 0.92), borderRadius: BorderRadius.circular(8)),
      textStyle: TextStyle(color: c.bg, fontSize: 13),
    ),
    snackBarTheme: SnackBarThemeData(
      behavior: SnackBarBehavior.floating,
      width: 420,
      backgroundColor: c.barText,
      contentTextStyle: TextStyle(color: c.bg, fontSize: 15),
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(12)),
    ),
    dialogTheme: DialogThemeData(
      backgroundColor: c.bg,
      surfaceTintColor: Colors.transparent,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(18)),
    ),
    bottomSheetTheme: BottomSheetThemeData(
      backgroundColor: c.bg,
      surfaceTintColor: Colors.transparent,
      showDragHandle: true,
      shape: const RoundedRectangleBorder(borderRadius: BorderRadius.vertical(top: Radius.circular(22))),
    ),
    scrollbarTheme: ScrollbarThemeData(
      thumbColor: WidgetStatePropertyAll(c.verseNum.withValues(alpha: 0.35)),
      radius: const Radius.circular(8),
      thickness: const WidgetStatePropertyAll(7),
    ),
    listTileTheme: ListTileThemeData(shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(10))),
  );
}
