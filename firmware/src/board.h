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

// Mount the SD card. Returns nullptr if no card could be mounted.
fs::FS* mountSD();

// Unmount and mount the SD card again (after a computer changed its files).
// forUsb: mount in SPI mode for USB drive mode (SDMMC writes fail on the Tab5).
fs::FS* remountSD(bool forUsb = false);

// Raw sector access to the mounted card, for USB drive mode.
uint32_t sdSectorCount();
uint16_t sdSectorSize();
bool sdReadSectors(uint32_t sector, uint8_t* buf, uint32_t count);
bool sdWriteSectors(uint32_t sector, const uint8_t* buf, uint32_t count);

// Short description of how the SD card was mounted (for the About screen).
const char* sdMode();
// USB drive mode: move several sectors per card command (fast) or one (slow, as before 0.6.7).
void setMultiSector(bool on);
bool multiSector();

// Human readable board name.
const char* name();

}  // namespace board
