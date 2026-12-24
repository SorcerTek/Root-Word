# Root Word

**Offline King James Bible study for the M5Stack Tab5 and the Mac.**

Root Word is a quiet, always-ready study Bible: free firmware for the M5Stack
Tab5 (ESP32-P4), and an app for the Mac. Everything is on the Tab5's microSD
card or inside the Mac app, with no internet, no accounts and no ads. It is made to help people read the Word of God closely
and reach a deeper understanding of it: the King James text, the Greek and
Hebrew words behind it, the Bible read aloud, your own notes, and guides to
good ways of studying.

![Root Word logo](art/boot/Root%20Word%20Boot_Logo.jpeg)

**Current version: 1.2.2**, for the M5Stack Tab5 and for the Mac. Download it from the
[Releases page](https://github.com/SorcerTek/Root-Word/releases).
Guides for using Root Word are in [docs/](docs/README.md).

## Features

- **The reader**: the King James Version (1769) in smooth Gentium Plus type,
  verse numbers in the margin like a printed Bible, the words of Jesus in red,
  the translators' added words in italics, Psalm titles, six text sizes, and a
  night mode. Root Word remembers where you stopped reading.
- **Wellspring**: tap any word to see the Greek (Textus Receptus) or Hebrew
  (Leningrad Codex, with vowel points) word behind it, how to say it, what it
  means in that verse, its grammar in plain words, and its Strong's entry.
- **Shema**: the chapter read aloud through the Tab5's speaker, going on to the
  next chapter by itself, with volume and a sleep timer. **Lamplight** lights
  each word as it is spoken, in a colour you choose.
- **Daily Bread**: a verse to think on each time Root Word starts, from 382
  hand-picked verses (an editable list) or from the whole Bible.
- **Seek**: find a passage from what you remember of it, in your own words
  ("the man swallowed by a fish"), or type a reference such as `John 3:16`,
  `1 Cor 13` or `Ps 23:1-3` to jump straight there.
- **Press and hold a verse**: its reference in large type with how to say it
  aloud ("John, chapter 3, verse 16"), and:
  - **Bookmarks** (red ribbon)
  - **Notes** (blue ribbon; write with the on-screen keyboard or the Tab5 Keyboard)
  - **Highlights** in yellow, green, blue or pink
  - **Branches** (from 1.1.1): other places that tell the same story or say the same thing
  - **Waymarks** (from 1.2.2): the places a verse names, on a map you can zoom, with old Bible maps from 1915
- **Study** (on the Books page):
  - **Chapter and Verse** practice: find a verse's book, chapter and verse, with gentle hints
  - **Books in Order**: learn the order of the 66 books and their groups
  - eight **Ways to Study** guides (SOAP, Observe/Interpret/Apply, Word Study,
    Scripture with Scripture and more), each with a passage to try and a note
    to start with the method's headings
- **Comfort**: brightness, dim when idle, a battery gauge, **landscape**
  (Portrait, Landscape, or Auto with the keyboard) and the **M5Stack Tab5
  Keyboard** (typing, arrows and page keys, Esc to go back).
- **Your choice**: every feature can be switched off in Settings, and a
  feature that is off uses no memory.
- Your bookmarks, notes and highlights are plain text files on the card that
  you can read, back up or edit on a computer.

## Hardware

- **M5Stack Tab5** (ESP32-P4). Use the `m5stack-tab5` build; the `rev3`
  build is for newer chips, if the first will not start.
- A **microSD card** formatted as **FAT32**, and a card reader for your computer.
  The Bible and word data take about 60 MB; each Shema voice is about 2 GB.
- Optional: the **M5Stack Tab5 Keyboard**.

## Install

Root Word is installed with **M5 Launcher** from the SD card.

> **Never flash Root Word over USB from a computer.** That would overwrite
> M5 Launcher. Files go onto the card with a card reader.

1. Download `rootword-sdcard-v1.2.2.zip` from the release, unzip it, and copy
   the `rootword` folder to the top of the FAT32 card.
2. Copy `RootWord-m5stack-tab5-v1.2.2.bin` into the card's `downloads` folder.
3. Eject the card, put it in the Tab5, open M5 Launcher and install Root Word.

To update, copy the new `.bin` into `downloads` (and any new card files the
release notes mention) and install it the same way. Your place, settings,
bookmarks, notes and highlights are kept. See
[Installing](docs/Installing.md) and [SD Card Setup](docs/SD-Card-Setup.md).

### On a Mac

Download `RootWord-Mac-v1.2.2.zip` from the release, unzip it, and drag **Root
Word** into Applications (macOS 12 or newer, Apple chip or Intel). The Bible is
inside the app. It is not from the App Store, so the first time your Mac may say
it can't check it: click Done, open System Settings > Privacy & Security, and
click **Open Anyway** next to Root Word. Voices are added in Settings > Add a
voice from a zip.

## Voices

Shema voices are separate downloads: Nevaeh and Danny are on the
[1.1.1 release](https://github.com/SorcerTek/Root-Word/releases/tag/v1.1.1),
the others on the [0.9.1 release](https://github.com/SorcerTek/Root-Word/releases/tag/v0.9.1).
Each is an Old Testament zip and a New Testament zip. On the Tab5, unzip them
and copy the `rootword` folder onto the card; it merges into `rootword/shema/`.
On a Mac, use Settings > Add a voice from a zip. Take only the voices you want,
and pick one in Settings > Voice.

| Voice | What it sounds like | Made with |
| --- | --- | --- |
| Nevaeh | a young American woman, warm and soft | Kokoro-82M (Apache 2.0) |
| Danny | an Irish man, warm and unhurried | Piper, VCTK (CC BY 4.0) |
| Bella | a young American woman, clear and gentle | Kokoro-82M (Apache 2.0) |
| George | a deep, warm British man | Kokoro-82M (Apache 2.0) |
| Lewis | a warm British man | Kokoro-82M (Apache 2.0) |
| Ruby | a young Scottish woman, soft and clear | Piper, VCTK (CC BY 4.0) |

Every voice has word timings for Lamplight.

## Build from source

### Layout

| Folder | What's in it |
| --- | --- |
| `firmware/` | PlatformIO project (Arduino + M5Unified) |
| `tools/` | Python scripts that build the SD card data, fonts and boot screen |
| `art/boot/` | Original boot animation, logo and storyboard |

### Build the firmware

```bash
cd firmware
pio run -e m5stack-tab5
```

The image is copied to `firmware/dist/RootWord-m5stack-tab5.bin` (and a copy
named with the version). Install it with M5 Launcher from the SD card.

The Tab5's ESP32-P4 uses `m5stack-tab5`. A `m5stack-tab5-rev3` build is also
defined for boards with a revision 3 chip, if the normal build will not start.

### Build the SD card

```bash
python tools/build_datapack.py --out sdcard
python tools/make_fonts.py --out sdcard
python tools/make_wellspring_fonts.py --pack sdcard/rootword --out sdcard/rootword
python tools/make_boot_assets.py art/boot --out sdcard
```

Copy `sdcard/rootword/` to the root of a FAT32 microSD card, and
`sdcard-extra/dailybread.txt` and `sdcard-extra/study/` into its `rootword/`
folder. Seek's index is built with `tools/make_seek_index.py`, and Shema voices
with `tools/render_shema_voice.py` and `tools/make_shema_timings.py`. The data format is
described in [tools/FORMAT.md](tools/FORMAT.md).

### Version

The version is set once, as `custom_version` in `firmware/platformio.ini`.
See [CHANGELOG.md](CHANGELOG.md).

## Credits

Bible text and word data come from the CrossWire Bible Society (KJV), STEPBible
by Tyndale House (Greek and Hebrew tagging, CC BY 4.0) and Open Scriptures
(Strong's dictionaries, CC BY-SA). Full credits are written to `LICENSES.txt`
in the SD card data, and in [docs/Credits.md](docs/Credits.md). Fonts: Gentium Plus and Noto Serif Hebrew, SIL Open Font License.
Shema: MP3 decoding by minimp3 (CC0). Voices Bella, George, Lewis and Nevaeh:
Kokoro-82M by hexgrad (Apache 2.0). Voices Ruby and Danny: Piper en_GB-vctk-medium
(speakers p265 and p298), CSTR VCTK Corpus, University of Edinburgh (CC BY 4.0).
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
