// Root Word - the M5Stack Tab5 Keyboard (A164), on Ext.Port1 (I2C G0/G1, 0x6D).
//
// The keyboard is set to HID mode: each key press arrives as a modifier byte and
// a USB HID usage code, which read() turns into a character or a key below.
// Registers from M5Stack's M5Unit-KEYBOARD library (unit_Tab5Keyboard.hpp).
// The keyboard can be plugged in or out at any time; it is looked for every few
// seconds while it is not there.
#pragma once

#include <stdint.h>

namespace tab5kb {

// Keys that are not characters (characters are their ASCII codes, 32-126).
enum Key : int {
  NONE = 0,
  BACKSPACE = 8,
  TAB = 9,
  ENTER = 13,
  ESC = 27,
  UP = 0x100,
  DOWN,
  LEFT,
  RIGHT,
  PAGE_UP,
  PAGE_DOWN,
  HOME,
  END,
  DEL,
};

// Start looking for the keyboard. Call once.
void begin();
// Look for the keyboard for up to ms milliseconds (it needs a moment after
// power-on). Returns attached().
bool waitFor(uint32_t ms);
// Call often. Returns the next key pressed, or NONE.
int read();
// True while the keyboard answers.
bool attached();

}  // namespace tab5kb
