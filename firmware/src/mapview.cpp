// The rest of the firmware is built to be small; this file is all inner loops.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O3")
#endif
#include "mapview.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mapview {
namespace {

constexpr double PI_ = 3.14159265358979323846;

inline uint16_t swap16(uint16_t v) { return (uint16_t)(v << 8 | v >> 8); }
inline uint16_t rgb565(uint32_t c) { return (uint16_t)((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F)); }

// Mix two RGB565 colours; a: how much of `over`, 0 to 32.
inline uint16_t mix(uint16_t under, uint16_t over, uint32_t a) {
  uint32_t u = (under | (uint32_t)under << 16) & 0x07E0F81F, o = (over | (uint32_t)over << 16) & 0x07E0F81F;
  uint32_t r = (u + (((o - u) * a + 0x02008010) >> 5)) & 0x07E0F81F;  // rounded, not cut off
  return (uint16_t)(r | r >> 16);
}

}  // namespace

double worldX(double lon) { return (lon + 180.0) / 360.0; }
double worldY(double lat) {
  double r = lat * PI_ / 180.0;
  return (1.0 - std::log(std::tan(r) + 1.0 / std::cos(r)) / PI_) / 2.0;
}

double View::scale() const {
  if (zoom != scaleOf_) {
    scaleOf_ = zoom;
    scale_ = TILE * std::pow(2.0, (double)zoom);
  }
  return scale_;
}

void View::hold() {
  zoom = std::min(std::max(zoom, minZoom), maxZoom);
  cx = std::min(std::max(cx, west), east);
  cy = std::min(std::max(cy, north), south);
}

void View::pan(double dx, double dy) {
  cx -= dx / scale();
  cy -= dy / scale();
  hold();
}

void View::zoomAt(double x, double y, double by) {
  double wx = (x - w / 2.0) / scale() + cx, wy = (y - h / 2.0) / scale() + cy;
  zoom += (float)by;
  hold();
  cx = wx - (x - w / 2.0) / scale();
  cy = wy - (y - h / 2.0) / scale();
  hold();
}

int View::tileZoom() const {
  return std::min(std::max((int)std::floor(zoom + 0.35f), minTiles), maxTiles);
}

void blit(uint16_t* dst, int stride, const Rect& clip, const Rect& to, const uint16_t* src, int sx, int sy, int size,
          bool smooth) {
  int x0 = std::max(clip.x0, to.x0), x1 = std::min(clip.x1, to.x1);
  int y0 = std::max(clip.y0, to.y0), y1 = std::min(clip.y1, to.y1);
  int tw = to.x1 - to.x0, th = to.y1 - to.y0;
  if (x0 >= x1 || y0 >= y1 || tw <= 0 || th <= 0) return;
  if (tw == size && th == size) {  // the picture's own size: copy whole rows
    for (int y = y0; y < y1; y++)
      memcpy(dst + (size_t)y * stride + x0, src + (sy + y - to.y0) * TILE + sx + x0 - to.x0, (x1 - x0) * 2);
    return;
  }
  uint32_t stepX = ((uint32_t)size << 16) / tw, stepY = ((uint32_t)size << 16) / th;
  if (!smooth) {
    int before = -1;
    for (int y = y0; y < y1; y++) {
      int from = sy + (((uint32_t)(y - to.y0) * stepY) >> 16);
      const uint16_t* row = src + from * TILE + sx;
      uint16_t* d = dst + (size_t)y * stride + x0;
      if (from == before) {  // the same row of the tile again
        memcpy(d, d - stride, (x1 - x0) * 2);
        continue;
      }
      before = from;
      uint32_t fx = (uint32_t)(x0 - to.x0) * stepX;
      for (int x = x0; x < x1; x++, fx += stepX) *d++ = row[fx >> 16];
    }
    return;
  }
  // Each pixel from the four around its place in the tile. The middle of a screen
  // pixel falls on the middle of a tile pixel, hence the halves.
  for (int y = y0; y < y1; y++) {
    int32_t fy = (int32_t)((y - to.y0) * stepY + stepY / 2) - 32768 + (sy << 16);
    fy = std::max<int32_t>(fy, 0);
    int iy = fy >> 16;
    uint32_t ay = (fy >> 11) & 31;
    const uint16_t* r0 = src + iy * TILE;
    const uint16_t* r1 = iy + 1 < TILE ? r0 + TILE : r0;
    uint16_t* d = dst + (size_t)y * stride + x0;
    int32_t fx = (int32_t)((x0 - to.x0) * stepX + stepX / 2) - 32768 + (sx << 16);
    for (int x = x0; x < x1; x++, fx += stepX) {
      int32_t f = std::max<int32_t>(fx, 0);
      int ix = f >> 16, in = ix + 1 < TILE ? ix + 1 : ix;
      uint32_t ax = (f >> 11) & 31;
      uint16_t a = mix(swap16(r0[ix]), swap16(r0[in]), ax), b = mix(swap16(r1[ix]), swap16(r1[in]), ax);
      *d++ = swap16(mix(a, b, ay));
    }
  }
}

