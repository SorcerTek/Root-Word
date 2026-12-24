# Features

## The reader

- **Books and chapters.** Tap **Books** to choose a book from the Old or New Testament, then a chapter. Use **‹ Prev** and **Next ›** to move between chapters, and slide your finger up and down to scroll.
- **Clear, printed-Bible layout.** The text is set in smooth Gentium Plus type. Verse numbers sit in a column down the left margin. Words the translators added are in *italics*, as in a printed KJV, and Psalm titles and the closing notes after Paul's letters are shown too.
- **Text size.** Tap **A−** and **A+** to choose from six text sizes.
- **Night mode.** Tap **Night** for light text on a dark background, and **Day** to go back.
- **One verse per line.** Each verse starts on its own line, like a printed Bible. Turn this off in Settings if you prefer the text in paragraphs.
- **Red letters.** The words of Jesus are shown in red. This can be turned off in Settings.
- **Remembers your place.** Root Word remembers the chapter you were reading, how far down you had scrolled, your text size and night mode, even after it is switched off.
- **Landscape.** Settings > Screen: Portrait, Landscape, or Auto (landscape while the Tab5 Keyboard is attached).

## Press and hold a verse

Press and hold any verse to open the **verse page**. At the top is the verse's reference in large type ("John 3:16"), with how to say it aloud ("John, chapter 3, verse 16"), so you can read it out to someone and they can find it. Below it:

- **Bookmark** (or **Remove bookmark**): a red ribbon by the verse number. Your bookmarks are listed under **Bookmarks** on the Books page.
- **Write a note** (or **Read or edit note** and **Delete note**): see Notes below.
- **Highlight**: colour the verse yellow, green, blue or pink, like a highlighter in a paper Bible. **None** takes the colour off.
- **Branches** (from 1.1.1): see where the Bible tells the same story or says the same thing. See Branches below.
- **The map** (from 1.2.2): shows a place the verse names. See Waymarks below.
- **Close** (or **‹ Back**) goes back to the reader.

Each choice shows a short message in the reader when it is done ("Bookmark added: John 3:16").

## Branches

Press and hold a verse and tap **Branches**.

- **The same story or meaning** comes first: up to eight passages that go with the verse as a whole, best first. Mark 2:4 (the man let down through the roof) leads to Luke 5:19 and Matthew 9:2. A computer chose these, so some fit more loosely than others.
- Below are links from **single words** of the verse, from the Treasury of Scripture Knowledge, with the other readings in the KJV margin.
- Tap a passage to read it, or **Branch ›** to see that verse's own branches. **‹ Back** retraces your steps.

More about it: [Branches](Branches.md). It needs `branches.txt`, `branches.idx`, `related.txt` and `related.idx` in the card's `rootword` folder.

## Waymarks

The places the Bible names, on a map (from 1.2.2).

- Press and hold a **place name** and tap its **map** button on the verse page. Hold another word of the verse and the page offers up to three of the places the verse names.
- **Maps** on the Books page opens the map to look around. Drag to move, pinch or tap **+** and **−** to zoom. The Holy Land is sharp down to single towns.
- Tap a place to see its name today and how sure its site is, then tap **verses** to list every verse that names it. A hollow dot means scholars do not agree on the site.
- **Old maps** has sixteen maps from an atlas of 1915, like those in the back of a Bible.

More about it: [Waymarks](Waymarks.md). It needs `places.txt`, `places.idx`, `placewords.txt`, `placewords.idx`, `waymarks.map`, `atlas.map` and `atlas.txt` in the card's `rootword` folder.

## Notes

Write your own notes on any verse. A verse with a note has a **blue ribbon** by its number (bookmarks are red); tap the ribbon or the verse number to read or change the note.

- Type with the on-screen keyboard (Shift gives capitals and punctuation, Return starts a new line) or the Tab5 Keyboard (the arrow keys move the cursor). Tap in the note to move the cursor.
- **‹ Done** saves the note. A note left empty is deleted.
- **Notes** on the Books page lists every note in Bible order. Tap a note to open its verse, or **Edit** to change it.
- Notes are kept in `rootword/notes.txt` on the SD card, as plain text: each note starts with a line such as `== John 3:16`. You can read, print or back them up on a computer, and they stay when Root Word is updated.

## Study

**Study** on the Books page helps you go deeper.

**Practice**

