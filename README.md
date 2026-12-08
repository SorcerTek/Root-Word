# Root Word

Offline King James Bible study firmware for the **M5Stack Tab5** (ESP32-P4).
Read the KJV with Strong's numbers and look up the Greek and Hebrew words
behind the English, all from a microSD card, with no internet connection.

![Root Word logo](art/boot/Root%20Word%20Boot_Logo.jpeg)

Guides for using Root Word: [docs/](docs/README.md)

## Features

- King James Version (1769) with smooth, anti-aliased Gentium Plus text
- Verse numbers in a left-margin column, one verse per line, like a printed Bible
- Words of Jesus in red, translators' added words in italics, Psalm titles
- Six text sizes and a night mode
- Remembers where you stopped reading
- Animated boot screen
- **Wellspring**: tap any word to see the Greek (Textus Receptus) or Hebrew
  (Leningrad Codex) word behind it, with transliteration, meaning in that verse,
  grammar and its Strong's dictionary entry. Hebrew is shown with vowel points.
- **Daily Bread**: a verse drawn at random each time Root Word starts, on a
  coloured card above the chapter; tap it to open that verse. The verses come
  from `rootword/dailybread.txt` (382 hand-picked, editable), or from the whole
  Bible (Settings > Any verse in the Bible). Optional: a small picture beside
  the card's title, from `rootword/dailybread.png` (PNG, up to 96 px tall)
- **Seek**: find a passage from what you remember of it, in your own words
  (Seek on the Books page). Needs `rootword/seek/` (build it with
  `tools/make_seek_index.py`). **Go to a verse**: type a reference such as
  `John 3:16`, `1 Cor 13` or `Ps 23:1-3` in Seek to open it straight away
- **Shema**: the chapter read aloud (Listen in the bottom bar), going on to the
  next chapter by itself. **Lamplight** lights each word as it is read, in a colour you choose
  (Settings > Lamplight color). Voices
  are folders in `rootword/shema/` on the SD card; pick one in Settings > Voice
  (six voices: King James Audio, George, Lewis, Bella, Nevaeh, Ruby)
- **Press and hold a verse**: its reference in large type with how to say it
  aloud, and **Bookmark** (red ribbon), **Notes** (blue ribbon; tap it to read
  the note; kept in `rootword/notes.txt`) and **Highlights** (four colours,
  `rootword/highlights.txt`)
- **Study** (on the Books page): guides to ways of studying the Bible (SOAP,
  observe/interpret/apply, word study, and more) from `rootword/study/`, each
  with a passage to try and a note to start; **Chapter and Verse** practice
  (find a verse's book, chapter and verse) and **Books in Order**
- **Landscape** (Settings > Screen: Portrait, Landscape, or Auto with the
  Tab5 keyboard) and the **M5Stack Tab5 Keyboard** (typing in Seek, arrows and
  page keys to scroll, Esc to go back)
- **Settings**: every feature can be turned on or off; features that are off
  use no memory
- Files go onto the SD card with a card reader (USB drive mode was removed
  in 0.7.6)

## Layout

| Folder | What's in it |
| --- | --- |
| `firmware/` | PlatformIO project (Arduino + M5Unified) |
| `tools/` | Python scripts that build the SD card data, fonts and boot screen |
| `art/boot/` | Original boot animation, logo and storyboard |

## Build the firmware

```bash
cd firmware
pio run -e m5stack-tab5
```

The image is copied to `firmware/dist/RootWord-m5stack-tab5.bin` (and a copy
named with the version). Install it with M5 Launcher from the SD card.

Early Tab5 units have a pre-3.0 ESP32-P4 chip and use `m5stack-tab5`. If that
build will not start, use `m5stack-tab5-rev3`.

## Build the SD card

```bash
python tools/build_datapack.py --out sdcard
python tools/make_fonts.py --out sdcard
python tools/make_wellspring_fonts.py --pack sdcard/rootword --out sdcard/rootword
python tools/make_boot_assets.py art/boot --out sdcard
```

Copy `sdcard/rootword/` to the root of a FAT32 microSD card, and
`sdcard-extra/dailybread.txt` into its `rootword/` folder. The data format is
described in [tools/FORMAT.md](tools/FORMAT.md).

## Version

The version is set once, as `custom_version` in `firmware/platformio.ini`.
See [CHANGELOG.md](CHANGELOG.md).

## Credits

Bible text and word data come from the CrossWire Bible Society (KJV), STEPBible
by Tyndale House (Greek and Hebrew tagging, CC BY 4.0) and Open Scriptures
(Strong's dictionaries, CC BY-SA). Full credits are written to `LICENSES.txt`
in the SD card data. Fonts: Gentium Plus and Noto Serif Hebrew, SIL Open Font License.
Shema: MP3 decoding by minimp3 (CC0). KJV audio recording by AudioTreasure.com
(www.audiotreasure.com); the notice at the end of some chapters is kept as it is.
Voices Bella, George, Lewis and Nevaeh: Kokoro-82M by hexgrad (Apache 2.0). Voice Ruby:
Piper en_GB-vctk-medium p265, CSTR VCTK Corpus, University of Edinburgh (CC BY 4.0).
Seek: Nave's Topical Bible, R. A. Torrey's New Topical Textbook and the Treasury of
Scripture Knowledge (public domain, CrossWire SWORD modules); word meanings from model2vec
potion-retrieval-32M (MIT licence, Minish Lab). See `seek/LICENSES.txt` in the Seek index.

## Licence

Root Word's firmware and tools are free software under the GNU General Public
License, version 3 (see [LICENSE](LICENSE)): anyone may use, study, change and
share them, and copies and changed versions must stay under the same licence.
The documentation (`docs/`) and the Study guides (`sdcard-extra/study/`) are
under Creative Commons Attribution-ShareAlike 4.0 (CC BY-SA 4.0). The Bible
text, word data, fonts and voices keep their own licences, listed in Credits.
