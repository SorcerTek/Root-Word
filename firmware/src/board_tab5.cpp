// Root Word - M5Stack Tab5 (ESP32-P4, 5" 720x1280 MIPI-DSI touch screen).
#if defined(BOARD_TAB5)

#include <SD.h>
#include <SD_MMC.h>
#include <SPI.h>

#include "board.h"

namespace {
const char* g_sdMode = "not mounted";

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

void setLandscape(bool on) {
  // begin() turned the screen a quarter clockwise from M5Stack's own landscape
  // to make it tall; landscape turns it back (a quarter the other way, not on:
  // that would be upside down).
  bool wide = M5.Display.width() > M5.Display.height();
  if (wide != on) M5.Display.setRotation((M5.Display.getRotation() + (on ? 3 : 1)) & 3);
}

fs::FS* mountSD() {
  // Fast path: 4-bit SDMMC.
  if (SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0, SD_D1, SD_D2, SD_D3) &&
      SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_HIGHSPEED)) {
    g_sdMode = "SDMMC 4-bit";
    return &SD_MMC;
  }
  SD_MMC.end();
  // Fallback: SPI mode on the same pins (this is what M5 Launcher uses).
  SPI.end();
  SPI.begin(SD_CLK, SD_D0, SD_CMD, SD_D3);
  if (SD.begin(SD_D3, SPI, 25000000)) {
    g_sdMode = "SPI";
    return &SD;
  }
  g_sdMode = "not mounted";
  return nullptr;
}

const char* sdMode() { return g_sdMode; }

const char* name() { return "M5Stack Tab5"; }

}  // namespace board

#endif  // BOARD_TAB5
