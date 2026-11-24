// Root Word - scrolling grid of buttons, used for the book and chapter pickers.
#pragma once

#include <vector>

#include "fonts.h"
#include "ui.h"

class Grid {
 public:
  struct Item {
    String label;
    int id;          // -1 for a section header
  };

  void clear() { items_.clear(); }
  void addHeader(const String& label) { items_.push_back({label, -1}); }
  void add(const String& label, int id) { items_.push_back({label, id}); }

  void layout(int width, int columns) {
    rects_.clear();
    int margin = width / 30, gap = 12, cellH = 96;
    int cellW = (width - 2 * margin - (columns - 1) * gap) / columns;
    int x = 0, y = margin, col = 0;
    for (auto& it : items_) {
      Button b;
      b.id = it.id;
      b.label = it.label;
      if (it.id < 0) {
        if (col) y += cellH + gap;
        col = 0;
        b.x = margin;
        b.y = y + 10;
        b.w = width - 2 * margin;
        b.h = 60;
        y += 80;
      } else {
        x = margin + col * (cellW + gap);
        b.x = x;
        b.y = y;
        b.w = cellW;
        b.h = cellH;
        if (++col == columns) {
          col = 0;
          y += cellH + gap;
        }
      }
      rects_.push_back(b);
    }
    if (col) y += cellH + gap;
    height_ = y + margin;
  }

  int contentHeight() const { return height_; }

  void render(M5Canvas& c, const Theme& t, int top, int height, int scroll, int selected) const {
    c.setClipRect(0, top, c.width(), height);
    for (const Button& r : rects_) {
      int sy = r.y - scroll + top;
      if (sy + r.h < top || sy > top + height) continue;
      Button b = r;
      b.y = sy;
      if (r.id < 0) {
        c.setFont(rwfont::bold(30));
        c.setTextColor(t.heading);
        c.setTextDatum(textdatum_t::middle_left);
        c.drawString(r.label.c_str(), b.x, b.y + b.h / 2);
        c.setTextDatum(textdatum_t::top_left);
        c.drawFastHLine(b.x, b.y + b.h - 4, b.w, t.line);
      } else if (r.id == selected) {
        Theme hi = t;
        hi.button = t.verseNum;
        hi.buttonText = t.bg;
        drawButton(c, b, hi, rwfont::bold(30));
      } else {
        drawButton(c, b, t, rwfont::bold(30));
      }
    }
    c.clearClipRect();
  }

  // id of the item at a screen position, or -1.
  int hit(int x, int y, int top, int scroll) const {
    for (const Button& r : rects_) {
      if (r.id < 0) continue;
      if (x >= r.x && x < r.x + r.w && y - top + scroll >= r.y && y - top + scroll < r.y + r.h) return r.id;
    }
    return -1;
  }

 private:
  std::vector<Item> items_;
  std::vector<Button> rects_;
  int height_ = 0;
};
