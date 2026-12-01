// Root Word - M5Stack Tab5 (ESP32-P4, 5" 720x1280 MIPI-DSI touch screen).
#if defined(BOARD_TAB5)

#include <SD.h>
#include <SD_MMC.h>
#include <SPI.h>

#include "board.h"
#include "usbdisk.h"
#include "diskio.h"  // FatFs disk_read/disk_write: several sectors per call

namespace {
const char* g_sdMode = "not mounted";
bool g_sdmmc = false;  // true: SD_MMC, false: SD (SPI)
int g_pdrv = -1;       // FatFs drive number of the SD_MMC card, found by findDrive()
uint32_t g_multiFails = 0;  // failed multi-sector transfers
bool g_multiOn = true;      // USB drive mode may use multi-sector transfers

// SD_MMC and SD (SPI) only move one sector per readRAW/writeRAW call, and in SPI
// mode each single-sector write makes the card program and wait on its own:
// that is what made USB drive mode crawl (0.1-0.2 MB/s). Find the card's FatFs
// drive number (by reading sector 0 both ways) so USB drive mode can read and
// write many sectors in one command (SD multi-block read/write) instead.
void findDrive() {
  g_pdrv = -1;
  static uint8_t a[512], b[512];
  if (!(g_sdmmc ? SD_MMC.readRAW(a, 0) : SD.readRAW(a, 0))) return;
  for (int p = 0; p < FF_VOLUMES; p++) {
    if (disk_read(p, b, 0, 1) == RES_OK && memcmp(a, b, 512) == 0) {
      g_pdrv = p;
      usbdisk::log("USB drive: card is FatFs drive %d", p);
      return;
    }
  }
  g_pdrv = -2;  // not found: use one sector at a time
  usbdisk::log("USB drive: FatFs drive not found, reading one sector at a time");
}

// microSD slot wiring on the Tab5 (SDMMC slot 0 pins of the ESP32-P4).
constexpr int SD_CLK = 43;
constexpr int SD_CMD = 44;
constexpr int SD_D0 = 39;
constexpr int SD_D1 = 40;
constexpr int SD_D2 = 41;
constexpr int SD_D3 = 42;
}  // namespace

namespace board {

void begin() {
  auto cfg = M5.config();
  cfg.output_power = true;
  M5.begin(cfg);
  // Reading is nicer in portrait. Pick whichever rotation makes the screen tall.
  if (M5.Display.width() > M5.Display.height()) {
    M5.Display.setRotation((M5.Display.getRotation() + 1) & 3);
  }
  M5.Display.setBrightness(150);
}

fs::FS* mountSD() {
  // Fast path: 4-bit SDMMC.
  if (SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0, SD_D1, SD_D2, SD_D3) &&
      SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_HIGHSPEED)) {
    g_sdMode = "SDMMC 4-bit";
    g_sdmmc = true;
    return &SD_MMC;
  }
  SD_MMC.end();
  // Fallback: SPI mode on the same pins (this is what M5 Launcher uses).
  SPI.end();
  SPI.begin(SD_CLK, SD_D0, SD_CMD, SD_D3);
  if (SD.begin(SD_D3, SPI, 25000000)) {
    g_sdMode = "SPI";
    g_sdmmc = false;
    return &SD;
  }
  g_sdMode = "not mounted";
  return nullptr;
}

fs::FS* remountSD(bool forUsb) {
  g_pdrv = -1;
  g_multiFails = 0;
  if (g_sdmmc) {
    SD_MMC.end();
  } else {
    SD.end();
    SPI.end();  // free the pins so SDMMC can take them back
  }
  if (forUsb) {
    // Writes over SDMMC fail on the Tab5's card slot (reads work). SPI mode is what
    // M5 Launcher uses and it writes fine; at 25 MHz it is still faster than USB.
    SPI.begin(SD_CLK, SD_D0, SD_CMD, SD_D3);
    if (SD.begin(SD_D3, SPI, 25000000)) {
      g_sdMode = "SPI (USB drive)";
      g_sdmmc = false;
      return &SD;
    }
    usbdisk::log("USB drive: SPI mode failed, trying SDMMC");
  }
  return mountSD();
}

uint32_t sdSectorCount() { return g_sdmmc ? SD_MMC.numSectors() : SD.numSectors(); }
uint16_t sdSectorSize() { return g_sdmmc ? SD_MMC.sectorSize() : SD.sectorSize(); }
// One sector at a time through SD_MMC / SD (slow but known to work).
bool singleSectors(uint32_t sector, uint8_t* buf, uint32_t count, bool write) {
  for (uint32_t i = 0; i < count; i++) {
    uint8_t* p = buf + i * 512;
    bool ok = write ? (g_sdmmc ? SD_MMC.writeRAW(p, sector + i) : SD.writeRAW(p, sector + i))
                    : (g_sdmmc ? SD_MMC.readRAW(p, sector + i) : SD.readRAW(p, sector + i));
    if (!ok) {
      usbdisk::log("USB drive: %s of sector %u failed", write ? "write" : "read", (unsigned)(sector + i));
      return false;
    }
  }
  return true;
}


// Several sectors per call through FatFs's disk layer; if that fails, log it and
// fall back to one sector at a time (after 3 failures, stop trying it at all).
bool sectors(uint32_t sector, uint8_t* buf, uint32_t count, bool write) {
  if (g_pdrv == -1) findDrive();
  if (g_multiOn && g_pdrv >= 0 && count > 1 && g_multiFails < 3) {
    DRESULT r = write ? disk_write(g_pdrv, buf, sector, count) : disk_read(g_pdrv, buf, sector, count);
    if (r == RES_OK) return true;
    g_multiFails++;
    usbdisk::log("USB drive: %s of %u sectors at %u failed (code %d, drive %d)%s", write ? "write" : "read",
                 (unsigned)count, (unsigned)sector, (int)r, g_pdrv, g_multiFails >= 3 ? ", now one at a time" : "");
  }
  return singleSectors(sector, buf, count, write);
}

bool sdReadSectors(uint32_t sector, uint8_t* buf, uint32_t count) { return sectors(sector, buf, count, false); }
bool sdWriteSectors(uint32_t sector, const uint8_t* buf, uint32_t count) {
  return sectors(sector, const_cast<uint8_t*>(buf), count, true);
}
const char* sdMode() { return g_sdMode; }
void setMultiSector(bool on) { g_multiOn = on; }
bool multiSector() { return g_multiOn; }

const char* name() { return "M5Stack Tab5"; }

}  // namespace board

#endif  // BOARD_TAB5
