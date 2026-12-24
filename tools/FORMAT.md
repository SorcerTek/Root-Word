# Root Word data pack, format version 1

The pack is one folder, `rootword/`, at the root of the SD card. Every file is
either plain UTF-8 text or a little-endian table of `uint32` numbers, so the
firmware never has to load a big file into RAM. Reading any verse takes two
small reads: 8 bytes from an `.idx` file, then one line from the matching `.txt`.

Build it with `python build_datapack.py` and check it with
`python check_datapack.py rootword`.

## Verse numbers

Every verse has a global number from `0` (Genesis 1:1) to `31101`
(Revelation 22:21), in KJV order. All per-verse files use this number.

| File | What it holds |
|---|---|
| `books.tsv` | One line per book: `index, osis id, name, short name, OT/NT, first chapter, chapter count`. Lines starting with `#` are comments. |
| `chapters.bin` | `uint32[1190]`. Entry *c* is the global verse number of the first verse of chapter *c* (chapters are numbered 0 to 1188 across the whole Bible). The last entry is 31102, so `chapters[c+1] - chapters[c]` is the number of verses in chapter *c*. |
| `verseflags.bin` | One byte per verse. `0x01` = a new paragraph starts here. `0x02` = `headings.txt` has a heading before this verse. `0x04` = a closing note (colophon) follows this verse. |

To find John 3:16, look up John in `books.tsv` (first chapter 997), take
chapter `997 + 3 - 1`, read that entry of `chapters.bin`, and add `16 - 1`.

## Indexed text files

Each `X.txt` has a matching `X.idx` of `uint32[count + 1]` byte offsets. Line
*n* runs from `idx[n]` to `idx[n+1]` and ends in `\n`.

### `kjv.txt`: the Bible text, one verse per line

Plain text without markup, which also suits search and read-aloud. Words are
separated by single spaces. `LORD` and `GOD` (small capitals in print) are
already in upper case.

### `kjv_tags.txt`: word-by-word data, one verse per line

There is one entry per word of `kjv.txt`, in the same order and separated by
spaces, so word *k* of the verse matches entry *k*. Each entry is
`flags;strongs;links`:

* **flags**: `-` for none, or any of `i` (italic word that the translators
  supplied), `r` (words of Jesus, shown in red) and `d` (divine name, shown in
  small capitals).
* **strongs**: Strong's numbers separated by commas, e.g. `G3588,G2316`. This
  can be empty.
* **links**: 1-based positions of the Greek or Hebrew words in the same verse
  of `orig.txt` that this English word translates. This can be empty.

Example (John 3:16, "For God so loved"):
`r;G1063;2 r;G3588,G2316;4,5 r;G3779;1 r;G25;3`

### `orig.txt`: Greek (NT) or Hebrew (OT), one verse per line

Words are separated by tabs. Each word is `text|transliteration|strong|morphology|gloss`:

* Greek: `ἠγάπησεν|ēgapēsen|G25|V-AAI-3S|loved`
* Hebrew: `בָּרָא|bara'|H1254|HVqp3ms|he created`

Hebrew is stored in logical order (right to left on screen). It keeps the vowel
points but drops the cantillation marks, which most screen fonts can't draw.
The Old Testament uses KJV verse numbers, so in Malachi 4:1 the Hebrew 3:19
already sits under the English verse.

### `lex_greek.txt` / `lex_hebrew.txt`: Strong's dictionaries

Line *n* is Strong's number *n*. Line 0 and any unused numbers are empty.
Fields are `lemma|transliteration|pronunciation|definition|KJV renderings|derivation`.
Greek has 5624 entries and Hebrew has 8674. Greek entries have no pronunciation.

### `branches.txt`: Branches, one verse per line

The verses that speak of the same thing, from the Treasury of Scripture
Knowledge (made by `tools/make_branches.py`). Groups are separated by tabs; each
group is `words|note|verses`:

* **words**: the words of this verse that the links connect to, as the verse has
  them (`my shepherd`).
* **note**: the other reading printed in the KJV margin, if any (`or, righteousness.`).
* **verses**: global verse numbers and ranges, comma-separated (`16624-16626,16844`).

A verse the Treasury gives no links for has an empty line.

### `related.txt`: Branches for the whole verse, one verse per line

Up to eight passages that tell the same story or say the same thing, best first
(made by `tools/make_related.py`): global verse numbers and ranges,
comma-separated (`25126-25127,23410`). The line is empty if there are none.

## Other files

* `headings.txt`: `verse number<TAB>kind<TAB>text`, where kind is `psalm`
  (Psalm titles), `acrostic` (the ALEPH, BETH and other section titles in Psalm
  119) or `colophon` (closing notes after Paul's letters). There are 152 lines,
  small enough to scan.
* `manifest.txt`: format version, build date, counts, and the source URLs with
  their SHA-256 hashes.
* `LICENSES.txt`: credits that the About screen must show (CC BY 4.0 and
  CC BY-SA need attribution).

### `dailybread.txt`: Daily Bread verses

The verses Daily Bread draws from (the file is in `sdcard-extra/` in the repo;
copy it into `rootword/` on the card). One reference per line, as
`Book chapter:verse` or `Book chapter:verse-verse` (a range within one chapter),
for example `John 3:16` or `Proverbs 3:5-6`. Book names are as in `books.tsv`
(the name, short name or osis id); "Psalm" is also accepted. Lines starting with
`#` are notes. A line that cannot be read is skipped. The text comes from
`kjv.txt`.

## Size (format 1)

About 35 MB in total. `orig.txt` is the largest file at 20 MB, followed by
`kjv_tags.txt` at 8 MB and `kjv.txt` at 4 MB.

## Notes for the firmware

* **Fonts.** The UI needs three font subsets: Latin, Greek (polytonic, all
  precomposed in Unicode NFC) and Hebrew with vowel points.
* **Hebrew.** LVGL needs `LV_USE_BIDI` for right-to-left text. Its handling of
  Hebrew vowel points (combining marks) still has to be tested on the Tab5. If it
  looks wrong, the firmware can strip the points (U+05B0 to U+05C7) at display
  time.
* **Lamplight (read aloud).** The words of `kjv.txt` are the units that get
  highlighted, and `kjv_tags.txt` gives the matching style for each word.
* **Wellspring (word study).** When the reader taps word *k*, read
  `kjv_tags[k]`. Show each linked `orig.txt` word with its transliteration and
  gloss, and look up its Strong's number in the matching lexicon file.
