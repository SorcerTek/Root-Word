#include "fonts.h"

#include <esp_heap_caps.h>

#include <algorithm>
#include <map>
#include <unordered_map>
#include <vector>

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

bool loadOne(fs::FS& fs, const String& root, const String& name, size_t* bytes = nullptr) {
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
    delete l.font;
    delete l.wrapper;
    free(buf);
    return false;
  }
  g_fonts[name] = l;
  if (bytes) *bytes += n;
  return true;
}

void unloadOne(const String& name) {
  auto it = g_fonts.find(name);
  if (it == g_fonts.end()) return;
  delete it->second.font;  // also frees its glyph tables
  delete it->second.wrapper;
  free(it->second.data);
  g_fonts.erase(it);
}

// ---- Wellspring ----
const char* const WS_FONTS[] = {"ws-30", "ws-40", "ws-64"};
std::unordered_map<std::string, uint16_t> g_hebrew;  // cluster (points sorted) -> index
bool g_wsLoaded = false;
size_t g_wsBytes = 0;

bool isHebrewBase(uint32_t c) { return (c >= 0x5D0 && c <= 0x5EA) || c == 0x5BE || c == 0x5C0 || c == 0x5C3 || c == 0x5C6; }
bool isHebrewMark(uint32_t c) { return c >= 0x591 && c <= 0x5C7 && !isHebrewBase(c); }

// Read one UTF-8 character; returns its length (at least 1).
size_t nextChar(const std::string& s, size_t i, uint32_t& cp) {
  uint8_t c = s[i];
  if (c < 0x80) { cp = c; return 1; }
  size_t n = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
  if (n == 1 || i + n > s.size()) { cp = 0xFFFD; return 1; }
  cp = c & (0xFF >> (n + 1));
  for (size_t k = 1; k < n; k++) cp = (cp << 6) | (s[i + k] & 0x3F);
  return n;
}

void putChar(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out += (char)cp;
  } else if (cp < 0x800) {
    out += (char)(0xC0 | (cp >> 6));
    out += (char)(0x80 | (cp & 0x3F));
  } else {
    out += (char)(0xE0 | (cp >> 12));
    out += (char)(0x80 | ((cp >> 6) & 0x3F));
    out += (char)(0x80 | (cp & 0x3F));
  }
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

bool loadWellspring(fs::FS& fs, const String& root) {
  if (g_wsLoaded) return true;
  // hebrew.txt: one cluster per line; line n is drawn by character U+E000 + n.
  File f = fs.open(root + "/fonts/hebrew.txt", FILE_READ);
  if (!f) {
    g_error = "Missing " + root + "/fonts/hebrew.txt";
    return false;
  }
  g_hebrew.clear();
  uint16_t n = 0;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    if (line.length()) g_hebrew[std::string(line.c_str())] = n;
    n++;
  }
  f.close();
  g_wsBytes = 0;
  for (auto* name : WS_FONTS) {
    if (!loadOne(fs, root, name, &g_wsBytes)) {
      unloadWellspring();
      return false;
    }
  }
  g_wsLoaded = true;
  return true;
}

void unloadWellspring() {
  for (auto* name : WS_FONTS) unloadOne(name);
  g_hebrew.clear();
  std::unordered_map<std::string, uint16_t>().swap(g_hebrew);
  g_wsLoaded = false;
  g_wsBytes = 0;
}

bool wellspringLoaded() { return g_wsLoaded; }
size_t wellspringBytes() { return g_wsBytes; }
const lgfx::IFont* ws(bool large) { return get(large ? "ws-40" : "ws-30"); }
const lgfx::IFont* wsBig() { return get("ws-64"); }

bool hasHebrew(const std::string& s) {
  for (size_t i = 0; i < s.size();) {
    uint32_t cp;
    i += nextChar(s, i, cp);
    if (cp >= 0x5D0 && cp <= 0x5EA) return true;
  }
  return false;
}

std::string shape(const std::string& s, bool points) {
  std::string out;
  out.reserve(s.size());
  std::vector<std::string> run;  // clusters of the current Hebrew word, in reading order
  std::string cur;
  auto endCluster = [&]() {
    if (cur.empty()) return;
    // Sort the points (after the letter) by character code, as the font tool does.
    std::vector<uint32_t> cps;
    for (size_t i = 0; i < cur.size();) {
      uint32_t cp;
      i += nextChar(cur, i, cp);
      cps.push_back(cp);
    }
    if (cps.size() > 2) std::sort(cps.begin() + 1, cps.end());
    std::string key;
    for (uint32_t cp : cps) putChar(key, cp);
    run.push_back(key);
    cur.clear();
  };
  auto endRun = [&]() {
    endCluster();
    // Hebrew reads right to left: draw the last cluster first.
    for (auto it = run.rbegin(); it != run.rend(); ++it) {
      auto f = g_hebrew.find(*it);
      if (f == g_hebrew.end()) {
        uint32_t base;
        nextChar(*it, 0, base);  // unknown combination: draw the bare letter
        std::string b;
        putChar(b, base);
        f = g_hebrew.find(b);
      }
      if (f != g_hebrew.end()) putChar(out, 0xE000 + f->second);
    }
    run.clear();
  };
  for (size_t i = 0; i < s.size();) {
    uint32_t cp;
    size_t n = nextChar(s, i, cp);
    if (isHebrewBase(cp)) {
      endCluster();
      cur.assign(s, i, n);
    } else if (isHebrewMark(cp)) {
      if (points) cur.append(s, i, n);
    } else {
      endRun();
      out.append(s, i, n);
    }
    i += n;
  }
  endRun();
  return out;
}

}  // namespace rwfont
