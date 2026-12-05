#include "tab5kb.h"

#include <Arduino.h>
#include <Wire.h>

#include "rwlog.h"

namespace tab5kb {
namespace {

constexpr int SDA_PIN = 0, SCL_PIN = 1;  // Tab5 Ext.Port1
constexpr uint8_t ADDR = 0x6D;
constexpr uint8_t REG_EVENT_NUM = 0x02;      // queue length; writing 0 clears it
constexpr uint8_t REG_MODE_KEYBOARD = 0x10;  // 0 Normal, 1 HID, 2 Character
constexpr uint8_t REG_HID_EVENT = 0x30;      // modifier, keycode (0xFF 0xFF: empty)
constexpr uint8_t REG_FIRMWARE = 0xFE;
constexpr uint8_t MODE_HID = 1;
constexpr uint32_t LOOK_EVERY_MS = 3000, POLL_EVERY_MS = 15;

bool g_wire = false, g_attached = false;
uint32_t g_lastLook = 0, g_lastPoll = 0;
int g_queue[8];
int g_head = 0, g_count = 0;

bool writeReg(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(ADDR);
  Wire.write(reg);
  Wire.write(v);
  return Wire.endTransmission() == 0;
}

bool readRegs(uint8_t reg, uint8_t* out, int n) {
  Wire.beginTransmission(ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)ADDR, n) != n) return false;
  for (int i = 0; i < n; i++) out[i] = Wire.read();
  return true;
}

void look() {
  g_lastLook = millis();
  Wire.beginTransmission(ADDR);
  if (Wire.endTransmission() != 0) return;
  uint8_t fw = 0;
  readRegs(REG_FIRMWARE, &fw, 1);
  if (!writeReg(REG_MODE_KEYBOARD, MODE_HID)) return;
  writeReg(REG_EVENT_NUM, 0);  // forget anything typed before
  g_attached = true;
  rwlog::log("Root Word: Tab5 keyboard attached (firmware %02X)", fw);
}

// USB HID usage code + modifier byte to a character or Key.
int toKey(uint8_t mod, uint8_t code) {
  bool shift = mod & 0x22;
  if (code >= 0x04 && code <= 0x1D) return (shift ? 'A' : 'a') + (code - 0x04);
  if (code >= 0x1E && code <= 0x27) {
    static const char plain[] = "1234567890", shifted[] = "!@#$%^&*()";
    return (shift ? shifted : plain)[code - 0x1E];
  }
  switch (code) {
    case 0x28: case 0x58: return ENTER;
    case 0x29: return ESC;
    case 0x2A: return BACKSPACE;
    case 0x2B: return TAB;
    case 0x2C: return ' ';
    case 0x2D: return shift ? '_' : '-';
    case 0x2E: return shift ? '+' : '=';
    case 0x2F: return shift ? '{' : '[';
    case 0x30: return shift ? '}' : ']';
    case 0x31: return shift ? '|' : '\\';
    case 0x33: return shift ? ':' : ';';
    case 0x34: return shift ? '"' : '\'';
    case 0x35: return shift ? '~' : '`';
    case 0x36: return shift ? '<' : ',';
    case 0x37: return shift ? '>' : '.';
    case 0x38: return shift ? '?' : '/';
    case 0x4A: return HOME;
    case 0x4B: return PAGE_UP;
    case 0x4C: return DEL;
    case 0x4D: return END;
    case 0x4E: return PAGE_DOWN;
    case 0x4F: return RIGHT;
    case 0x50: return LEFT;
    case 0x51: return DOWN;
    case 0x52: return UP;
  }
  return NONE;
}

void poll() {
  g_lastPoll = millis();
  while (g_count < (int)(sizeof(g_queue) / sizeof(g_queue[0]))) {
    uint8_t ev[2];
    if (!readRegs(REG_HID_EVENT, ev, 2)) {
      g_attached = false;  // unplugged
      rwlog::log("Root Word: Tab5 keyboard gone");
      return;
    }
    if (ev[0] == 0xFF && ev[1] == 0xFF) return;  // nothing more
    int k = toKey(ev[0], ev[1]);
    if (k != NONE) g_queue[(g_head + g_count++) % 8] = k;
  }
}

}  // namespace

void begin() {
  g_wire = Wire.begin(SDA_PIN, SCL_PIN, 100000);
  if (!g_wire) {
    rwlog::log("Root Word: I2C for the Tab5 keyboard could not start");
    return;
  }
  Wire.setTimeOut(20);
  look();
}

bool waitFor(uint32_t ms) {
  if (!g_wire) return false;
  uint32_t start = millis();
  while (!g_attached && millis() - start < ms) {
    delay(50);
    look();
  }
  return g_attached;
}

int read() {
  if (!g_wire) return NONE;
  uint32_t now = millis();
  if (!g_attached) {
    if (now - g_lastLook >= LOOK_EVERY_MS) look();
  } else if (now - g_lastPoll >= POLL_EVERY_MS) {
    poll();
  }
  if (!g_count) return NONE;
  int k = g_queue[g_head];
  g_head = (g_head + 1) % 8;
  g_count--;
  return k;
}

bool attached() { return g_attached; }

}  // namespace tab5kb
