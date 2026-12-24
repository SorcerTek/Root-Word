# Changelog

Root Word uses semantic versioning (MAJOR.MINOR.PATCH). The version is set in
one place, `custom_version` in `firmware/platformio.ini`.

## 1.2.2

- **Waymarks** (new switch, on by default): the places the Bible names, on a map. Press and hold a place name and tap its map button (on a computer, click the name and choose Waymarks), or open **Maps** from the Books page (on a computer, the top bar). Zoom from the whole Bible world down to single towns in the Holy Land. Tap a place for its name today, how sure its site is, and every verse that names it. 4,993 verses name at least one place.
- **Old maps**: sixteen maps from George Adam Smith's atlas of 1915, from Egypt and Sinai to Paul's travels, with plans of Jerusalem.
- On a computer, **Find a place** looks for a place by name.
- Needs seven new files on the SD card, in `rootword`: `places.txt`, `places.idx`, `placewords.txt`, `placewords.idx`, `waymarks.map`, `atlas.map` and `atlas.txt` (about 60 MB).
- (1.2.0 and 1.2.1 were test versions.)

## 1.1.1

- **Branches** (new switch, on by default): from any verse, see where the Bible tells the same story or says the same thing. Press and hold a verse and tap **Branches** (on a computer, click a word and choose Branches). Tap a passage to read it, or **Branch** to follow on from it; Back retraces the steps.
  - **The same story or meaning** comes first: up to eight passages that go with the verse as a whole, best first. The man let down through the roof (Mark 2:4) leads to Luke 5:19 and Matthew 9:2. They were worked out ahead of time from the Treasury of Scripture Knowledge's links and from how close the verses, and the verses around them, are in meaning (`tools/make_related.py`), so the Tab5 and the computer show the same ones. Of 110 known pairs used to tune it, 107 are listed.
  - **Word by word** follows: links from single words of the verse (Treasury of Scripture Knowledge, public domain), with the other readings in the KJV margin.
- Needs four new files on the SD card, in `rootword`: `branches.txt`, `branches.idx`, `related.txt` and `related.idx`.
- (1.1.0 was a test version with the word links only.)

## 1.0.1

- **Seek finds the right passage more often**, especially for questions in everyday words. It skips asking words ("where in the bible does it talk about"), maps everyday words to the King James words ("bragging", "anonymously", "worry", "rooster"), and ranks higher the verses that hold more of the question. On 90 test questions kept aside for checking, the right passage now comes first 85% of the time (was 70%). The test questions are in `tools/seek_eval/`.
- No new SD card files are needed.
- **Root Word for computers** (new, `app/`): a Flutter app, first for the Mac, with the same Bible data, Wellspring, Shema voices, Seek, Daily Bread, bookmarks, notes, highlights and Study. Its Seek can also search **by meaning** with a small sentence model (bge-base-en-v1.5, MIT License), so a description such as "giving without bragging about it" finds Matthew 6:1-4.

## 1.0.0

Root Word 1.0: a complete offline study Bible for the M5Stack Tab5, with six Shema voices.

- **Six voices**, three men and three women, each with word timings for Lamplight: Bella, George, Lewis, Ruby, and new **Nevaeh** (a young American woman, warm and soft) and **Danny** (an Irish man who reads at an unhurried, storytelling pace). Each voice is downloaded as an Old Testament zip and a New Testament zip.
- Shema now stops with a short message if a chapter gives no sound at all, instead of going on to the next chapter.
- The SD card pack includes the Promise Box picture for the Daily Bread card.
- (Test versions 0.9.2 to 0.9.4 tried a Reading speed setting. It was taken out again, because a voice stretched in time began to sound doubled; Danny was made slower at the source instead.)

## 0.9.1

- Highlight colours: by day a little stronger (less pastel); at night true to their names (gold yellow, medium green, lighter blue, rose pink, instead of olive, hunter green, dark blue and violet), and the text on a highlighted verse turns dark at night, like ink under a real highlighter.

## 0.9.0

