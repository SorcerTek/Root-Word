# SD Card Setup

Root Word keeps the whole Bible, the Greek and Hebrew word data, the dictionaries, the fonts and the startup pictures on a microSD card.

## The card

Use a microSD card formatted as **FAT32**. The data takes about 120 MB, so any card you are likely to have is big enough.

## The rootword folder

Everything Root Word reads sits in one folder named `rootword` at the **top level** of the card (not inside another folder). It comes from the Root Word data pack, which can also be built from the source with the scripts in the `tools` folder (see the README). Inside it you will find:

| What | Files | What it is for |
| --- | --- | --- |
| Bible text | `kjv.txt`, `kjv_tags.txt`, `books.tsv`, `chapters.bin`, `verseflags.bin`, `headings.txt` and their `.idx` files | The King James text, the word-by-word data (red letters, italics, Strong's numbers), books, chapters, paragraphs and Psalm titles |
| Greek and Hebrew | `orig.txt`, `orig.idx` | The original-language word behind each English word, for Wellspring |
| Dictionaries | `lex_greek.txt`, `lex_hebrew.txt` and their `.idx` files | Strong's Greek and Hebrew dictionaries |
| Branches | `branches.txt`, `related.txt` and their `.idx` files | Links from each verse to others that tell the same story or say the same thing (from 1.1.1) |
| Waymarks | `places.txt`, `placewords.txt` and their `.idx` files, `waymarks.map`, `atlas.map`, `atlas.txt` | The places the Bible names, the map and the old maps (from 1.2.2) |
| Fonts | the `fonts` folder | The smooth reading fonts, and the Greek and Hebrew fonts for Wellspring (`ws-30.vlw`, `ws-40.vlw`, `ws-64.vlw`, `hebrew.txt`) with their licences |
| Startup art | the `boot` folder | The startup animation frames and the logo |
| Credits | `LICENSES.txt` | The credits shown on the About page |
| Daily Bread | `dailybread.txt` | The verses Daily Bread draws from (see below) |
| Study | the `study` folder | The Ways to Study guides on the Study page (plain text, editable) |
| Seek | the `seek` folder | The index Seek searches |
| Shema | the `shema` folder | One folder per voice (`kokoro-bella`, `kokoro-george`, `kokoro-lewis`, `vctk-ruby`, `kokoro-nevaeh`, `vctk-danny`); copy only the voices you want. Each voice is about 2 GB, downloaded as an Old Testament zip and a New Testament zip that unzip into `rootword/shema/` |
| Your own | `bookmarks.txt`, `notes.txt`, `highlights.txt` | Written by Root Word as you bookmark, write notes and highlight. Plain text: you can read them, back them up or edit them on a computer |

### Fonts

If the `fonts` folder is missing, Root Word tells you so and offers to carry on with a plain built-in font until you copy the folder over. If the Wellspring fonts are missing, the reader still works, but word study cannot show Greek and Hebrew.

### Startup art

The `boot` folder holds the startup animation and logo. If it is missing, Root Word simply starts without it. You can also turn the animation off in Settings.

### dailybread.txt

`dailybread.txt` is in the SD card zip on the [Releases page](https://github.com/SorcerTek/Root-Word/releases), inside the `rootword` folder. It is a plain text file you can edit; see [Daily Bread](Daily-Bread.md).

## When something is missing

- **No card, or a card Root Word cannot read:** Root Word asks you to insert a FAT32 card with the `rootword` folder on it and restart.
- **No `rootword` folder:** Root Word asks you to copy it to the top of the card and restart.

## Adding files later

Turn the Tab5 off, put the SD card in your computer's card reader, copy the files, eject the card, and put it back in the Tab5.
