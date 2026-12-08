#include "reader.h"

#include "fonts.h"

namespace {

// Measure a token that is not null-terminated.
int widthOf(M5Canvas& m, const lgfx::IFont* f, const char* s, size_t len) {
  char buf[256];
  if (len > sizeof(buf) - 1) len = sizeof(buf) - 1;
  memcpy(buf, s, len);
  buf[len] = 0;
  m.setFont(f);
  return m.textWidth(buf);
}

// The flags field of one kjv_tags entry ("flags;strongs;links").
uint8_t flagsOf(const std::string& tag) {
  uint8_t style = 0;
  for (char ch : tag) {
    if (ch == ';') break;
    if (ch == 'i') style |= 1;  // S_ITALIC
    if (ch == 'r') style |= 2;  // S_RED
    if (ch == 'd') style |= 4;  // S_DIVINE
  }
  return style;
}

void splitSpaces(const std::string& s, std::vector<std::pair<size_t, size_t>>& out) {
  out.clear();
  size_t i = 0, n = s.size();
  while (i < n) {
    while (i < n && s[i] == ' ') i++;
    size_t start = i;
    while (i < n && s[i] != ' ') i++;
    if (i > start) out.emplace_back(start, i - start);
  }
}

}  // namespace

bool Reader::load(Pack& pack, int book, int chapter) {
  hiVerse_ = hiWord_ = -1;
  if (!pack.loadChapter(book, chapter, verses_)) return false;
  headingsBefore_.assign(verses_.size(), std::string());
  colophons_.assign(verses_.size(), std::string());
  std::vector<const Heading*> hs;
  for (size_t i = 0; i < verses_.size(); i++) {
    if (!(verses_[i].flags & (VF_HEADING | VF_COLOPHON))) continue;
    pack.headingsFor(verses_[i].verse, hs);
    for (auto* h : hs) {
      if (h->kind == 'c') {
        colophons_[i] = h->text.c_str();
      } else {
        if (!headingsBefore_[i].empty()) headingsBefore_[i] += '\n';
        headingsBefore_[i] += h->text.c_str();
      }
    }
  }
  const Book& b = pack.book(book);
  title_ = std::string(b.name.c_str()) + " " + std::to_string(chapter);
  return true;
}

const lgfx::IFont* Reader::fontFor(uint8_t style) const {
  if (style & S_TITLE) return fonts_[0];
  if (style & S_VNUM) return fonts_[1];
  if (style & (S_ITALIC | S_HEADING)) return fonts_[2];
  return fonts_[3];
}

void Reader::addRun(int x, int y, uint8_t style, const char* s, size_t len, int w, int verse, int word) {
  Run r;
  r.x = x;
  r.y = y;
  r.w = w;
  r.verse = verse < 0 ? NO_WORD : verse;
  r.word = word < 0 ? NO_WORD : word;
  r.style = style;
  r.len = len > 255 ? 255 : len;
  r.off = text_.size();
  text_.append(s, r.len);
  runs_.push_back(r);
}

// Lay out plain words (headings and colophons) with wrapping.
void Reader::addWords(M5Canvas& m, const std::string& s, uint8_t style, int& x, int& y, bool& lineEmpty) {
  std::vector<std::pair<size_t, size_t>> words;
  splitSpaces(s, words);
  const lgfx::IFont* f = fontFor(style);
  int space = widthOf(m, f, " ", 1);
  for (auto& w : words) {
    int ww = widthOf(m, f, s.data() + w.first, w.second);
    if (!lineEmpty && x + ww > right_) {
      x = left_;
      y += lineH_;
      lineEmpty = true;
    }
    addRun(x, y, style, s.data() + w.first, w.second);
    x += ww + space;
    lineEmpty = false;
  }
}

