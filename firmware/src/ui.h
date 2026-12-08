// Root Word - shared UI pieces: colours, buttons and touch scrolling.
#pragma once

#include <M5Unified.h>

#include <cmath>

// Colours are 24-bit RGB (uint32_t), which M5GFX treats as RGB888.
struct Theme {
  uint32_t bg, text, italic, red, verseNum, heading, bar, barText, button, buttonText, line;
};

constexpr Theme THEME_DAY = {
    0xFBF8F1u,  // bg: warm paper
    0x232323u,  // text
    0x4A4A4Au,  // italic (translators' added words)
    0xB3261Eu,  // words of Jesus
    0xA0522Du,  // verse numbers
    0x6B5E4Bu,  // Psalm titles, colophons
    0xEFE6D3u,  // header / footer bars
    0x3A3226u,  // bar text
    0xFFFFFFu,  // button
    0x3A3226u,  // button text
    0xD8CDB6u,  // separators
};

constexpr Theme THEME_NIGHT = {
    0x121212u, 0xDCDCDCu, 0xB5B5B5u, 0xEF7B73u, 0xD4A373u, 0xA89F91u,
    0x1E1E1Eu, 0xE0D6C2u, 0x2C2C2Cu, 0xE0D6C2u, 0x333333u,
};

// Lamplight: the colour of the box behind the word being read, and of the word
// on it. AUTO is orange at night and dark green by day.
struct LampColor {
  const char* name;
  uint32_t fill, text;
};
constexpr LampColor LAMP_COLORS[] = {
    {"Auto", 0, 0},
    {"Orange", 0xFF8C1Au, 0x111111u},
    {"Yellow", 0xFFD84Au, 0x111111u},
    {"Green", 0x4CC764u, 0x111111u},
    {"Dark green", 0x1E6B2Eu, 0xFFFFFFu},
    {"Blue", 0x2F6FD6u, 0xFFFFFFu},
    {"Pink", 0xF06FAEu, 0x111111u},
    {"Red", 0xC62828u, 0xFFFFFFu},
};
constexpr int LAMP_COLOR_COUNT = sizeof(LAMP_COLORS) / sizeof(LAMP_COLORS[0]);
inline const LampColor& lampColor(int i, bool night) {
  if (i <= 0 || i >= LAMP_COLOR_COUNT) return LAMP_COLORS[night ? 1 : 4];
  return LAMP_COLORS[i];
}

// Highlights: soft colours behind a verse, by day and by night (0: none).
struct HighlightColor {
  const char* name;
  uint32_t day, night;
};
// By day the text stays dark on a bright highlighter colour. At night the
// colours stay true to their names and the text on them turns dark too, like
// ink under a real highlighter (light text would not read on them).
constexpr HighlightColor HL_COLORS[] = {
    {"None", 0, 0},
    {"Yellow", 0xFFE45Cu, 0xE6C531u},
    {"Green", 0xA6E08Au, 0x62BF58u},
    {"Blue", 0x9CC8F2u, 0x6AA6E8u},
    {"Pink", 0xF5A8C8u, 0xEE8DB8u},
};
constexpr int HL_COUNT = sizeof(HL_COLORS) / sizeof(HL_COLORS[0]);
inline uint32_t hlColor(int i, bool night) {
  if (i <= 0 || i >= HL_COUNT) return 0;
  return night ? HL_COLORS[i].night : HL_COLORS[i].day;
}
// Text on a highlighted verse at night (0: the theme's own colours, by day).
constexpr uint32_t HL_NIGHT_TEXT = 0x161616u, HL_NIGHT_ITALIC = 0x383838u, HL_NIGHT_RED = 0x9E1B14u;
// The note ribbon (the bookmark ribbon is the theme's red).
inline uint32_t noteRibbon(bool night) { return night ? 0x6FA0E8u : 0x2F6FD6u; }

struct Button {
  int16_t x = 0, y = 0, w = 0, h = 0;
  int id = 0;
  String label;
  bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

inline void drawButton(M5Canvas& c, const Button& b, const Theme& t, const lgfx::IFont* font) {
  c.fillRoundRect(b.x, b.y, b.w, b.h, 14, t.button);
  c.drawRoundRect(b.x, b.y, b.w, b.h, 14, t.line);
  c.setFont(font);
  c.setTextColor(t.buttonText);
  c.setTextDatum(textdatum_t::middle_center);
  c.drawString(b.label.c_str(), b.x + b.w / 2, b.y + b.h / 2);
  c.setTextDatum(textdatum_t::top_left);
}

struct Tap {
  bool happened = false;
  bool held = false;  // pressed for HOLD_MS or longer without moving
  int x = 0, y = 0;
};

// Finger scrolling with a little momentum. Only touches that start inside
// [top, bottom) scroll; a touch that does not move is reported as a tap.
class Scroller {
 public:
  float pos = 0;

  void setMax(int m) {
    max_ = m < 0 ? 0 : m;
    clamp();
  }
  int max() const { return max_; }
  void stop() { vel_ = 0; }
  bool moving() const { return down_ || std::fabs(vel_) > 0.05f; }

  // Returns true if the scroll position changed.
  bool update(Tap& tap, int top, int bottom) {
    const auto& t = M5.Touch.getDetail();
    uint32_t now = millis();
    float before = pos;
    bool pressed = t.isPressed();
    if (pressed && !down_) {
      down_ = true;
      downMs_ = now;
      holdFired_ = false;
      dragging_ = false;
      startX_ = t.x;
      startY_ = t.y;
      lastY_ = t.y;
      lastMs_ = now;
      vel_ = 0;
      inArea_ = t.y >= top && t.y < bottom;
    } else if (pressed && down_) {
      int dy = t.y - lastY_;
      if (!dragging_ && std::abs(t.y - startY_) > 16) {
        dragging_ = true;
        dy = t.y - startY_;  // catch up the distance moved before the drag was recognised
      }
      if (dragging_ && inArea_) {
        pos -= dy;
        uint32_t dt = now - lastMs_;
        if (dt > 0) vel_ = 0.7f * vel_ + 0.3f * (-(float)dy / dt);  // px per ms
      }
      lastY_ = t.y;
      lastMs_ = now;
      // A press held still for HOLD_MS counts as a "held" tap right away, while the
      // finger is still down, so whatever it does can show at once.
      if (!dragging_ && !holdFired_ && now - downMs_ >= HOLD_MS) {
        holdFired_ = true;
        tap.happened = true;
        tap.held = true;
        tap.x = startX_;
        tap.y = startY_;
      }
    } else if (!pressed && down_) {
      down_ = false;
      if (!dragging_ && !holdFired_) {
        tap.happened = true;
        tap.held = false;
        tap.x = startX_;
        tap.y = startY_;
        vel_ = 0;
      }
      lastMs_ = now;
    } else if (std::fabs(vel_) > 0.05f) {
      uint32_t dt = now - lastMs_;
      if (dt > 40) dt = 40;
      pos += vel_ * dt;
      vel_ *= std::pow(0.996f, (float)dt);
      lastMs_ = now;
    }
    clamp();
    return pos != before;
  }

 private:
  void clamp() {
    if (pos < 0) {
      pos = 0;
      vel_ = 0;
    }
    if (pos > max_) {
      pos = max_;
      vel_ = 0;
    }
  }
  int max_ = 0;
  bool down_ = false, dragging_ = false, inArea_ = false;
  int startX_ = 0, startY_ = 0, lastY_ = 0;
  uint32_t lastMs_ = 0, downMs_ = 0;
  bool holdFired_ = false;
  float vel_ = 0;
  static constexpr uint32_t HOLD_MS = 600;
};