- **Press and hold a verse** now opens the verse page instead of bookmarking straight away. It shows the reference in large type ("John 3:16") with how to say it aloud ("John, chapter 3, verse 16"), the verse, and: **Bookmark** (first and largest), **Write a note**, **Highlight** and **Close**.
- **Notes** (new switch, on by default): write a note on any verse with the on-screen keyboard (Shift for capitals and punctuation, Return for a new line, tap to move the cursor) or the Tab5 Keyboard (arrows move the cursor). A verse with a note gets a **blue ribbon** (bookmarks stay red); tap the ribbon or the verse number to read the note. **Notes** on the Books page lists them in Bible order. Kept in `rootword/notes.txt`, plain text that can be read and edited on a computer.
- **Highlights** (new switch): colour a verse yellow, green, blue or pink, with soft colours by day and by night. Kept in `rootword/highlights.txt`.
- **Study** (new switch, on the Books page):
  - **Chapter and Verse** practice: a verse is shown; find its book, chapter and verse from four choices each, with gentle hints, then see how to say the reference and open it. Uses your bookmarks, notes and highlights and the Daily Bread verses.
  - **Books in Order** practice: which book comes next? Learn the order of the books and the groups they belong to.
  - **Ways to study**: eight guides from `rootword/study/` on the card (Chapter and Verse, SOAP, Observe/Interpret/Apply, Read a Whole Book, Word Study, Scripture with Scripture, Listen and Follow, Hide It in Your Heart). Each has a passage to **Read** and **Start a note** with the method's headings. The guides are plain text and can be changed or added to.
- The Books page has a bottom bar with **Seek**, **Bookmarks**, **Notes** and **Study** (whichever are switched on); **Settings** stays at the top right.
- New Shema voices: **Lewis** and **Ruby** (on the card now) and **Nevaeh** (still rendering), for six in all (three men, three women). No firmware change was needed: voices are found from the card's folders.
- Docs: Features, SD Card Setup and Credits updated for Shema, the voices, notes, highlights and Study.

## 0.8.1

- **Landscape mode**: Settings > Screen (under More): **Portrait**, **Landscape**, or **Auto** (landscape while the Tab5 keyboard is attached, portrait without it). Changing it restarts Root Word, which comes back to the same place without the startup animation. In Auto, plugging the keyboard in or out turns the screen the same way.
- **Back to portrait**: keep a finger on the screen while Root Word starts, and it starts in portrait with the setting back on Portrait.
- In landscape the text stays in a centred column (at most 900 pixels wide) so lines are easy to read; the book list has 8 columns and the chapter list 10; Settings, About and Wellspring pages keep the same column; Seek shows the results on the left and a smaller on-screen keyboard on the right.
- Landscape scrolls as smoothly as portrait: the fast screen copy turns the rows by 90 degrees with the P4's picture processor on their way to the screen.
- The About page shows the screen's orientation.
- (0.8.0 was a test build: its landscape was upside down and scrolled slowly.)

## 0.7.9

- **Tab5 keyboard** (new switch, on by default): the M5Stack Tab5 Keyboard (A164) on Ext.Port1 works with Root Word. It can be plugged in or out at any time.
  - Seek: type your words or a reference; Enter seeks, Backspace deletes, Esc goes back.
  - Reader: Up and Down scroll, Page Up / Page Down (and Space) a screen at a time, Home and End go to the top and end of the chapter, Left and Right go to the previous and next chapter, Enter is Listen, / opens Seek, Esc opens the Books page.
  - Other pages: the arrows and page keys scroll, Esc (or Backspace) goes back.
  - A key wakes the screen when it has dimmed. The on-screen keyboard stays as it is.
  - The About page shows whether the keyboard is found.

## 0.7.8

- Fixed: the backspace key on the Seek keyboard (right of M) showed an empty box, because the fonts have no backspace symbol. It is now drawn: a left-pointing key shape with a cross.

## 0.7.7

- **Go to a verse** (new switch under Seek, on by default): type a reference in Seek and tap Seek to open it straight away: "John 3:16", "1 Cor 13", "Ps 23:1-3", "Jude 3", "Song of Songs 2:1". Book names can be written in full, shortened ("Gen", "Rev", "1 Thess") or in common short forms ("Mt", "Jn", "Psalm"); "First" or "II" work for numbered books. A chapter or verse that is not there gets a note ("John has 21 chapters."). Anything that is not a reference is sought as words, as before.
- The Seek keyboard has a row of digits and a ":" key while Go to a verse is on.
- Fixed: the **Bookmarks** and **Dim when idle** switches in Settings were swapped (each one turned the other feature on and off) since 0.7.3. If you had switched one of them off, check both again. The firmware now refuses to build if the switches are out of order.