void Reader::layout(M5Canvas& m, int width, int sizeIndex) {
  sizeIndex_ = sizeIndex;
  fonts_[0] = rwfont::bold(40);
  fonts_[1] = rwfont::verseNumber(sizeIndex_);
  fonts_[2] = rwfont::body(sizeIndex_, rwfont::ITALIC);
  fonts_[3] = rwfont::body(sizeIndex_, rwfont::REGULAR);
  runs_.clear();
  text_.clear();
  verseY_.assign(verses_.size(), 0);

  int px = rwfont::BODY_SIZES[sizeIndex_];
  lineH_ = px * 3 / 2;
  // A column of at most COLUMN_MAX pixels, centred (lines stay readable in landscape).
  int col = std::min(width, COLUMN_MAX), off = (width - col) / 2;
  left_ = off + col / 22;
  right_ = off + col - col / 22;

  int x = left_, y = px / 2 + inset_;
  bool lineEmpty = true;
  auto newLine = [&]() {
    if (!lineEmpty) {
      x = left_;
      y += lineH_;
      lineEmpty = true;
    }
  };

  // Chapter title, centred.
  {
    const lgfx::IFont* f = fontFor(S_TITLE);
    int tw = widthOf(m, f, title_.data(), title_.size());
    addRun((width - tw) / 2, y, S_TITLE, title_.data(), title_.size());
    y += 40 + lineH_ / 2 + px / 2;
  }

  const lgfx::IFont* body = fontFor(0);
  const lgfx::IFont* ital = fontFor(S_ITALIC);
  const lgfx::IFont* vnum = fontFor(S_VNUM);
  int space = widthOf(m, body, " ", 1);
  space_ = space;
  // Verse number column: wide enough for "176" (Psalm 119), plus a gap.
  int gap = space;
  int textLeft = left_ + widthOf(m, vnum, "888", 3) + gap;
  textLeft_ = textLeft;
  // Smaller numbers sit on the text baseline instead of floating at the top.
  int vnumDrop = (px - rwfont::verseNumberSize(sizeIndex_)) * 7 / 10;

  std::vector<std::pair<size_t, size_t>> words, tags;
  for (size_t i = 0; i < verses_.size(); i++) {
    const VerseData& v = verses_[i];

    // Psalm titles and Psalm 119 section titles.
    if (!headingsBefore_[i].empty()) {
      newLine();
      if (i > 0) y += lineH_ / 3;
      size_t start = 0;
      while (start <= headingsBefore_[i].size()) {
        size_t nl = headingsBefore_[i].find('\n', start);
        if (nl == std::string::npos) nl = headingsBefore_[i].size();
        addWords(m, headingsBefore_[i].substr(start, nl - start), S_HEADING, x, y, lineEmpty);
        newLine();
        start = nl + 1;
      }
      y += lineH_ / 4;
    } else if (i > 0 && (v.flags & VF_PARAGRAPH)) {
      // A pilcrow in the KJV: start a new paragraph.
      newLine();
      y += lineH_ / 3;
    }

    verseY_[i] = y;
    splitSpaces(v.text, words);
    splitSpaces(v.tags, tags);
    std::string num = std::to_string(v.number);
    int nw = widthOf(m, vnum, num.data(), num.size());
    int lineLeft = left_;

    if (versePerLine_) {
      // Printed-Bible style: every verse starts a new line, the number sits
      // right-aligned in a column on the left, and wrapped lines line up with
      // the text rather than the number.
      newLine();
      if (i > 0 && (v.flags & VF_PARAGRAPH) && headingsBefore_[i].empty()) y += lineH_ / 4;
      verseY_[i] = y;
      lineLeft = textLeft;
      addRun(textLeft - gap - nw, y + vnumDrop, S_VNUM, num.data(), num.size(), 0, i);  // verse index: for the bookmark ribbon
      x = textLeft;
      lineEmpty = false;
    } else {
      // Paragraph style: small number inline, kept with the first word.
      int firstW = 0;
      if (!words.empty()) {
        uint8_t st = tags.empty() ? 0 : flagsOf(v.tags.substr(tags[0].first, tags[0].second));
        firstW = widthOf(m, (st & S_ITALIC) ? ital : body, v.text.data() + words[0].first, words[0].second);
      }
      if (!lineEmpty && x + nw + space / 2 + firstW > right_) {
        x = left_;
        y += lineH_;
        lineEmpty = true;
        verseY_[i] = y;
      }
      addRun(x, y, S_VNUM, num.data(), num.size(), 0, i);
      x += nw + space / 2;
      lineEmpty = false;
    }

    for (size_t k = 0; k < words.size(); k++) {
      uint8_t st = k < tags.size() ? flagsOf(v.tags.substr(tags[k].first, tags[k].second)) : 0;
      const char* w = v.text.data() + words[k].first;
      size_t wl = words[k].second;
      int ww = widthOf(m, (st & S_ITALIC) ? ital : body, w, wl);
      if (k > 0 && x + ww > right_) {
        x = lineLeft;
        y += lineH_;
      }
      addRun(x, y, st, w, wl, ww, i, k);
      x += ww + space;
    }

    // Closing notes after Paul's letters ("Written to the Romans from Corinthus...").
    if (!colophons_[i].empty()) {
      newLine();
      y += lineH_ / 3;
      addWords(m, colophons_[i], S_HEADING, x, y, lineEmpty);
      newLine();
    }
  }
  newLine();
  contentH_ = y + lineH_ * 2;
}

