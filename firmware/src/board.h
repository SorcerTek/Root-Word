// Root Word - hardware layer.
//
// Everything that differs between devices lives behind this small interface,
// so porting to another board (for example a CYD) means adding one
// board_<name>.cpp file and a PlatformIO environment.
#pragma once

#include <FS.h>
#include <M5Unified.h>

namespace board {

// Start display, touch and power. The display ends up in portrait orientation.
void begin();

// Turn the screen: landscape (wide) or portrait (tall). Call before drawing.
void setLandscape(bool on);

// Mount the SD card. Returns nullptr if no card could be mounted.
fs::FS* mountSD();

// Short description of how the SD card was mounted (for the About screen).
const char* sdMode();

// Human readable board name.
const char* name();

}  // namespace board
