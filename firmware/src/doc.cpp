#include "doc.h"

void Doc::clear() {
  blocks_.clear();
  runs_.clear();
  rules_.clear();
  contentH_ = 0;
}

void Doc::para(const std::string& text, const lgfx::IFont* font, Role role, int space, bool center) {
  blocks_.push_back({text, font, role, (int16_t)space, center, false});
}

void Doc::rule(int space) { blocks_.push_back({std::string(), nullptr, BODY, (int16_t)space, false, true}); }

void Doc::layout(M5Canvas& m, int width, int margin) {
  width_ = width;
  margin_ = margin;
  runs_.clear();
  rules_.clear();
  int y = 24, maxW = width - 2 * margin;
  char buf[256];
  for (size_t bi = 0; bi < blocks_.size(); bi++) {
    const Block& b = blocks_[bi];
    y += b.space;
    if (b.rule) {
      rules_.push_back(y);
      y += 2;
      continue;
    }
    m.setFont(b.font);
    int lineH = m.fontHeight() * 6 / 5;
    int space = m.textWidth(" ");
    const std::string& s = b.text;
    // Words of the current line: (offset, length, width).
    struct W {
      uint32_t off;
      uint16_t len;
      int16_t w;
    };
    std::vector<W> line;
    int lineW = 0;
    auto flush = [&]() {
      int x = margin;
      if (b.center) x = (width - lineW) / 2;
      for (auto& w : line) {
        runs_.push_back({y, (int16_t)x, (uint16_t)bi, w.off, w.len});
        x += w.w + space;
      }
      line.clear();
      lineW = 0;
      y += lineH;
    };
    size_t i = 0, n = s.size();
    bool any = false;
    while (i <= n) {
      // Next word.
      size_t start = i;
      while (i < n && s[i] != ' ' && s[i] != '\n') i++;
      if (i > start) {
        size_t len = std::min<size_t>(i - start, sizeof(buf) - 1);
        memcpy(buf, s.data() + start, len);
        buf[len] = 0;
        int w = m.textWidth(buf);
        int need = line.empty() ? w : lineW + space + w;
        if (!line.empty() && need > maxW) flush();
        lineW = line.empty() ? w : lineW + space + w;
        line.push_back({(uint32_t)start, (uint16_t)len, (int16_t)w});
        any = true;
      }
      if (i >= n) break;
      if (s[i] == '\n') {
        if (line.empty()) y += lineH;  // blank line
        else flush();
      }
      i++;
    }
    if (!line.empty() || !any) flush();
  }
  contentH_ = y + 40;
}

void Doc::render(M5Canvas& c, const Theme& t, int top, int height, int scroll) const {
  c.setClipRect(0, top, c.width(), height);
  c.setTextDatum(textdatum_t::top_left);
  for (int32_t ry : rules_) {
    int sy = ry - scroll + top;
    if (sy >= top && sy < top + height) c.drawFastHLine(margin_, sy, width_ - 2 * margin_, t.line);
  }
  char buf[256];
  const lgfx::IFont* current = nullptr;
  for (const Run& r : runs_) {
    const Block& b = blocks_[r.block];
    int sy = r.y - scroll + top;
    if (sy > top + height) break;
    if (sy + 120 < top) continue;
    if (b.font != current) {
      c.setFont(b.font);
      current = b.font;
    }
    uint32_t col = b.role == MUTED ? t.heading : b.role == ACCENT ? t.verseNum : b.role == RED ? t.red : t.text;
    c.setTextColor(col);
    memcpy(buf, b.text.data() + r.off, r.len);
    buf[r.len] = 0;
    c.drawString(buf, r.x, sy);
  }
  c.clearClipRect();
}