## 0.7.6

- **USB drive mode is removed** (Settings > Copy files over USB). Copy files to the SD card with a card reader. The USB-C port is back to the chip's own USB serial port, which carries Root Word's log. The firmware file is about 75 KB smaller.
- The "More" heading in Settings now sits above Brightness, where it belongs.
- Code cleanup: unused helpers removed, no other changes.

## 0.7.5

- Fixed: the red bookmark ribbon never showed. The verse numbers were laid out without knowing which verse they belonged to, so the reader could not tell which ones were bookmarked.

## 0.7.4

- Bookmarks: holding a verse now answers at once, while your finger is still down: "Bookmark added: John 3:16" (or "Bookmark removed") shows over the bottom bar for 2 seconds. Before, the note was hidden behind the text. One hold changes it once.
- Bookmarked verses have a small red ribbon in the left margin, on the line of the verse number.

## 0.7.3

- **Sleep timer** for Shema (Settings, under Shema): Off, 15, 30, 60 or 120 minutes, or the end of the chapter. When the time is up the reading fades out over a few seconds and stops. While it runs, the Listen/Pause button shows the minutes left.
- **Brightness** in Settings (under More): − and + from 1 to 10, remembered. Level 1 is dim but never black.
- **Bookmarks** (new switch, on by default): in the reader, press and hold a verse to bookmark it; press and hold it again to remove the bookmark. A short note confirms it. **Bookmarks** on the Books page lists them, newest first, with the verse text: tap one to open it there, or × to remove it. They are kept on the SD card in `rootword/bookmarks.txt`, one "Book chapter:verse" per line, which you can also edit by hand.
- **Dim when idle** (new switch, on by default): after 3 minutes without a touch the screen dims; a touch wakes it (that touch is not taken as a tap). It stays bright while Shema reads.

## 0.7.2

- Fixed: in the reader, a lighter patch showed to the left of the battery symbol.

## 0.7.1

- **Battery**: the charge in percent and a battery symbol in the top bar (reader, Settings, Seek), with a bolt while charging, red at 15% and below. Read from the Tab5's battery voltage every 5 seconds, smoothed and turned into a percentage with a Li-ion curve, so the number does not jump about.
- Seek keyboard: taller keys, and a tap between two keys goes to the nearest one.

## 0.7.0

- **Seek**: find a passage from what you remember of it, in your own words: "the man swallowed by a fish", "Jesus said he is God", "Nephilim after the flood", "love is patient". Tap **Seek** on the Books page, type with the on-screen keyboard, tap Seek, and tap a result to open it. Up to 20 passages, neighbouring verses joined into one ("John 11:38-44"), each with its best verse.
- How it works, all on the Tab5 and offline: the question's words are matched against the verses (with modern words mapped to the KJV's: love/charity, armor/armour, you/thee), against the topics of Nave's Topical Bible and Torrey's Topical Textbook (as a whole and word by word), against the Hebrew and Greek words behind the text ("nephilim", "agape"), and against small word-meaning vectors. When you write "Jesus said...", his own words (the red letters) come first.
- The index goes on the SD card as `rootword/seek/` (about 9 MB), built by `tools/make_seek_index.py`; `tools/seek_query.py` runs the same search on a computer for testing. Seek can be switched off in Settings, and then uses no memory.
- New settings switch: Seek.

## 0.6.9

- **Daily Bread picture**: if `rootword/dailybread.png` is on the SD card (a small PNG, at most 96 pixels tall, transparent background), it is shown beside "Daily Bread" on the verse card. It is drawn on the card's colour, so it suits all six colours by day and by night. Without the file the card looks as before. The picture is only kept in memory while the card is shown.

## 0.6.8

