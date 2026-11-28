// Root Word - features that can be turned on and off in Settings.
//
// Each feature has a switch on the Settings screen and is remembered across
// restarts. A feature that is off loads nothing (fonts, tables) and so uses no
// memory. To add a feature (Lamplight, Daily Bread, ...), add an id here and a
// line to the table in features.cpp, then react to it in main.cpp's applyFeature().
#pragma once

#include <Arduino.h>

namespace features {

enum Id : uint8_t {
  WELLSPRING,     // tap a word to see the Greek or Hebrew behind it
  HEBREW_POINTS,  // show Hebrew vowel points (part of Wellspring)
  VERSE_PER_LINE, // each verse on its own line, numbers in the margin
  RED_LETTERS,    // words of Jesus in red
  BOOT_ANIMATION, // play the animation at startup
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
