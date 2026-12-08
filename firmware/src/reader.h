// Root Word - lays out and draws one chapter of the KJV.
#pragma once

#include <M5Unified.h>

#include <string>
#include <vector>

#include "pack.h"
#include "ui.h"

class Reader {
 public:
  // Load a chapter from the pack. Call layout() afterwards.
  bool load(Pack& pack, int book, int chapter);
  // Break the chapter into lines for the given width and body size step.
  void layout(M5Canvas& measure, int width, int sizeIndex);
  // Draw the part of the chapter that is visible in the window [top, top+height).
  // clipTop/clipH limit drawing to a strip of that window (used while scrolling,
  // when only the newly uncovered rows need drawing). -1 means the whole window.
  void render(M5Canvas& c, const Theme& t, int top, int height, int scroll, int clipTop = -1,
              int clipH = -1) const;

  int contentHeight() const { return contentH_; }
  // Which verse (0-based within the chapter) is at document position y.
  int verseAt(int y) const;
  // Document position of a verse (0-based within the chapter).
  int verseY(int index) const;

  // true: one verse per line with numbers in a left margin column (like a printed Bible).
  // false: verses run on as paragraphs with small inline numbers.
  void setVersePerLine(bool on) { versePerLine_ = on; }
  bool versePerLine() const { return versePerLine_; }
  // Space left free above the chapter title (for the Daily Bread card). Call layout() afterwards.
  void setTopInset(int px) { inset_ = px; }
  // Words of Jesus in red (true) or in the normal text colour.
  void setRedLetters(bool on) { redLetters_ = on; }

  // Which word is at document position (x, y)? Gives the verse (0-based within
  // the chapter) and the word's position in that verse. False if no word is there.
  bool wordAt(int x, int y, int& verse, int& word) const;
  // A verse of the loaded chapter, and one of its words and kjv_tags entries.
  const VerseData& verse(int index) const { return verses_[index]; }
  std::string wordText(int verse, int word) const;
  std::string wordTag(int verse, int word) const;
  // Document position (top of its line) of a word, or -1 if it is not in the chapter.
  int wordY(int verse, int word) const;
  int lineHeight() const { return lineH_; }
  // Draw a coloured box behind one word (verse < 0: none).
  void setHighlight(int verse, int word) {
    hiVerse_ = verse;
    hiWord_ = word;
  }
  // Ribbons by the verse numbers (by index in the chapter): MARK_BOOKMARK (red)
  // and MARK_NOTE (blue, in its own colour), both may be set.
  enum : uint8_t { MARK_BOOKMARK = 1, MARK_NOTE = 2 };
  void setMarked(const std::vector<uint8_t>& m) { marked_ = m; }
  void setNoteColor(uint32_t c) { noteColor_ = c; }
  // Highlighted verses: the colour behind each verse's words (0: none).
  void setHighlights(const std::vector<uint32_t>& h) { hl_ = h; }
  // Text colours on a highlighted verse (text 0: the theme's colours).
  void setHighlightInk(uint32_t text, uint32_t italic, uint32_t red) {
    hlInk_ = text;
    hlItalic_ = italic;
    hlRed_ = red;
  }
  // Right edge of the left margin (the verse number column in one-verse-per-line
  // mode): a tap left of it is on the ribbons, not on a word.
  int marginRight() const { return versePerLine_ ? textLeft_ : left_; }
  // Verses (index in the chapter) whose number is on the line at document y.
  std::vector<int> numbersOnLine(int y) const;
  // Colours of the highlight box and of the word drawn on it.
  void setHighlightColors(uint32_t fill, uint32_t text) {
    hiFill_ = fill;
    hiText_ = text;
  }
  int highlightVerse() const { return hiVerse_; }
  int highlightWord() const { return hiWord_; }

 private:
  enum : uint8_t { S_ITALIC = 1, S_RED = 2, S_DIVINE = 4, S_VNUM = 8, S_HEADING = 16, S_TITLE = 32 };
  struct Run {
    int32_t y;
    int16_t x;
    int16_t w;       // width in pixels
    uint8_t style;
    uint8_t len;
    uint32_t off;
    uint16_t verse;  // for words of a verse: verse index and word index
    uint16_t word;   // (NO_WORD for titles, verse numbers and headings)
  };
  static constexpr uint16_t NO_WORD = 0xFFFF;

  const lgfx::IFont* fontFor(uint8_t style) const;
  void addWords(M5Canvas& m, const std::string& s, uint8_t style, int& x, int& y, bool& lineEmpty);
  void addRun(int x, int y, uint8_t style, const char* s, size_t len, int w = 0, int verse = -1, int word = -1);

  std::vector<VerseData> verses_;
  std::vector<std::string> headingsBefore_;  // per verse, joined with '\n'
  std::vector<std::string> colophons_;
  std::string title_;
  std::vector<Run> runs_;
  std::vector<int32_t> verseY_;
  std::string text_;
  bool versePerLine_ = true;
  bool redLetters_ = true;
  int hiVerse_ = -1, hiWord_ = -1;
  uint32_t hiFill_ = 0xFF8C1Au, hiText_ = 0x111111u;
  std::vector<uint8_t> marked_;
  std::vector<uint32_t> hl_;
  uint32_t noteColor_ = 0x2F6FD6u;
  uint32_t hlInk_ = 0, hlItalic_ = 0, hlRed_ = 0;
  int textLeft_ = 0;
  int space_ = 8;
  int sizeIndex_ = 2;
  int lineH_ = 50;
  int left_ = 24, right_ = 696;
  static constexpr int COLUMN_MAX = 900;
  int contentH_ = 0;
  int inset_ = 0;
  // Fonts looked up once per layout (title, verse number, italic, regular), so
  // drawing does no name lookups.
  const lgfx::IFont* fonts_[4] = {nullptr, nullptr, nullptr, nullptr};
};
