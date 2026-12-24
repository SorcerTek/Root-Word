// Root Word - How to use: what each part of Root Word does and how to use it.
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';

import '../main.dart';
import '../theme.dart';

class _Topic {
  final String id, title, intro;
  final IconData icon;
  final List<(String, String)> steps; // heading, text
  const _Topic(this.id, this.icon, this.title, this.intro, this.steps);
}

bool get _mouse =>
    defaultTargetPlatform == TargetPlatform.macOS ||
    defaultTargetPlatform == TargetPlatform.windows ||
    defaultTargetPlatform == TargetPlatform.linux;

List<_Topic> _topics() {
  final click = _mouse ? 'Click' : 'Tap';
  final menu = _mouse
      ? 'Click any word (or right-click it). A small menu opens'
      : 'Press and hold a verse. The verse page opens';
  return [
    _Topic('wellspring', Icons.water_drop, 'Wellspring: the Greek and Hebrew',
        'The King James Bible was translated from Hebrew (the Old Testament) and Greek (the New Testament). '
            'Wellspring shows the original word behind any English word, so you can see what the writer actually said.',
        [
          (
            'How to open it',
            _mouse
                ? 'Move the mouse over the text: each word lights up and is underlined. Click a word, then choose '
                    '"Wellspring: the Greek behind ..." (or Hebrew) at the top of the menu.'
                : 'Tap any word in the chapter.'
          ),
          (
            'What you see',
            'The original word in large letters, how to say it, and its Strong\'s number (such as G25). '
                '"Here it means" gives its sense in this verse, and the line under it spells out its grammar '
                '(for example: verb, aorist active indicative, 3rd person singular).'
          ),
          (
            'The dictionary entry',
            'Below that is the word\'s entry in Strong\'s dictionary: its root meaning, every way the KJV translates it, '
                'and where the word comes from. Comparing how one Greek or Hebrew word is translated in different places '
                'often opens up a verse.'
          ),
          (
            'One English word, several original words',
            'Sometimes one English word stands for more than one Greek or Hebrew word (such as "the Word", which is '
                '"the" plus "logos"). Each one is shown in turn, with a line between them.'
          ),
          (
            'Words in italics',
            'Words printed in italics were added by the translators so the English reads well. There is no Greek or '
                'Hebrew word behind them, and Wellspring says so.'
          ),
          (
            'Hebrew vowel points',
            'Hebrew is shown with its vowel marks. If you find them hard to read, turn off "Hebrew vowel points" in Settings.'
          ),
          ('Try it', 'Open John 1 and look up "Word" in verse 1, then "loved" in John 3:16.'),
        ]),
    _Topic('reading', Icons.menu_book, 'Reading', 'Root Word opens where you left off.', [
      (
        'Moving around',
        'The arrows at the left and right of the top bar go to the previous and next chapter. $click the chapter name '
            'in the middle to choose a book and chapter.'
      ),
      ('Night and day', '$click Night in the top bar for light text on a dark page, and Day to go back.'),
      ('Text size', 'Change it in Settings${_mouse ? ', or with Command + and Command -' : ''}.'),
      ('Words of Jesus', 'They are in red. Turn this off in Settings if you prefer.'),
    ]),
    _Topic('verse', Icons.bookmark, 'Bookmarks, notes and highlights',
        'Keep the verses that speak to you, and write about them.', [
      ('Open the choices for a verse', '$menu with Bookmark, Note, the highlight colours and Copy.'),
      ('Bookmarks', 'A bookmarked verse gets a red ribbon. See them all under Bookmarks in the menu (⋮).'),
      ('Notes', 'A verse with a note gets a blue ribbon. $click Notes in the top bar to see and edit every note.'),
      ('Highlights', 'Pick yellow, green, blue or pink, like a highlighter. The crossed-out circle removes it.'),
    ]),
    _Topic('shema', Icons.record_voice_over, 'Shema: hear it read aloud',
        '"Faith cometh by hearing." Shema reads the chapter aloud, and Lamplight lights each word as it is read.', [
      ('Play and pause', '$click the round play button in the top bar. The square button stops.'),
      ('Start at a verse', '$menu, then choose "Read aloud from this verse".'),
      ('Voices', 'Choose a voice in Settings. To add one, use "Add a voice" in Settings with a voice from the Root Word '
          'downloads.'),
      ('Volume', 'Shema plays at your ${_mouse ? 'computer' : 'device'}\'s own volume.'),
      ('Stop after a while', 'Settings has a timer that stops reading after 15 to 60 minutes.'),
    ]),
    _Topic('branches', Icons.account_tree, 'Branches: verses that speak of the same thing',
        'Scripture explains scripture. Branches shows, for any verse, the other verses that speak of the same thing, '
            'so you can see how they tie together.',
        [
          (
            'How to open it',
            _mouse
                ? 'Click a word in the verse (or right-click it) and choose "Branches". The verse page has a Branches '
                    'button too.'
                : 'Press and hold a verse, then choose Branches.'
          ),
          (
            'The same story or meaning',
            'First come the passages that go with the verse as a whole, best first: the same story told in another book, '
                'or a verse that says the same thing. The man let down through the roof in Mark 2:4 leads to Luke 5:19 '
                'and Matthew 9:2, and "The LORD is my shepherd" leads to "I am the good shepherd" in John 10:11.'
          ),
          (
            'Word by word',
            'Below that are links from single words of the verse, which are shown in bold at the top. In John 3:16, '
                '"gave" leads to Genesis 22:12 and Romans 8:32 (a father giving his son).'
          ),
          (
            'Read or follow on',
            '$click a verse to read it in its chapter. $click its branch button to see that verse\'s own branches, '
                'and follow a thread from verse to verse. The back arrow brings you back.'
          ),
          (
            'In the margin',
            'Some groups have a note "In the margin": the other reading the KJV translators printed beside the verse, '
                'such as "or, righteousness" for "alms" in Matthew 6:1.'
          ),
          (
            'Where the links come from',
            'The word links are from the Treasury of Scripture Knowledge, about 500,000 cross references gathered around '
                '1880 and free for everyone. The passages at the top were chosen by a computer from those links and from how '
                'close the verses are in meaning. Most fit well, but some will not, so read them as suggestions.'
          ),
        ]),
    _Topic('waymarks', Icons.map_outlined, 'Waymarks: the places on a map',
        '"Set thee up waymarks" (Jeremiah 31:21). See where the places in a verse are.', [
      (
        'From a verse',
        _mouse
            ? 'Click the name of a place, such as Capernaum in Mark 2:1, and choose Waymarks.'
            : 'Press and hold a verse. Its page has a button for each place it names, such as Capernaum in Mark 2:1.'
      ),
      ('Look around', '$click Maps in the top bar. Drag to move, and scroll or pinch to come closer. The land is '
          'sharpest in the Holy Land. "Find a place" looks for a place by name.'),
      ('A place and its verses', '$click a place on the map to see what it is called today and every verse that '
          'names it. $click a verse to read it.'),
      ('Places that are not certain', 'A hollow dot and a question mark mean that scholars do not agree. $click the '
          'place to see the other sites it may have been.'),
      ('Old maps', 'Sixteen maps from an atlas of 1915, like those in the back of a Bible: the times of the Judges, '
          'David, Christ and Paul, and Jerusalem through the ages.'),
    ]),
    _Topic('seek', Icons.search, 'Seek: find a passage',
        'Find a verse from what you remember of it, in your own words.', [
      ('Search', '$click Seek in the top bar and type what you remember, such as "the Lord is my shepherd" or '
          '"love is patient". $click a result to open it.'),
      ('Go straight to a verse', 'Type a reference, such as John 3:16, Ps 23 or 1 Cor 13:4-7.'),
      ('Seek by meaning', 'Seek also understands what you mean, not only the words you use. Describe a passage the way '
          'you would to a friend, such as "the man who climbed a tree to see Jesus" or "giving without bragging about it". '
          'You can turn this off in Settings.'),
    ]),
    _Topic('study', Icons.school, 'Study', 'Ways to study the Bible, and practice finding verses.', [
      ('Ways to study', 'Short guides such as SOAP and word study. Many have a button that opens the passage to try it on, '
          'and one that starts a note with the guide\'s headings.'),
      ('Chapter and Verse', 'A verse is shown; find its book, then its chapter, then its verse.'),
      ('Books in Order', 'Learn the 66 books in order: which one comes next?'),
    ]),
    _Topic('daily', Icons.wb_sunny, 'Daily Bread', 'A verse drawn at random each time Root Word starts.', [
      ('The card', 'It sits above the chapter. $click "Read the chapter" to read it in its place, the arrow for '
          'another verse, or the cross to close it.'),
      ('Change it', 'In Settings, Daily Bread can draw from the whole Bible instead, or be turned off.'),
    ]),
    if (_mouse)
      const _Topic('keys', Icons.keyboard, 'Keyboard shortcuts', 'For a Mac keyboard.', [
        ('Command ] and Command [', 'Next and previous chapter (Option and the arrow keys work too).'),
        ('Command F', 'Seek.'),
        ('Command B', 'Books.'),
        ('Command R', 'Read aloud, or pause.'),
        ('Command + and Command -', 'Bigger or smaller text.'),
        ('Command ,', 'Settings.'),
      ]),
  ];
}