void Reader::render(M5Canvas& c, const Theme& t, int top, int height, int scroll, int clipTop,
                    int clipH) const {
  if (clipTop < 0) {
    clipTop = top;
    clipH = height;
  }
  c.setClipRect(0, clipTop, c.width(), clipH);
  c.setTextDatum(textdatum_t::top_left);
  char buf[256];
  const lgfx::IFont* current = nullptr;
  for (const Run& r : runs_) {
    int sy = r.y - scroll + top;
    if (sy + lineH_ < clipTop) continue;
    if (sy > clipTop + clipH + lineH_) break;  // runs are in document order
    if (sy > clipTop + clipH) continue;
    const lgfx::IFont* f = fontFor(r.style);
    if (f != current) {
      c.setFont(f);
      current = f;
    }
    if ((r.style & S_VNUM) && r.verse < marked_.size() && marked_[r.verse]) {
      // Ribbons in the left margin, on the number's line: the bookmark (red) in
      // the first place, a note (blue) in the second.
      int rx = std::max(6, left_ - 40), ry = sy + lineH_ / 10, rh = lineH_ * 2 / 3;
      for (int k = 0; k < 2; k++) {
        if (!(marked_[r.verse] & (k ? MARK_NOTE : MARK_BOOKMARK))) continue;
        int x0 = rx + k * 13;
        c.fillRect(x0, ry, 10, rh, k ? noteColor_ : t.red);
        c.fillTriangle(x0, ry + rh, x0 + 10, ry + rh, x0 + 5, ry + rh - 6, t.bg);
      }
    }
    if (r.word != NO_WORD && r.verse < hl_.size() && hl_[r.verse])  // highlighter behind the word and the space after it
      c.fillRect(r.x - space_ / 2, sy - lineH_ / 12, r.w + space_ + 1, lineH_ * 11 / 12, hl_[r.verse]);
    bool lit = r.verse == hiVerse_ && r.word == hiWord_ && r.word != NO_WORD;
    if (lit) c.fillRoundRect(r.x - space_ / 3, sy - lineH_ / 8, r.w + 2 * (space_ / 3), lineH_ * 9 / 10, 8, hiFill_);
    uint32_t col = t.text;
    if (lit) col = hiText_;
    else if (r.style & S_VNUM) col = t.verseNum;
    else if (r.style & S_HEADING) col = t.heading;
    else if ((r.style & S_RED) && redLetters_) col = t.red;
    else if (r.style & S_ITALIC) col = t.italic;
    if (!lit && hlInk_ && r.word != NO_WORD && r.verse < hl_.size() && hl_[r.verse])
      col = ((r.style & S_RED) && redLetters_) ? hlRed_ : (r.style & S_ITALIC) ? hlItalic_ : hlInk_;
    c.setTextColor(col);
    memcpy(buf, text_.data() + r.off, r.len);
    buf[r.len] = 0;
    c.drawString(buf, r.x, sy);
  }
  c.clearClipRect();
}

std::vector<int> Reader::numbersOnLine(int y) const {
  std::vector<int> out;
  for (const Run& r : runs_)
    if ((r.style & S_VNUM) && y >= r.y - lineH_ / 4 && y < r.y + lineH_) out.push_back(r.verse);
  return out;
}

int Reader::verseAt(int y) const {
  int best = 0;
  for (size_t i = 0; i < verseY_.size(); i++) {
    if (verseY_[i] <= y + lineH_ / 2) best = i;
    else break;
  }
  return best;
}

int Reader::verseY(int index) const {
  if (verseY_.empty()) return 0;
  index = constrain(index, 0, (int)verseY_.size() - 1);
  return verseY_[index];
}

bool Reader::wordAt(int x, int y, int& verse, int& word) const {
  // Words on the line under the finger; pick the one the finger is on, or the
  // nearest one if the finger is in the gap between words.
  const Run* best = nullptr;
  int bestDist = space_ * 2;
  for (const Run& r : runs_) {
    if (r.word == NO_WORD) continue;
    if (y < r.y - lineH_ / 6 || y >= r.y + lineH_ * 5 / 6) continue;
    int d = x < r.x ? r.x - x : x > r.x + r.w ? x - (r.x + r.w) : 0;
    if (d < bestDist) {
      bestDist = d;
      best = &r;
    }
  }
  if (!best) return false;
  verse = best->verse;
  word = best->word;
  return true;
}

int Reader::wordY(int verse, int word) const {
  for (const Run& r : runs_)
    if (r.verse == verse && r.word == word) return r.y;
  return -1;
}

namespace {
// The k-th space-separated item of a line.
std::string nth(const std::string& s, int k) {
  std::vector<std::pair<size_t, size_t>> parts;
  splitSpaces(s, parts);
  if (k < 0 || k >= (int)parts.size()) return std::string();
  return s.substr(parts[k].first, parts[k].second);
}
}  // namespace

std::string Reader::wordText(int verse, int word) const {
  if (verse < 0 || verse >= (int)verses_.size()) return std::string();
  return nth(verses_[verse].text, word);
}

std::string Reader::wordTag(int verse, int word) const {
  if (verse < 0 || verse >= (int)verses_.size()) return std::string();
  return nth(verses_[verse].tags, word);
}