- USB drive mode works with large cards. On a 128 GB card formatted with the Mac's default 32 KB clusters, the file table is about 15 MB; the Mac reads all of it before showing the drive and gives up after 20 seconds, which at USB 1.1 speed it never reached. Format big cards as FAT32 with **64 KB clusters** (half the table): `sudo newfs_msdos -F 32 -c 128 -v M5TAB5 /dev/rdiskNs1` on a Mac.
- The USB drive screen also shows transfer counts and the slowest transfer, or a "Stuck" line if a card transfer hangs. **Fast** switches multi-sector transfers off and on (on is normal; off is the old, slow way).
- Measured on a Tab5 with a 128 GB card: about 0.66 MB/s, up from 0.08-0.2 MB/s.

## 0.6.7

- **USB drive mode is faster**: the card is now read and written several sectors per command (SD multi-block transfers) in SPI mode too, instead of one 512-byte sector at a time, which made big copies crawl at 0.1-0.2 MB/s.
- The USB drive screen shows whether the computer is connected, how much has been read and written, and the current speed. A **Reconnect** button unplugs and replugs the drive in software, for when the computer doesn't see it.

## 0.6.6

- **Lamplight** is now easy to see: the word being read sits on a solid coloured box, drawn in a contrasting colour.
- **Lamplight color** in Settings (under Lamplight): Auto (orange at night, dark green by day), Orange, Yellow, Green, Dark green, Blue, Pink or Red. Tap to go through them; a sample word shows the colour. Remembered.
- The word you tapped for Wellspring is marked in the same colour.
- Word timings (`.tim`) for the whole KJV voice are made with `tools/make_shema_timings.py` (forced alignment with torchaudio's MMS aligner). Fixed in it: times ran up to 2% late towards the end of a chapter.

## 0.6.5

- **Volume** in Settings (under Shema): − and + from 1 to 10, heard straight away, also while reading; remembered. The speaker's gain is raised (as in Uniden Connect), so it is louder than before.
- **Headphones**: while Shema reads, plugging headphones into the 3.5 mm jack switches the speaker off, and unplugging switches it back on. The same voice goes to both ears, at the same volume setting.
- Fixed: no sound from Shema, only a faint hiss. The USB code moved the chip's serial/debug USB onto GPIO 26 and 27, which carry the Tab5's audio data and clock to the sound chip; those USB pins are now switched off.
- Fixed: the speaker is now started properly before reading (it used to start late, on its own).
- Fixed: tapping Listen restarted the Tab5. The MP3 decoder needs about 16 KB of stack and the reading task had 8 KB; it now has 32 KB.

## 0.6.0

- **Shema**: the chapter read aloud through the Tab5's speaker. Tap **Listen** in the reader's bottom bar to start at the verse at the top of the screen; the same button pauses and carries on. At the end of a chapter Shema goes on to the next one. Changing the chapter yourself stops it.
- **Lamplight** (switch under Shema): lights each word as it is read and keeps it in view (after a hand scroll, it waits a few seconds before following again). It needs the voice's word timings (`.tim` files); a voice without them still reads aloud.
- **Voices**: each voice is a folder in `rootword/shema/` on the SD card. Settings > Voice (under Shema) goes through the voices on the card; About shows each voice's credit.
- MP3 decoding by minimp3 (CC0). Shema uses no memory until Listen is tapped and frees it when stopped.

## 0.5.0

- **Daily Bread**: each time Root Word starts, a verse is drawn at random and shown on a card above the chapter, in one of six soft colours (after the "Daily Bread" loaf of verse cards). Tap the card to open that verse; tap × to put it away and go back to where you stopped reading.
- The verses come from `rootword/dailybread.txt` on the SD card: 382 hand-picked verses, one reference per line, which you can edit. Settings > "Any verse in the Bible" draws from the whole KJV instead. The same verse is not drawn twice in a row.
- New file on the SD card: `rootword/dailybread.txt` (in `sdcard-extra/`).

## 0.4.0

- **Wellspring**: tap a word in the reader to see the Greek or Hebrew word behind
  it, how to say it, what it means in that verse, its grammar spelled out, and its
  entry in Strong's dictionary. The tapped word stays highlighted when you go back.
- Hebrew is drawn with its vowel points, right to left. Each letter with its points
  is pre-drawn by a text shaper (`tools/make_wellspring_fonts.py`), because the
  screen's font engine cannot place points itself.
- **Settings** (Books > Settings): an on/off switch for every feature. A feature
  that is off loads nothing. Switches: Wellspring (its fonts, about 3.4 MB, are
  freed when off), Hebrew vowel points (shown only while Wellspring is on), one
  verse per line, red letters, startup animation.
- **About** page: version, free memory, SD card mode and the data credits that the
  licences ask for.
- The USB drive moved into Settings ("Copy files over USB"). After ejecting, the
  reader returns to where you were.
- New files on the SD card: `rootword/fonts/ws-30.vlw`, `ws-40.vlw`, `ws-64.vlw`,
  `hebrew.txt` and `OFL-NotoSerifHebrew.txt`.

## 0.3.13

- Fix: after the USB drive is ejected, the SD card's SPI pins are released so
  the fast SDMMC connection can be opened again (it showed "The SD card could not
  be opened again").
- The timing readout in the header is off by default (build with
  `-DROOTWORD_PERF_OVERLAY` to show it); timing still goes to the USB log.

## 0.3.12

- USB drive mode switches the SD card to SPI mode (as M5 Launcher uses), because
  writes over SDMMC fail on the Tab5's card slot even at 20 MHz. Reading goes back
  to fast 4-bit SDMMC after the drive is ejected.

## 0.3.11

- USB drive mode runs the SD card at 20 MHz instead of 40 MHz (writes failed at
  40 MHz on the Tab5); it goes back to 40 MHz when the drive is ejected.

## 0.3.10

- USB drive mode: if a multi-sector read or write fails, it is logged and
  retried one sector at a time (after three failures it stays one at a time).

## 0.3.9

- USB drive mode: Root Word briefly reconnects USB when you tap USB, so the
  computer notices the card straight away, even after an earlier eject.

## 0.3.8

- Scrolling: the text area is copied to the screen by the ESP32-P4's picture
  processor (PPA), which also does the byte swap, instead of the CPU (falls back
  to the CPU if the PPA is not available).
- USB drive mode reads and writes several SD sectors per request instead of one,
  so the drive appears and copies faster.

## 0.3.7

- Much faster scrolling: finished frames are copied straight into the screen's
  frame buffer (a word at a time) instead of one pixel at a time through M5GFX,
  which took about 60 ms per frame.
- The text area is kept as a ring buffer, so scrolling no longer moves 1.5 MB of
  already-drawn pixels every frame (about 16 ms).

## 0.3.6

- Fix: USB packets are now sized for full speed (64 bytes), so the computer
  accepts the Root Word serial port and drive.

## 0.3.5

- The USB-C port now shows up on a computer as "Root Word" as soon as Root Word
  starts, with a serial port carrying Root Word's log (scroll timing etc.).
- Scroll timing now breaks down each frame (shift, text, copy to screen).

## 0.3.4

- USB drive mode: tap **USB** on the book list and the SD card shows up as a
  drive on a computer connected to the USB-C port. Eject it on the computer and
  Root Word goes back to reading, with any new files picked up.
  (Experimental: runs at USB full speed, about 1 MB/s.)

## 0.3.3

- Scrolling frames are copied to the screen right after it finishes each
  refresh, to stop tearing and keep motion even (falls back to a 16 ms timer if
  the screen gives no refresh signal).
- Diagnostic: scroll timing is shown small in the header while scrolling.

## 0.3.2

- Scrolling is drawn at a steady ~60 frames a second.
- While scrolling, only the text area is sent to the display.
- Scroll timing is printed to the USB serial log (`[scroll] ...` lines) to help
  tune smoothness.

## 0.3.1

- Smoother scrolling: while you scroll, only the newly uncovered lines are drawn
  instead of the whole screen each frame.
- Text now follows your finger from the moment a drag starts (it used to lag by
  the first few pixels).
- The version number is shown under the boot logo.
- Builds are also saved as `dist/RootWord-<board>-v<version>.bin`.

## 0.3.0

- Verse numbers sit in a column along the left margin, one verse per line, like
  a printed Bible.
- Smoother boot animation (blended in-between frames).
