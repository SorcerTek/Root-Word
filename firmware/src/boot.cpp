#include "boot.h"

#include <esp_heap_caps.h>

#include <vector>

#include "fonts.h"

namespace bootscreen {
namespace {

fs::FS* g_fs = nullptr;
String g_dir;
int g_frames = 0, g_frameMs = 100, g_frameH = 405, g_logoH = 402;
uint32_t g_bg = 0x02070E;
uint8_t* g_buf = nullptr;
size_t g_bufSize = 0;

// Read a whole file into a reusable PSRAM buffer. Returns its length (0 on error).
size_t readFile(const String& path) {
  File f = g_fs->open(path, FILE_READ);
  if (!f) return 0;
  size_t n = f.size();
  if (n > g_bufSize) {
    free(g_buf);
    g_buf = (uint8_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_buf) g_buf = (uint8_t*)malloc(n);
    g_bufSize = g_buf ? n : 0;
    if (!g_buf) return 0;
  }
  size_t got = f.read(g_buf, n);
  f.close();
  return got == n ? n : 0;
}

bool touched() {
  M5.update();
  return M5.Touch.getDetail().wasPressed();
}

}  // namespace

bool begin(fs::FS& fs, const String& root) {
  g_fs = &fs;
  g_dir = root + "/boot/";
  File f = fs.open(g_dir + "boot.txt", FILE_READ);
  if (!f) return false;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    int eq = line.indexOf('=');
    if (eq < 0) continue;
    String k = line.substring(0, eq), v = line.substring(eq + 1);
    if (k == "frames") g_frames = v.toInt();
    else if (k == "frame_ms") g_frameMs = v.toInt();
    else if (k == "frame_h") g_frameH = v.toInt();
    else if (k == "logo_h") g_logoH = v.toInt();
    else if (k == "bg") g_bg = strtoul(v.c_str(), nullptr, 16);
  }
  f.close();
  return g_frames > 0;
}

void playAnimation(M5Canvas& c) {
  // Read every frame into PSRAM first, so playback is not held up by the SD card.
  struct Frame {
    uint8_t* data;
    size_t len;
  };
  std::vector<Frame> frames;
  for (int i = 0; i < g_frames; i++) {
    char name[24];
    snprintf(name, sizeof(name), "frame-%02d.jpg", i);
    File f = g_fs->open(g_dir + name, FILE_READ);
    if (!f) continue;
    size_t n = f.size();
    auto* d = (uint8_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (d && f.read(d, n) == n) frames.push_back({d, n});
    else free(d);
    f.close();
  }

  // Draw straight to the screen (no full-screen copy per frame).
  int y = (c.height() - g_frameH) / 2;
  int x = c.width() > 720 ? (c.width() - 720) / 2 : 0;  // pictures are 720 wide; centred in landscape
  M5.Display.fillScreen(g_bg);
  uint32_t next = millis();
  for (auto& fr : frames) {
    M5.Display.drawJpg(fr.data, fr.len, x, y);
    next += g_frameMs;
    bool skip = false;
    while ((int32_t)(next - millis()) > 0) {
      if (touched()) {
        skip = true;
        break;
      }
      delay(2);
    }
    if (skip) break;
  }
  for (auto& fr : frames) free(fr.data);
  c.fillScreen(g_bg);  // keep the canvas in step with the screen
}

void showLogo(M5Canvas& c, const char* status) {
  c.fillScreen(g_bg);
  size_t n = readFile(g_dir + "logo.jpg");
  int y = (c.height() - g_logoH) / 2;
  if (n) c.drawJpg(g_buf, n, c.width() > 720 ? (c.width() - 720) / 2 : 0, y);
  if (status) {
    c.setFont(rwfont::bold(22));
    c.setTextColor(0xC9A36Bu);
    c.setTextDatum(textdatum_t::middle_center);
    c.drawString(status, c.width() / 2, y + g_logoH + 80);
    c.setTextDatum(textdatum_t::top_left);
  }
  c.pushSprite(0, 0);
}

}  // namespace bootscreen
