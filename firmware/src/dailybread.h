// Root Word - Daily Bread: one verse drawn at random each time Root Word
// starts, shown on a card above the chapter text. (After the "Daily Bread"
// loaf of verse cards: pull one out and read it.)
//
// The verses come from rootword/dailybread.txt on the SD card, one reference
// per line ("Psalm 23:1", "Proverbs 3:5-6"), or from the whole Bible when the
// "Any verse in the Bible" switch is on. See tools/FORMAT.md.
#pragma once

#include <FS.h>
#include <M5Unified.h>

#include <string>
#include <vector>

#include "pack.h"
#include "ui.h"

namespace dailybread {

struct Verse {
  int book = -1;
  int chapter = 0;
  int first = 0, last = 0;  // verse numbers within the chapter
  std::string text;         // the verses, joined with spaces
  std::string reference;    // "Proverbs 3:5-6"
  int colour = 0;           // which card colour
};

// Draw a verse. wholeBible: any verse of the Bible instead of dailybread.txt.
// Avoids the verse drawn last time. Returns false (see error()) if nothing
// could be read.
bool draw(Pack& pack, bool wholeBible, Verse& out);
const String& error();

// The card above the chapter text.
class Card {
 public:
  void set(const Verse& v) { verse_ = v; }
  // The loaf picture beside "Daily Bread" (rootword/dailybread.png on the SD
  // card). Without the file the card has no picture. freeIcon() lets go of it.
  bool loadIcon(fs::FS& fs, const String& root);
  void freeIcon();
  bool hasIcon() const { return !png_.empty(); }
  const Verse& verse() const { return verse_; }
  // Break the verse into lines for a page `width` wide; sizeIndex follows the
  // reader's text size. Returns the height the card takes, gap below included.
  int layout(M5Canvas& measure, int width, int sizeIndex);
  int height() const { return height_; }
  // Draw the card with its top at canvas row `y`, only inside rows
  // [clipTop, clipTop + clipH).
  void render(M5Canvas& c, const Theme& t, bool night, int y, int clipTop, int clipH) const;
  // What a tap at card position (x, y) (0,0 = top left of the card) hits.
  enum Hit { NONE, CLOSE, OPEN };
  Hit hit(int x, int y) const;

 private:
  Verse verse_;
  std::vector<std::string> lines_;
  const lgfx::IFont* font_ = nullptr;
  int lineH_ = 40, width_ = 0, height_ = 0, boxH_ = 0, margin_ = 0, pad_ = 0;
  int headH_ = 40;  // header row: taller when there is a picture
  std::vector<uint8_t> png_;
  int iconW_ = 0, iconH_ = 0;
  // The picture drawn once on the card's colour, so scrolling only copies it.
  mutable M5Canvas* icon_ = nullptr;
  mutable uint32_t iconFill_ = 0xFFFFFFFFu;
};

}  // namespace dailybread
