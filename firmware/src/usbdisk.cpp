#include "usbdisk.h"

#include <USB.h>
#include <USBMSC.h>
#include <tusb.h>

#include "board.h"

#include <stdarg.h>

namespace usbdisk {
namespace {

USBMSC g_msc;
USBCDC g_cdc;
bool g_usbStarted = false;  // USB stack running
bool g_begun = false;       // drive set up with the card's size
volatile bool g_ejected = false;
volatile bool g_used = false;
const char* g_status = "";

int32_t onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
  uint16_t ss = board::sdSectorSize();
  if (!board::sdReadSectors(lba, (uint8_t*)buffer, bufsize / ss)) return -1;
  g_used = true;
  return bufsize;
}

int32_t onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
  uint16_t ss = board::sdSectorSize();
  if (!board::sdWriteSectors(lba, buffer, bufsize / ss)) return -1;
  g_used = true;
  return bufsize;
}

bool onStartStop(uint8_t power_condition, bool start, bool load_eject) {
  if (load_eject && !start) g_ejected = true;
  return true;
}

}  // namespace

bool begin() {
  if (g_usbStarted) return true;
  g_msc.vendorID("RootWord");
  g_msc.productID("SD card");
  g_msc.productRevision("1.0");
  g_msc.onRead(onRead);
  g_msc.onWrite(onWrite);
  g_msc.onStartStop(onStartStop);
  g_msc.isWritable(true);
  g_cdc.enableReboot(false);  // never drop into download mode from the serial port
  g_cdc.begin(115200);
  USB.productName("Root Word");
  USB.manufacturerName("Root Word");
  g_usbStarted = USB.begin();
  return g_usbStarted;
}

bool start() {
  g_ejected = false;
  g_used = false;
  if (!g_usbStarted && !begin()) {
    g_status = "USB could not start.";
    return false;
  }
  // Use SPI mode for the card while it is a USB drive (see board::remountSD).
  if (!board::remountSD(true)) {
    g_status = "The SD card could not be opened.";
    return false;
  }
  uint32_t sectors = board::sdSectorCount();
  uint16_t ss = board::sdSectorSize();
  if (!sectors || !ss) {
    g_status = "The SD card could not be read.";
    return false;
  }
  if (!g_begun) {
    if (!g_msc.begin(sectors, ss)) {
      g_status = "USB drive mode could not start.";
      return false;
    }
    g_begun = true;
  }
  g_msc.mediaPresent(true);
  // Make the computer look again straight away. Once a drive has been ejected,
  // macOS stops checking it for a card until the device is plugged in again,
  // so unplug and replug in software.
  tud_disconnect();
  delay(300);
  tud_connect();
  delay(1500);  // give the computer time to reopen the serial port before logging
  g_status = "";
  log("USB drive: SD card shown (%s), %u sectors of %u bytes", board::sdMode(), (unsigned)sectors, (unsigned)ss);
  return true;
}

void stop() {
  if (g_begun) g_msc.mediaPresent(false);
}

void log(const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
  va_end(ap);
  if (n < 0) return;
  if (n > (int)sizeof(buf) - 3) n = sizeof(buf) - 3;
  buf[n++] = '\r';
  buf[n++] = '\n';
  buf[n] = 0;
  Serial.print(buf);
  if (g_usbStarted && g_cdc) g_cdc.write((const uint8_t*)buf, n);
}

bool ejected() { return g_ejected; }
bool used() { return g_used; }
const char* status() { return g_status; }

}  // namespace usbdisk
