#include "fonts.h"

#include <esp_heap_caps.h>

#include <map>

namespace rwfont {
namespace {

constexpr int BOLD_SIZES[] = {16, 18, 22, 26, 30, 36, 40};
// Bold size used for verse numbers at each body size.
constexpr int VERSE_NUM_SIZE[] = {16, 18, 22, 26, 30, 36};

struct Loaded {
  uint8_t* data = nullptr;
  lgfx::PointerWrapper* wrapper = nullptr;
  lgfx::VLWfont* font = nullptr;
};

std::map<String, Loaded> g_fonts;
String g_error;

const lgfx::IFont* fallback() { return &lgfx::fonts::DejaVu24; }

bool loadOne(fs::FS& fs, const String& root, const String& name) {
  String p = root + "/fonts/" + name + ".vlw";
  File f = fs.open(p, FILE_READ);
  if (!f) {
    g_error = "Missing font " + p;
    return false;
  }
  size_t n = f.size();
  auto* buf = (uint8_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) buf = (uint8_t*)malloc(n);
  if (!buf) {
    g_error = "Out of memory loading " + name;
    return false;
  }
  if (f.read(buf, n) != n) {
    free(buf);
    g_error = "Could not read " + p;
    return false;
  }
  f.close();
  Loaded l;
  l.data = buf;
  l.wrapper = new lgfx::PointerWrapper(buf, n);
  l.font = new lgfx::VLWfont();
  if (!l.font->loadFont(l.wrapper)) {
    g_error = "Bad font file " + p;
    return false;
  }
  g_fonts[name] = l;
  return true;
}

const lgfx::IFont* get(const String& name) {
  auto it = g_fonts.find(name);
  return it == g_fonts.end() ? fallback() : it->second.font;
}

}  // namespace

bool begin(fs::FS& fs, const String& root) {
  bool ok = true;
  for (int s : BODY_SIZES) {
    ok &= loadOne(fs, root, "regular-" + String(s));
    ok &= loadOne(fs, root, "italic-" + String(s));
  }
  for (int s : BOLD_SIZES) ok &= loadOne(fs, root, "bold-" + String(s));
  return ok;
}

const lgfx::IFont* body(int sizeIndex, Style style) {
  sizeIndex = constrain(sizeIndex, 0, BODY_COUNT - 1);
  const char* prefix = style == ITALIC ? "italic-" : style == BOLD ? "bold-" : "regular-";
  return get(prefix + String(BODY_SIZES[sizeIndex]));
}

const lgfx::IFont* verseNumber(int sizeIndex) {
  sizeIndex = constrain(sizeIndex, 0, BODY_COUNT - 1);
  return get("bold-" + String(VERSE_NUM_SIZE[sizeIndex]));
}

int verseNumberSize(int sizeIndex) { return VERSE_NUM_SIZE[constrain(sizeIndex, 0, BODY_COUNT - 1)]; }

const lgfx::IFont* bold(int px) {
  int best = BOLD_SIZES[0];
  for (int s : BOLD_SIZES)
    if (s <= px) best = s;
  return get("bold-" + String(best));
}

const String& error() { return g_error; }

}  // namespace rwfont