- **Chapter and Verse**: a verse is shown, and you find its book, then its chapter, then its verse, from four choices each. A wrong choice gives a gentle hint ("it is in the New Testament", "it is a later chapter"). When you find it, you see how to say the reference aloud, and **Open it** takes you there. The verses come from your bookmarks, notes and highlights, and from the Daily Bread list.
- **Books in Order**: which book comes next? Learn the order of the 66 books and the groups they belong to (the Law, history, poetry and wisdom, the prophets, the Gospels, the letters).

**Ways to study** (guides you can read, each with a passage to try it on, and **Start a note** with the method's headings ready to fill in):

- Chapter and Verse: how a reference works and how to tell someone where to read
- SOAP: Scripture, Observation, Application, Prayer
- Observe, Interpret, Apply (inductive study)
- Read a Whole Book
- Word Study (with Wellspring)
- Scripture with Scripture (with Seek)
- Listen and Follow (with Shema and Lamplight)
- Hide It in Your Heart (learning verses by heart)

The guides are plain text files in `rootword/study` on the SD card. You can change them or add your own; see the top of any guide file for the format.

## Wellspring: Greek and Hebrew word study

Tap any word in the reader to see the word behind it in the original language: the Greek of the New Testament (Textus Receptus) or the Hebrew of the Old Testament (Leningrad Codex). For each word you see:

- the Greek or Hebrew word itself (Hebrew with its vowel points, right to left),
- how to say it,
- what it means in that verse,
- its grammar spelled out in plain words,
- its entry in Strong's dictionary.

When you go back, the word you tapped stays highlighted so you do not lose your place.

## Seek

**Seek** on the Books page finds a passage from what you remember of it, in your own words: "the man swallowed by a fish", "love is patient". Or type a reference such as `John 3:16`, `1 Cor 13` or `Ps 23:1-3` to go straight there.

## Shema: the Bible read aloud

Tap **Listen** to hear the chapter read aloud from the verse at the top of the screen. Shema goes on to the next chapter by itself. **Lamplight** lights each word as it is read, in a colour you choose. Settings also has the volume and a sleep timer.

Nevaeh and Danny are on the [1.1.1 release](https://github.com/SorcerTek/Root-Word/releases/tag/v1.1.1), the others on the [0.9.1 release](https://github.com/SorcerTek/Root-Word/releases/tag/v0.9.1).

There are six voices, three men and three women. Choose one in Settings > Voice:

| Voice | What it sounds like |
| --- | --- |
| Bella | A young American woman, clear and gentle |
| George | A deep, warm British man |
| Lewis | A warm British man |
| Ruby | A young Scottish woman, soft and clear |
| Nevaeh | A young American woman, warm and soft |
| Danny | An Irish man, warm and unhurried |

Each voice is a folder in `rootword/shema` on the SD card. They are downloaded from the release as an Old Testament zip and a New Testament zip; copy over only the voices you want. Every voice has word timings for Lamplight.

## Daily Bread

Each time Root Word starts, a verse is drawn at random and shown on a coloured card above the chapter. Tap the card to open that verse, or tap **×** to put it away. See [Daily Bread](Daily-Bread.md) for the full story.

## Settings

Tap **Books**, then **Settings** at the top right, to turn each feature on or off. A feature that is off loads nothing, so it uses no memory. Your choices are remembered.

| Switch | What it does |
| --- | --- |
| Wellspring | Tap a word to see the Greek or Hebrew behind it. |
| Hebrew vowel points | Show the vowel marks on Hebrew letters (under Wellspring). |
| Daily Bread | A verse drawn at random each time Root Word starts. |
| Any verse in the Bible | Draw from the whole Bible instead of `dailybread.txt` (under Daily Bread). |
| Shema | Hear the chapter read aloud, with Voice, Volume and Sleep timer under it. |
| Lamplight | Light each word as it is read, with its colour (under Shema). |
| Seek | Find a passage in your own words. |
| Go to a verse | Type a reference in Seek (under Seek). |
| One verse per line | Start each verse on a new line, numbers in the margin. |
| Red letters | Show the words of Jesus in red. |
| Startup animation | Play the animation and show the logo at startup. |
| Dim when idle | Dim the screen after 3 minutes without a touch. |
| Bookmarks | Press and hold a verse, then tap Bookmark. |
| Notes | Write notes on verses. |
| Highlights | Colour a verse. |
| Branches | From a verse, the same story or meaning elsewhere in the Bible. |
| Waymarks | The places the Bible names, on a map. |
| Study | The Study page: guides and practice. |
| Tab5 keyboard | Use the M5Stack Tab5 Keyboard. |

Under **More** are Brightness, Screen and **About Root Word**.

## About page

**Settings > About Root Word** shows the version number, how much memory is free, the screen and keyboard, and the credits for the Bible text, word data, fonts and voices.
