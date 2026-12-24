# Root Word for Mac (and Android)

The Root Word reader as a computer and phone app, written in Flutter so one
codebase can become the Mac app first, then Android, and later iPhone/iPad.

Everything it needs comes inside the app: the King James text, the Greek and
Hebrew behind it (Wellspring), Seek's index, the Study guides and Daily Bread.
On first start it copies these into its own data folder
(`~/Library/Application Support/com.sorcertek.rootWord/rootword`), so each
person who runs it has their own copy, with their own bookmarks
(`bookmarks.txt`), notes (`notes.txt`) and highlights (`highlights.txt`).
Settings can point it at another `rootword` folder instead.

The Shema voices (mp3 + `.tim` timings for Lamplight) are large, so they are
separate downloads: add one in Settings, from a folder or a zip.

## Features (each one can be switched off in Settings)

Startup animation and logo,
Daily Bread, Wellspring (click a word for its Greek or Hebrew), Hebrew vowel
points, Shema (read aloud) with Lamplight and going on to the next chapter,
Seek (find a passage in your own words, or type a reference; on computers and phones
also Seek by meaning, a small sentence model that understands everyday wording), one verse per
line, red letters, Branches (the same story or meaning elsewhere), bookmarks, notes, highlights, Study (guides plus Chapter
and Verse and Books in Order practice). Also night mode, text size, voice,
a sleep timer and the Lamplight colour (sound follows the Mac's own volume).

Keyboard: Cmd+[ and Cmd+] (or Option+arrows) for the previous and next
chapter, Cmd+F Seek, Cmd+B Books, Cmd+R read aloud or pause, Cmd+= and Cmd+-
text size, Cmd+, Settings. Click any word for its menu, and Help in the top bar explains each part.

## Building

Needs Flutter (stable) and, for the Mac app, Xcode.

```bash
cd app
flutter create --platforms=macos,android --org com.sorcertek --project-name root_word .
flutter pub get
flutter run -d macos
```

`flutter create .` only adds the platform folders (`macos/`, `android/`); it
leaves `lib/` alone. After it, turn off the macOS App Sandbox (see
`macos-entitlements.md`) so the app can read and write a `rootword` folder anywhere.

The fonts in `assets/fonts` are Gentium Plus (Regular, Italic, Bold) and Noto
Serif Hebrew from Google Fonts, under the SIL Open Font License.

## Licence

GPL-3.0, like the rest of Root Word.

## Seek by meaning

`assets/meaning/` holds the sentence model (bge-base-en-v1.5 from BAAI, MIT License) in
Root Word's own format, its word list, and the vector of every KJV verse. Make them with
`python tools/make_meaning_model.py <rootword folder> app/assets/meaning` (needs PyTorch
and transformers). The model runs in plain Dart (`lib/meaning.dart`), so nothing else is
installed. `tools/seek_eval/` has the test questions used to tune Seek.
