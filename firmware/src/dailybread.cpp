#include "dailybread.h"

#include <Preferences.h>
#include <esp_random.h>

#include "fonts.h"

namespace dailybread {
namespace {

String g_error;

// Soft card colours, one picked per draw like the coloured cards in the loaf.
// Day: pale tints on the paper background. Night: dim tints on the dark one.
constexpr uint32_t DAY_CARDS[] = {0xF5E1DCu, 0xDFEAF2u, 0xE2EED9u, 0xF4ECCBu, 0xEAE2F1u, 0xF6E3CFu};
constexpr uint32_t NIGHT_CARDS[] = {0x30231Fu, 0x1E2830u, 0x22291Du, 0x2C2817u, 0x28222Fu, 0x2E2419u};
constexpr int CARD_COLOURS = sizeof(DAY_CARDS) / sizeof(DAY_CARDS[0]);

std::string lower(std::string s) {
  for (auto& ch : s) ch = tolower((unsigned char)ch);
  return s;
}

// Book index for a name as people write it ("1 John", "Psalm", "Song of Solomon").
int findBook(Pack& pack, const std::string& name) {
  std::string n = lower(name);
  if (n == "psalm") n = "psalms";
  for (int i = 0; i < pack.bookCount(); i++) {
    const Book& b = pack.book(i);
    if (n == lower(b.name.c_str()) || n == lower(b.shortName.c_str()) || n == lower(b.osis.c_str())) return i;
  }
  return -1;
}

// "Proverbs 3:5-6" -> book, chapter, first and last verse. False if it is not
// a reference to verses that exist.
bool parse(Pack& pack, const std::string& ref, Verse& v) {
  size_t sp = ref.rfind(' ');
  if (sp == std::string::npos) return false;
  v.book = findBook(pack, ref.substr(0, sp));
  if (v.book < 0) return false;
  int c = 0, a = 0, b = 0;
  int n = sscanf(ref.c_str() + sp + 1, "%d:%d-%d", &c, &a, &b);
  if (n < 2) return false;
  if (n < 3) b = a;
  if (c < 1 || c > pack.book(v.book).chapters) return false;
  int count = pack.versesInChapter(pack.chapterIndex(v.book, c));
  if (a < 1 || b < a || b > count) return false;
  v.chapter = c;
  v.first = a;
  v.last = b;
  return true;
}

std::string referenceOf(Pack& pack, const Verse& v) {
  const Book& b = pack.book(v.book);
  std::string name = b.name.c_str();
  if (name == "Psalms") name = "Psalm";
  std::string r = name + " " + std::to_string(v.chapter) + ":" + std::to_string(v.first);
  if (v.last > v.first) r += "\xE2\x80\x93" + std::to_string(v.last);  // en dash
  return r;
}

uint32_t randomBelow(uint32_t n) { return n ? esp_random() % n : 0; }

}  // namespace

const String& error() { return g_error; }

bool draw(Pack& pack, bool wholeBible, Verse& out) {
  g_error = "";
  Preferences p;
  p.begin("rootword", true);
  uint32_t last = p.getUInt("db_last", 0xFFFFFFFFu);
  p.end();

  Verse v;
  uint32_t pick = 0;
  if (wholeBible) {
    const Book& lastBook = pack.book(pack.bookCount() - 1);
    // chapters.bin ends with one entry past the last chapter: the verse count.
    uint32_t total = pack.chapterFirstVerse(lastBook.firstChapter + lastBook.chapters);
    do pick = randomBelow(total);
    while (pick == last && total > 1);
    // Global verse number -> book, chapter, verse.
    for (int bi = pack.bookCount() - 1; bi >= 0; bi--) {
      if (pack.chapterFirstVerse(pack.book(bi).firstChapter) > pick) continue;
      v.book = bi;
      for (int c = pack.book(bi).chapters; c >= 1; c--) {
        uint32_t first = pack.chapterFirstVerse(pack.chapterIndex(bi, c));
        if (first <= pick) {
          v.chapter = c;
          v.first = v.last = (int)(pick - first) + 1;
          break;
        }
      }
      break;
    }
  } else {
    File f = pack.storage()->open(pack.root() + "/dailybread.txt", FILE_READ);
    if (!f) {
      g_error = "dailybread.txt is not in the rootword folder on the SD card";
      return false;
    }
    std::vector<std::string> refs;
    while (f.available()) {
      String line = f.readStringUntil('\n');
      line.trim();
      if (line.isEmpty() || line[0] == '#') continue;
      refs.emplace_back(line.c_str());
    }
    f.close();
    if (refs.empty()) {
      g_error = "dailybread.txt has no verses in it";
      return false;
    }
    // A few tries, in case a line was mistyped.
    bool ok = false;
    for (int tries = 0; tries < 8 && !ok; tries++) {
      do pick = randomBelow(refs.size());
      while (pick == last && refs.size() > 1);
      ok = parse(pack, refs[pick], v);
      if (!ok) Serial.printf("Root Word: Daily Bread skipped \"%s\"\n", refs[pick].c_str());
    }
    if (!ok) {
      g_error = "dailybread.txt has no verses Root Word can read";
      return false;
    }
  }

  uint32_t first = pack.chapterFirstVerse(pack.chapterIndex(v.book, v.chapter)) + v.first - 1;
  for (int k = 0; k <= v.last - v.first; k++) {
    std::string line;
    if (!pack.readLine("kjv", first + k, line)) {
      g_error = "the verse could not be read from the SD card";
      return false;
    }
    if (!v.text.empty()) v.text += ' ';
    v.text += line;
  }
  v.reference = referenceOf(pack, v);
  v.colour = (int)randomBelow(CARD_COLOURS);
  out = v;

  p.begin("rootword", false);
  p.putUInt("db_last", pick);
  p.end();
  return true;
}

// ---------------------------------------------------------------- the card

namespace {
constexpr int HEAD_H = 40;  // "Daily Bread" and the close button (no picture)
constexpr int ICON_MAX_H = 96;  // the picture is shown at most this tall
constexpr int REF_H = 44;   // the reference line
}  // namespace

bool Card::loadIcon(fs::FS& fs, const String& root) {
  freeIcon();
  File f = fs.open(root + "/dailybread.png", "r");
  if (!f) return false;
  size_t n = f.size();
  if (n < 33 || n > 512 * 1024) {
    f.close();
    return false;
  }
  png_.resize(n);
  bool ok = f.read(png_.data(), n) == n;
  f.close();
  // Width and height from the PNG header (IHDR, big endian).
  auto be32 = [&](size_t o) { return (int)((png_[o] << 24) | (png_[o + 1] << 16) | (png_[o + 2] << 8) | png_[o + 3]); };
  if (!ok || memcmp(png_.data() + 1, "PNG", 3) != 0) {
    freeIcon();
    return false;
  }
  iconW_ = be32(16);
  iconH_ = be32(20);
  if (iconW_ <= 0 || iconH_ <= 0 || iconW_ > 400 || iconH_ > ICON_MAX_H) {
    freeIcon();
    return false;
  }
  return true;
}

void Card::freeIcon() {
  std::vector<uint8_t>().swap(png_);
  iconW_ = iconH_ = 0;
  if (icon_) {
    icon_->deleteSprite();
    delete icon_;
    icon_ = nullptr;
  }
  iconFill_ = 0xFFFFFFFFu;
}

int Card::layout(M5Canvas& m, int width, int sizeIndex) {
  width_ = width;
  margin_ = width / 22;
  pad_ = 26;
  // A step smaller than the chapter text, so the card does not crowd it.
  int step = sizeIndex > 0 ? sizeIndex - 1 : 0;
  font_ = rwfont::body(step, rwfont::REGULAR);
  lineH_ = rwfont::BODY_SIZES[step] * 7 / 5;
  int maxW = width - 2 * margin_ - 2 * pad_;

  lines_.clear();
  m.setFont(font_);
  std::string line;
  size_t i = 0, n = verse_.text.size();
  while (i < n) {
    while (i < n && verse_.text[i] == ' ') i++;
    size_t start = i;
    while (i < n && verse_.text[i] != ' ') i++;
    if (i == start) break;
    std::string word = verse_.text.substr(start, i - start);
    std::string test = line.empty() ? word : line + " " + word;
    if (!line.empty() && m.textWidth(test.c_str()) > maxW) {
      lines_.push_back(line);
      line = word;
    } else {
      line = test;
    }
  }
  if (!line.empty()) lines_.push_back(line);

  headH_ = hasIcon() ? iconH_ : HEAD_H;
  boxH_ = pad_ + headH_ + 10 + (int)lines_.size() * lineH_ + 6 + REF_H + pad_ - 10;
  height_ = 18 + boxH_ + 10;
  return height_;
}

void Card::render(M5Canvas& c, const Theme& t, bool night, int y, int clipTop, int clipH) const {
  if (y + height_ < clipTop || y > clipTop + clipH) return;
  c.setClipRect(0, clipTop, c.width(), clipH);
  int x = margin_, w = width_ - 2 * margin_, top = y + 18;
  uint32_t fill = (night ? NIGHT_CARDS : DAY_CARDS)[verse_.colour % CARD_COLOURS];
  c.fillRoundRect(x, top, w, boxH_, 18, fill);
  c.drawRoundRect(x, top, w, boxH_, 18, t.line);

  // Header: the loaf picture (if any) and "Daily Bread" on the left, × on the right.
  int titleX = x + pad_;
  int midY = top + pad_ + headH_ / 2 - (hasIcon() ? 0 : 6);
  if (hasIcon()) {
    if (!icon_ || iconFill_ != fill) {  // draw it once on this card colour
      if (!icon_) {
        icon_ = new M5Canvas();
        icon_->setPsram(true);
        icon_->setColorDepth(16);
        if (!icon_->createSprite(iconW_, iconH_)) {
          delete icon_;
          icon_ = nullptr;
        }
      }
      if (icon_) {
        icon_->fillSprite(fill);
        icon_->drawPng(png_.data(), png_.size(), 0, 0);
        iconFill_ = fill;
      }
    }
    if (icon_) {
      icon_->pushSprite(&c, x + pad_ - 6, top + pad_ - 6);
      titleX = x + pad_ - 6 + iconW_ + 14;
    }
  }
  c.setTextDatum(textdatum_t::middle_left);
  c.setFont(rwfont::bold(hasIcon() ? 30 : 26));
  c.setTextColor(t.verseNum);
  c.drawString("Daily Bread", titleX, midY);
  c.setTextDatum(textdatum_t::middle_center);
  c.setFont(rwfont::bold(36));
  c.setTextColor(t.heading);
  c.drawString("\xC3\x97", x + w - pad_ - 14, midY - 2);  // ×

  // The verse.
  c.setTextDatum(textdatum_t::top_left);
  c.setFont(font_);
  c.setTextColor(t.text);
  int ly = top + pad_ + headH_ + 10;
  for (auto& l : lines_) {
    c.drawString(l.c_str(), x + pad_, ly);
    ly += lineH_;
  }

  // The reference, on the right; tapping the card opens it.
  std::string ref = verse_.reference + "  \xE2\x80\xBA";  // >
  c.setTextDatum(textdatum_t::middle_right);
  c.setFont(rwfont::bold(26));
  c.setTextColor(t.verseNum);
  c.drawString(ref.c_str(), x + w - pad_, ly + 6 + REF_H / 2 - 4);
  c.setTextDatum(textdatum_t::top_left);
  c.clearClipRect();
}

Card::Hit Card::hit(int x, int y) const {
  int bx = margin_, bw = width_ - 2 * margin_, top = 18;
  if (y < top || y >= top + boxH_ || x < bx || x >= bx + bw) return NONE;
  // A generous corner for the close button (fingers are wide).
  if (x >= bx + bw - pad_ - 80 && y < top + pad_ + headH_ + 20) return CLOSE;
  return OPEN;
}

}  // namespace dailybread
