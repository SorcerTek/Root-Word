// Root Word - reader for the SD card data pack (see tools/FORMAT.md).
#pragma once

#include <Arduino.h>
#include <FS.h>

#include <string>
#include <vector>

struct Book {
  uint8_t index = 0;
  String osis;
  String name;
  String shortName;
  bool nt = false;
  uint16_t firstChapter = 0;  // global chapter number (0..1188)
  uint16_t chapters = 0;
};

struct Heading {
  uint32_t verse;   // global verse number
  uint8_t kind;     // 'p' psalm title, 'a' acrostic, 'c' colophon (after the verse)
  String text;
};

// One verse of a chapter, as loaded for display.
struct VerseData {
  uint32_t verse;     // global verse number
  uint16_t number;    // verse number within the chapter (1-based)
  uint8_t flags;      // VF_* from verseflags.bin
  std::string text;   // kjv.txt line
  std::string tags;   // kjv_tags.txt line
};

constexpr uint8_t VF_PARAGRAPH = 0x01;
constexpr uint8_t VF_HEADING = 0x02;
constexpr uint8_t VF_COLOPHON = 0x04;

class Pack {
 public:
  bool open(fs::FS& fs, const char* root = "/rootword");
  const String& error() const { return error_; }
  fs::FS* storage() const { return fs_; }
  const String& root() const { return root_; }

  int bookCount() const { return (int)books_.size(); }
  const Book& book(int i) const { return books_[i]; }

  // Global chapter number for a book index and 1-based chapter.
  int chapterIndex(int book, int chapter) const { return books_[book].firstChapter + chapter - 1; }
  uint32_t chapterFirstVerse(int globalChapter) const { return chapters_[globalChapter]; }
  int versesInChapter(int globalChapter) const {
    return (int)(chapters_[globalChapter + 1] - chapters_[globalChapter]);
  }

  // Load every verse of a chapter (text, tags and flags). Returns false on a read error.
  bool loadChapter(int book, int chapter, std::vector<VerseData>& out);

  // Headings attached to a verse (before it, or after it for colophons).
  void headingsFor(uint32_t verse, std::vector<const Heading*>& out) const;

  // One line of an indexed text file ("orig", "lex_greek", "lex_hebrew", ...),
  // without its newline. Returns false if it could not be read.
  bool readLine(const char* name, uint32_t line, std::string& out);

 private:
  bool readLines(const char* name, uint32_t first, uint32_t count, std::vector<std::string>& out);

  fs::FS* fs_ = nullptr;
  String root_;
  String error_;
  std::vector<Book> books_;
  std::vector<uint32_t> chapters_;
  std::vector<uint8_t> verseFlags_;
  std::vector<Heading> headings_;
};
