// Root Word - features that can be turned on and off in Settings.
//
// Each feature has a switch on the Settings screen and is remembered across
// restarts. A feature that is off loads nothing (fonts, tables) and so uses no
// memory. To add a feature (Lamplight, ...), add an id here and a line to the
// table in features.cpp (same order), then react to it in main.cpp's toggleFeature()
// (see Daily Bread for an example).
#pragma once

#include <Arduino.h>

namespace features {

enum Id : uint8_t {
  WELLSPRING,     // tap a word to see the Greek or Hebrew behind it
  HEBREW_POINTS,  // show Hebrew vowel points (part of Wellspring)
  DAILY_BREAD,    // a verse drawn at random at startup, on a card above the chapter
  DAILY_WHOLE,    // Daily Bread draws from the whole Bible, not dailybread.txt
  SHEMA,          // read the chapter aloud
  LAMPLIGHT,      // light each word as it is read (part of Shema)
  SEEK,           // find a passage from a question in your own words
  SEEK_GOTO,      // type a reference in Seek ("John 3:16") to go straight there
  VERSE_PER_LINE, // each verse on its own line, numbers in the margin
  RED_LETTERS,    // words of Jesus in red
  BOOT_ANIMATION, // play the animation at startup
  DIM_IDLE,       // dim the screen after a few minutes without a touch
  BOOKMARKS,      // press and hold a verse to keep it in a list
  NOTES,          // notes on verses, kept in rootword/notes.txt
  HIGHLIGHTS,     // colour a verse, like a highlighter
  STUDY,          // ways to study (rootword/study) and chapter-and-verse practice
  KEYBOARD,       // the M5Stack Tab5 Keyboard on Ext.Port1
  BRANCHES,       // from a verse, the verses that speak of the same thing (rootword/branches.txt)
  WAYMARKS,       // the places the Bible names, on a map (rootword/waymarks.map)
  COUNT
};

struct Info {
  Id id;
  const char* key;    // Preferences key (max 15 characters)
  const char* title;  // shown in Settings
  const char* about;  // one line under the title
  bool defaultOn;
  int8_t parent;      // only shown while this feature is on (-1: always shown)
};

const Info& info(Id id);

// Read every switch from the device's settings storage.
void load();
bool on(Id id);
// Change a switch and save it straight away.
void set(Id id, bool value);

}  // namespace features
