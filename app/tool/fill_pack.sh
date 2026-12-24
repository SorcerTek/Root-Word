#!/bin/sh
# Fill assets/pack with the Bible data that ships inside the app, from a
# rootword folder (an unzipped rootword-sdcard zip). Voices are not bundled.
#   tool/fill_pack.sh /path/to/rootword
set -e
src="$1"
[ -f "$src/books.tsv" ] || { echo "usage: $0 /path/to/rootword"; exit 1; }
cd "$(dirname "$0")/.."
rm -rf assets/pack && mkdir -p assets/pack/seek assets/pack/study
for f in LICENSES.txt manifest.txt books.tsv chapters.bin verseflags.bin headings.txt dailybread.txt \
         kjv.idx kjv.txt kjv_tags.idx kjv_tags.txt orig.idx orig.txt branches.idx branches.txt related.idx related.txt \
         lex_greek.idx lex_greek.txt lex_hebrew.idx lex_hebrew.txt; do
  cp "$src/$f" assets/pack/
done
cp "$src"/seek/* assets/pack/seek/
cp "$src"/study/*.txt assets/pack/study/
# Waymarks is read from the app itself, whichever data folder is in use.
mkdir -p assets/waymarks
for f in places.txt places.idx placewords.txt placewords.idx waymarks.map atlas.map atlas.txt; do
  cp "$src/$f" assets/waymarks/
done
du -sh assets/pack assets/waymarks
