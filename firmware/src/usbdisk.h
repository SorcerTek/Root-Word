// Root Word - USB on the Tab5's USB-C port.
//
// When Root Word starts it takes over the USB-C port (from the chip's built-in
// serial/debug channel) and shows up on a computer as "Root Word" with:
//   * a serial port that carries Root Word's log (scroll timing and so on);
//   * a drive with no disc in it. Tapping USB on the book list puts the SD card
//     in that drive, so files can be copied without M5 Launcher.
#pragma once

#include <Arduino.h>

namespace usbdisk {

// Start USB (serial log + empty drive). Call once at startup.
bool begin();

// Put the SD card in the drive. While it is shown, Root Word must not read or
// write the SD card itself. Returns false if it could not be shown.
bool start();
// Take the card out of the drive again (the computer sees it as ejected).
void stop();
// True once the computer has ejected the drive.
bool ejected();
// The computer has the device set up (USB enumeration done).
bool connected();
// A line about transfers: counts, or a transfer that is stuck right now.
String trouble();
// Data moved since the drive was shown.
uint32_t readKB();
uint32_t writtenKB();
// Unplug and plug in again, in software.
void reconnect();
// True after the computer has read from or written to the card.
bool used();
// Why start() failed.
const char* status();

// Write a line to the USB serial log (and the chip's own serial channel).
void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace usbdisk
