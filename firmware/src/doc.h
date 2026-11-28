// Root Word - a scrolling page of wrapped paragraphs (word studies, About).
#pragma once

#include <M5Unified.h>

#include <string>
#include <vector>

#include "ui.h"

class Doc {
 public:
  // Which theme colour a paragraph uses.
  enum Role : uint8_t { BODY, MUTED, ACCENT, RED };

  void clear();
  // Add a paragraph. The text must already suit the font (see rwfont::shape for
  // Greek and Hebrew). '\n' starts a new line. space: gap above it, in pixels.
  void para(const std::string& text, const lgfx::IFont* font, Role role = BODY, int space = 0,
            bool center = false);
  // A thin separator line.
  void rule(int space = 24);

  // Break the paragraphs into lines for a page `width` wide with side margins.
  void layout(M5Canvas& measure, int width, int margin);
  // Draw the page into the window [top, top + height) of the canvas.
  void render(M5Canvas& c, const Theme& t, int top, int height, int scroll) const;
  int contentHeight() const { return contentH_; }

 private:
  struct Block {
    std::string text;
    const lgfx::IFont* font;
    Role role;
    int16_t space;
    bool center, rule;
  };
  struct Run {
    int32_t y;
    int16_t x;
    uint16_t block;
    uint32_t off;
    uint16_t len;
  };
  std::vector<Block> blocks_;
  std::vector<Run> runs_;
  std::vector<int32_t> rules_;  // y of each separator line
  int width_ = 0, margin_ = 0, contentH_ = 0;
};
