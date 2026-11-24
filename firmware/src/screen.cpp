#include "screen.h"

#include "usbdisk.h"

#include <driver/ppa.h>
#include <esp_cache.h>
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>

namespace screen {
namespace {

struct PanelAccess : lgfx::Panel_DSI {
  static uint8_t** lines(lgfx::Panel_DSI* p) { return static_cast<PanelAccess*>(p)->_lines_buffer; }
  static int rot(lgfx::Panel_DSI* p) { return static_cast<PanelAccess*>(p)->_internal_rotation; }
  static int width(lgfx::Panel_DSI* p) { return static_cast<PanelAccess*>(p)->_cfg.panel_width; }
  static int height(lgfx::Panel_DSI* p) { return static_cast<PanelAccess*>(p)->_cfg.panel_height; }
};

uint8_t** g_lines = nullptr;
int g_rot = -1, g_w = 0, g_h = 0;
ppa_client_handle_t g_ppa = nullptr;

void flush(const void* a, const void* b) {
  uintptr_t start = (uintptr_t)a & ~127u;
  uintptr_t end = ((uintptr_t)b + 127u) & ~127u;
  if (end > start) esp_cache_msync((void*)start, end - start, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA);
}

}  // namespace

bool begin() {
  auto* p = static_cast<lgfx::Panel_DSI*>(M5.Display.getPanel());
  if (!p) return false;
  g_lines = PanelAccess::lines(p);
  g_rot = PanelAccess::rot(p);
  g_w = PanelAccess::width(p);
  g_h = PanelAccess::height(p);
  // Direct copy handles the screen upright (0) or upside down (2) relative to
  // the frame buffer, with full-width rows the size of the canvas.
  bool ok = g_lines && (g_rot == 0 || g_rot == 2) && g_w == M5.Display.width() && g_h == M5.Display.height() &&
            (g_w % 2) == 0;
  if (!ok) g_lines = nullptr;
  if (ok) {
    ppa_client_config_t cfg = {};
    cfg.oper_type = PPA_OPERATION_SRM;
    cfg.max_pending_trans_num = 1;
    if (ppa_register_client(&cfg, &g_ppa) != ESP_OK) g_ppa = nullptr;
  }
  return ok;
}

bool hardware() { return g_ppa != nullptr; }

bool direct() { return g_lines != nullptr; }
int rotation() { return g_rot; }

void present(int y0, int y1, RowSource src, void* ctx) {
  if (y0 < 0) y0 = 0;
  if (y1 > g_h) y1 = g_h;
  if (y0 >= y1) return;
  const int words = g_w / 2;
  if (g_rot == 0) {
    // Copy in frame-buffer order (top to bottom), the same way the screen scans.
    for (int y = y0; y < y1; y++) {
      const uint32_t* s = (const uint32_t*)src(y, ctx);
      uint32_t* d = (uint32_t*)g_lines[y];
      for (int i = 0; i < words; i++) {
        uint32_t v = s[i];
        d[i] = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
      }
    }
    flush(g_lines[y0], g_lines[y1 - 1] + g_w * 2);
  } else {
    // Upside down: screen row y is frame-buffer row h-1-y, with pixels in reverse
    // order. bswap32 both reverses the two pixels in a word and swaps their bytes.
    for (int y = y1 - 1; y >= y0; y--) {
      const uint32_t* s = (const uint32_t*)src(y, ctx);
      uint32_t* d = (uint32_t*)g_lines[g_h - 1 - y];
      for (int i = 0; i < words; i++) d[words - 1 - i] = __builtin_bswap32(s[i]);
    }
    flush(g_lines[g_h - y1], g_lines[g_h - 1 - y0] + g_w * 2);
  }
}

namespace {
// CPU copy of one row with the byte swap (and reversal when upside down).
void copyRowCpu(const uint16_t* srcRow, int y) {
  const int words = g_w / 2;
  const uint32_t* s = (const uint32_t*)srcRow;
  if (g_rot == 0) {
    uint32_t* d = (uint32_t*)g_lines[y];
    for (int i = 0; i < words; i++) {
      uint32_t v = s[i];
      d[i] = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
    }
  } else {
    uint32_t* d = (uint32_t*)g_lines[g_h - 1 - y];
    for (int i = 0; i < words; i++) d[words - 1 - i] = __builtin_bswap32(s[i]);
  }
}
}  // namespace

void copyRows(const uint16_t* src, int srcH, int srcRow, int rows, int dstRow) {
  if (rows <= 0 || !g_lines) return;
  if (g_ppa) {
    // Make sure what the CPU drew is in memory before the PPA reads it.
    flush(src + (size_t)srcRow * g_w, src + (size_t)(srcRow + rows) * g_w);
    ppa_srm_oper_config_t op = {};
    op.in.buffer = src;
    op.in.pic_w = g_w;
    op.in.pic_h = srcH;
    op.in.block_w = g_w;
    op.in.block_h = rows;
    op.in.block_offset_x = 0;
    op.in.block_offset_y = srcRow;
    op.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    op.out.buffer = g_lines[0];
    op.out.buffer_size = (uint32_t)g_w * g_h * 2;
    op.out.pic_w = g_w;
    op.out.pic_h = g_h;
    op.out.block_offset_x = 0;
    op.out.block_offset_y = g_rot == 0 ? dstRow : g_h - dstRow - rows;
    op.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    op.rotation_angle = g_rot == 0 ? PPA_SRM_ROTATION_ANGLE_0 : PPA_SRM_ROTATION_ANGLE_180;
    op.scale_x = 1.0f;
    op.scale_y = 1.0f;
    op.byte_swap = true;  // canvas colours are byte-swapped, the frame buffer's are not
    op.mode = PPA_TRANS_MODE_BLOCKING;
    if (ppa_do_scale_rotate_mirror(g_ppa, &op) == ESP_OK) return;
    // If the PPA refuses, stop using it and fall through to the CPU.
    usbdisk::log("Root Word: picture processor refused a copy, using the CPU");
    ppa_unregister_client(g_ppa);
    g_ppa = nullptr;
  }
  for (int i = 0; i < rows; i++) copyRowCpu(src + (size_t)(srcRow + i) * g_w, dstRow + i);
  int a = dstRow, b = dstRow + rows - 1;
  if (g_rot == 0) flush(g_lines[a], g_lines[b] + g_w * 2);
  else flush(g_lines[g_h - 1 - b], g_lines[g_h - 1 - a] + g_w * 2);
}

}  // namespace screen
