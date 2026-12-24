// Root Word - Waymarks: the arithmetic of the map and its picture copying.
//
// Plain C++ with no Arduino in it, so tools/maptest.cpp can run it on a computer.
// Pictures are 256 x 256 tiles in M5GFX's 16-bit format (RGB565, bytes swapped).
#pragma once

#include <cstdint>

namespace mapview {

constexpr int TILE = 256;

// Longitude and latitude to a place on the world map (Web Mercator), 0 to 1.
double worldX(double lon);
double worldY(double lat);

// What the screen shows: the place on the world map at its middle, and how close
// it is (the whole world is 256 * 2^zoom pixels across).
struct View {
  double cx = 0.5, cy = 0.5;
  float zoom = 7;
  int w = 720, h = 1060;
  // How far the map goes: its edges, how close it can come, and which tiles there are.
  double west = 0, east = 1, north = 0, south = 1;
  float minZoom = 0, maxZoom = 5;
  int minTiles = 0, maxTiles = 4;

  double scale() const;                          // worked out once for each zoom
  double toX(double wx) const { return (wx - cx) * scale() + w / 2.0; }
  double toY(double wy) const { return (wy - cy) * scale() + h / 2.0; }
  void pan(double dx, double dy);                // the finger moved by this much
  void zoomAt(double x, double y, double by);    // keeps the place under (x, y) still
  void hold();                                   // stay on the map
  int tileZoom() const;                          // the tiles that suit this closeness

 private:
  mutable float scaleOf_ = -1000;
  mutable double scale_ = 0;
};

struct Rect {
  int x0, y0, x1, y1;
};

// Copy the square of `src` (a tile) that starts at (sx, sy) and is `size` pixels
// wide to the rectangle `to` of `dst`, inside `clip`. smooth: mix neighbouring
// pixels (slower, for a map at rest).
void blit(uint16_t* dst, int stride, const Rect& clip, const Rect& to, const uint16_t* src, int sx, int sy, int size,
          bool smooth);

// Fill `clip` of `dst` with one colour (0xRRGGBB).
void fill(uint16_t* dst, int stride, const Rect& clip, uint32_t colour);

// Darken a tile for the night colours.
void nightTile(uint16_t* px, int count);

// A name as a small picture: a byte for each pixel, the glow around the letters in
// the high half and the letters in the low half (0 to 15 each).
void makeMask(const uint16_t* white, int stride, int w, int h, uint8_t* out);
void drawMask(uint16_t* dst, int stride, const Rect& clip, int x, int y, const uint8_t* mask, int w, int h,
              uint32_t ink, uint32_t glow);

}  // namespace mapview
