// Root Word - read a Bible reference typed in Seek ("John 3:16", "1 Cor 13",
// "Ps 23:1-3", "Jude 3"). Plain C++ with no Arduino code, so it can be tested
// on a computer.
#pragma once

#include <string>
#include <vector>

namespace verseref {

struct BookNames {
  std::string name;   // "1 Corinthians"
  std::string shortName;  // "1 Cor"
  std::string osis;   // "1Cor"
  int chapters = 0;
};

struct Ref {
  int book = -1;     // index into the book list
  int chapter = 0;   // 1-based
  int verse = 0;     // 1-based, 0: the whole chapter
  int lastVerse = 0; // end of a range ("1-3"), else 0
};

// Returns true if the whole text is a reference to a book of the list. The
// chapter and verses are not checked against the book: the caller does that.
// Anything else (words to seek) returns false.
bool parse(const std::string& text, const std::vector<BookNames>& books, Ref& out);

}  // namespace verseref
