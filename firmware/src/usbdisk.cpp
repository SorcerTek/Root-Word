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
volatile uint32_t g_readKB = 0, g_writeKB = 0;  // since the drive was shown
const char* g_status = "";

// The transfer in progress, so a hang can be seen on the screen (the USB task,
// serial port included, waits while a card read or write is running).
volatile uint32_t g_opSince = 0;  // millis() when it started, 0: none
volatile uint32_t g_opLba = 0, g_opCount = 0;
volatile bool g_opWrite = false;
volatile uint32_t g_slowOps = 0, g_failedOps = 0, g_ops = 0, g_maxOpMs = 0;

bool timed(bool write, uint32_t lba, uint8_t* buf, uint32_t count) {
  g_opLba = lba;
  g_opCount = count;
  g_opWrite = write;
  g_opSince = millis();
  bool ok = write ? board::sdWriteSectors(lba, buf, count) : board::sdReadSectors(lba, buf, count);
  uint32_t ms = millis() - g_opSince;
  g_opSince = 0;
  g_ops++;
  if (ms > g_maxOpMs) g_maxOpMs = ms;
  if (!ok) g_failedOps++;
  if (ms > 500) {
    g_slowOps++;
    log("USB drive: %s of %u sectors at %u took %u ms%s", write ? "write" : "read", (unsigned)count, (unsigned)lba,
        (unsigned)ms, ok ? "" : " and FAILED");
  }
  return ok;
}

int32_t onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
  uint16_t ss = board::sdSectorSize();
  if (offset || bufsize % ss) {
    log("USB drive: odd read lba %u offset %u size %u", (unsigned)lba, (unsigned)offset, (unsigned)bufsize);
    return -1;
  }
  if (!timed(false, lba, (uint8_t*)buffer, bufsize / ss)) return -1;
  g_used = true;
  g_readKB += bufsize / 1024;
  return bufsize;
}

int32_t onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
  uint16_t ss = board::sdSectorSize();
  if (offset || bufsize % ss) {
    log("USB drive: odd write lba %u offset %u size %u", (unsigned)lba, (unsigned)offset, (unsigned)bufsize);
    return -1;
  }
  if (!timed(true, lba, buffer, bufsize / ss)) return -1;
  g_used = true;
  g_writeKB += bufsize / 1024;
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
  g_readKB = g_writeKB = 0;
  g_ops = g_slowOps = g_failedOps = g_maxOpMs = 0;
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
// "" when nothing is wrong; else a short line about a stuck or failed transfer.
String trouble() {
  char b[120];
  uint32_t since = g_opSince;
  if (since && millis() - since > 1000) {
    snprintf(b, sizeof(b), "Stuck: %s %u sectors at %u for %u s", g_opWrite ? "writing" : "reading", (unsigned)g_opCount,
             (unsigned)g_opLba, (unsigned)((millis() - since) / 1000));
    return b;
  }
  snprintf(b, sizeof(b), "%u transfers, %u slow, %u failed, slowest %u ms", (unsigned)g_ops, (unsigned)g_slowOps,
           (unsigned)g_failedOps, (unsigned)g_maxOpMs);
  return b;
}

bool connected() { return g_usbStarted && tud_mounted(); }
uint32_t readKB() { return g_readKB; }
uint32_t writtenKB() { return g_writeKB; }

void reconnect() {
  if (!g_usbStarted) return;
  tud_disconnect();
  delay(300);
  tud_connect();
}
bool used() { return g_used; }
const char* status() { return g_status; }

}  // namespace usbdisk
