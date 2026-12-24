// Root Word - settings, with a switch for every feature (as in
// firmware/src/features.cpp). Kept on this computer with shared_preferences.
import 'package:flutter/foundation.dart';
import 'package:shared_preferences/shared_preferences.dart';

enum Feature {
  wellspring('f_well', 'Wellspring', 'Tap a word to see the Greek or Hebrew behind it.', true),
  hebrewPoints('f_hpts', 'Hebrew vowel points', 'Show the vowel marks under and over Hebrew letters.', true,
      Feature.wellspring),
  dailyBread('f_bread', 'Daily Bread', 'A verse drawn at random each time Root Word starts, on a card above the chapter.',
      true),
  dailyWhole('f_bwhole', 'Any verse in the Bible',
      'Draw from the whole Bible instead of the hand-picked verses in dailybread.txt.', false, Feature.dailyBread),
  shema('f_shema', 'Shema', 'Hear the chapter read aloud. “Faith cometh by hearing.”', true),
  lamplight('f_lamp', 'Lamplight', 'Light each word as it is read.', true, Feature.shema),
  shemaNext('f_snext', 'Go on to the next chapter', 'When a chapter has been read, Shema reads the next one.', true,
      Feature.shema),
  seek('f_seek', 'Seek', 'Find a passage from what you remember of it, in your own words.', true),
  seekGoto('f_goto', 'Go to a verse', 'Type a reference in Seek, such as John 3:16 or Ps 23, to go straight there.',
      true, Feature.seek),
  seekMeaning('f_smean', 'Seek by meaning', 'Understand a question in everyday words, not only the KJV\'s own words, '
      'such as "giving without bragging about it".', true, Feature.seek),
  branches('f_branch', 'Branches', 'From any verse, see where the Bible tells the same story or says the same thing.', true),
  waymarks('f_way', 'Waymarks', 'See the places the Bible names on a map. “Set thee up waymarks.”', true),
  versePerLine('f_vpl', 'One verse per line', 'Start each verse on a new line, numbers in the margin.', true),
  redLetters('f_red', 'Red letters', 'Show the words of Jesus in red.', true),
  bootAnimation('f_boot', 'Startup animation', 'Play the animation and show the logo when Root Word starts.', true),
  bookmarks('f_bookmarks', 'Bookmarks', 'Right-click or press and hold a verse, then choose Bookmark (a red ribbon).',
      true),
  notes('f_notes', 'Notes', 'Write about a verse (a blue ribbon). Notes are kept in notes.txt in '
      'Root Word\'s data folder.', true),
  highlights('f_hl', 'Highlights', 'Colour a verse, like a highlighter in a paper Bible.', true),
  study('f_study', 'Study', 'Ways to study the Bible, and practice finding a verse by book, chapter and verse.', true);

  final String key, title, about;
  final bool defaultOn;
  final Feature? parent;
  const Feature(this.key, this.title, this.about, this.defaultOn, [this.parent]);
}

/// Lamplight colours (firmware/src/ui.h). Auto: orange at night, dark green by day.
class LampColor {
  final String name;
  final int fill, text;
  const LampColor(this.name, this.fill, this.text);
}

const lampColors = [
  LampColor('Auto', 0, 0),
  LampColor('Orange', 0xFF8C1A, 0x111111),
  LampColor('Yellow', 0xFFD84A, 0x111111),
  LampColor('Green', 0x4CC764, 0x111111),
  LampColor('Dark green', 0x1E6B2E, 0xFFFFFF),
  LampColor('Blue', 0x2F6FD6, 0xFFFFFF),
  LampColor('Pink', 0xF06FAE, 0x111111),
  LampColor('Red', 0xC62828, 0xFFFFFF),
];

const sleepMinutes = [0, 15, 30, 45, 60];

class Settings extends ChangeNotifier {
  late SharedPreferences _p;
  final Map<Feature, bool> _on = {};

  Future<void> load() async {
    _p = await SharedPreferences.getInstance();
    for (final f in Feature.values) {
      _on[f] = _p.getBool(f.key) ?? f.defaultOn;
    }
  }

  /// A feature is in use when its switch and its parent's switch are on.
  bool on(Feature f) => (_on[f] ?? f.defaultOn) && (f.parent == null || on(f.parent!));
  bool switchOn(Feature f) => _on[f] ?? f.defaultOn;

  void set(Feature f, bool value) {
    _on[f] = value;
    _p.setBool(f.key, value);
    notifyListeners();
  }

  /// A rootword folder chosen in Settings instead of the app's own (null: the app's own).
  String? get packDir => _p.getString('custom_pack');
  set packDir(String? v) {
    v == null ? _p.remove('custom_pack') : _p.setString('custom_pack', v);
    notifyListeners();
  }

  bool get night => _p.getBool('night') ?? false;
  set night(bool v) => _save('night', v);

  /// Reader text size in points.
  double get textSize => _p.getDouble('size') ?? 22;
  set textSize(double v) => _save('size', v.clamp(14, 48).toDouble());

  int get lampColor => _p.getInt('lamp') ?? 0;
  set lampColor(int v) => _save('lamp', v);

  String get voice => _p.getString('voice') ?? '';
  set voice(String v) => _save('voice', v);


  /// Shema sleep timer, an index into [sleepMinutes].
  int get sleep => _p.getInt('sleep') ?? 0;
  set sleep(int v) => _save('sleep', v % sleepMinutes.length);

  int get book => _p.getInt('book') ?? 42; // John
  int get chapter => _p.getInt('chapter') ?? 1;
  void setPlace(int book, int chapter) {
    _p.setInt('book', book);
    _p.setInt('chapter', chapter);
  }

  int get lastDaily => _p.getInt('db_last') ?? -1;
  set lastDaily(int v) => _p.setInt('db_last', v);

  void _save(String key, Object v) {
    if (v is bool) _p.setBool(key, v);
    if (v is int) _p.setInt(key, v);
    if (v is double) _p.setDouble(key, v);
    if (v is String) _p.setString(key, v);
    notifyListeners();
  }
}