class HelpScreen extends StatefulWidget {
  final String topic;
  const HelpScreen({super.key, this.topic = 'wellspring'});
  @override
  State<HelpScreen> createState() => _HelpScreenState();
}

class _HelpScreenState extends State<HelpScreen> {
  late String _topic = widget.topic;

  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final c = RwColors.of(a.settings.night);
    final topics = _topics();
    final t = topics.firstWhere((x) => x.id == _topic, orElse: () => topics.first);
    final size = a.settings.textSize;
    final wide = MediaQuery.sizeOf(context).width >= 820;

    final list = ListView(
      padding: const EdgeInsets.symmetric(vertical: 12),
      children: [
        for (final x in topics)
          ListTile(
            selected: x.id == t.id,
            selectedTileColor: c.bar,
            leading: Icon(x.icon, color: c.verseNum),
            title: Text(x.title, style: TextStyle(fontSize: 16, color: c.text, fontWeight: x.id == t.id ? FontWeight.bold : null)),
            onTap: () => setState(() => _topic = x.id),
          ),
      ],
    );

    final page = ListView(
      padding: const EdgeInsets.fromLTRB(32, 28, 32, 48),
      children: [
        Row(children: [
          Icon(t.icon, color: c.verseNum, size: 32),
          const SizedBox(width: 12),
          Expanded(
            child: Text(t.title,
                style: TextStyle(fontFamily: bodyFont, fontSize: size * 1.3, fontWeight: FontWeight.bold, color: c.verseNum)),
          ),
        ]),
        const SizedBox(height: 14),
        Text(t.intro, style: TextStyle(fontFamily: bodyFont, fontSize: size * 0.95, height: 1.5, color: c.text)),
        for (final (head, text) in t.steps) ...[
          const SizedBox(height: 22),
          Text(head, style: TextStyle(fontFamily: bodyFont, fontSize: size * 0.9, fontWeight: FontWeight.bold, color: c.heading)),
          const SizedBox(height: 6),
          Text(text, style: TextStyle(fontFamily: bodyFont, fontSize: size * 0.9, height: 1.5, color: c.text)),
        ],
      ],
    );

    return Scaffold(
      appBar: AppBar(title: const Text('How to use Root Word')),
      body: wide
          ? Row(children: [
              SizedBox(width: 300, child: list),
              VerticalDivider(width: 1, color: c.line),
              Expanded(child: Center(child: ConstrainedBox(constraints: const BoxConstraints(maxWidth: 760), child: page))),
            ])
          : Column(children: [Expanded(child: page), Divider(height: 1, color: c.line), SizedBox(height: 220, child: list)]),
    );
  }
}