void fill(uint16_t* dst, int stride, const Rect& clip, uint32_t colour) {
  uint16_t v = swap16(rgb565(colour));
  for (int y = clip.y0; y < clip.y1; y++)
    std::fill(dst + (size_t)y * stride + clip.x0, dst + (size_t)y * stride + clip.x1, v);
}

void nightTile(uint16_t* px, int count) {
  for (int i = 0; i < count; i++) {
    uint32_t v = swap16(px[i]);
    uint32_t r = ((v >> 11) * 27 + 32) >> 6, g = ((v >> 5 & 63) * 27 + 32) >> 6, b = ((v & 31) * 28 + 32) >> 6;
    px[i] = swap16((uint16_t)(r << 11 | g << 5 | b));
  }
}

void makeMask(const uint16_t* white, int stride, int w, int h, uint8_t* out) {
  // The glow reaches 3 pixels out from the letters, fading at its edge. Each inked
  // pixel lights the ones around it (most are empty, so this is much quicker than
  // looking around every pixel).
  static const int8_t NEAR[][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1},
                                   {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
  static const int8_t FAR[][2] = {{3, 0}, {-3, 0}, {0, 3}, {0, -3}, {2, 2}, {2, -2}, {-2, 2}, {-2, -2}};
  memset(out, 0, (size_t)w * h);
  auto light = [&](int x, int y, int glow) {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    uint8_t& o = out[y * w + x];
    if ((o >> 4) < glow) o = (uint8_t)(glow << 4 | (o & 15));
  };
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int ink = (swap16(white[y * stride + x]) >> 7) & 15;  // the top 4 bits of green
      if (!ink) continue;
      out[y * w + x] |= (uint8_t)ink;
      for (auto& o : NEAR) light(x + o[0], y + o[1], ink);
      for (auto& o : FAR) light(x + o[0], y + o[1], ink / 2);
    }
}

void drawMask(uint16_t* dst, int stride, const Rect& clip, int x, int y, const uint8_t* mask, int w, int h,
              uint32_t ink, uint32_t glow) {
  uint16_t in = rgb565(ink), gl = rgb565(glow);
  int x0 = std::max(clip.x0, x), x1 = std::min(clip.x1, x + w);
  int y0 = std::max(clip.y0, y), y1 = std::min(clip.y1, y + h);
  for (int py = y0; py < y1; py++) {
    const uint8_t* m = mask + (py - y) * w + (x0 - x);
    uint16_t* d = dst + (size_t)py * stride + x0;
    for (int px = x0; px < x1; px++, m++, d++) {
      if (!*m) {  // most of a name's picture is empty: step over it four at a time
        while (px + 4 < x1 && !(m[1] | m[2] | m[3] | m[4])) px += 4, m += 4, d += 4;
        continue;
      }
      uint16_t c = mix(swap16(*d), gl, (*m >> 4) * 27 / 15);
      *d = swap16(mix(c, in, (*m & 15) * 32 / 15));
    }
  }
}

}  // namespace mapview
