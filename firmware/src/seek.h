// Root Word - Seek: find a passage from a question in your own words
// ("the man swallowed by a fish", "Jesus said he is God").
//
// The index is built ahead of time by tools/make_seek_index.py into
// rootword/seek/ on the SD card. Here the question's words are looked up and
// four ranked lists are joined (reciprocal rank fusion):
//   - the verses that use the question's words (BM25 weights)
//   - the verses of the topics whose titles fit best (Nave's, Torrey's), as a
//     whole and for each word on its own
//   - the verses that translate a Hebrew/Greek word the question names ("nephilim")
//   - the verses whose meaning vectors are closest to the question's words
// Then verses that hold the question's own word pairs move up, and neighbouring
// verses of one chapter are joined into one passage.
// tools/seek_query.py does the same in Python, for testing; keep them in step.
#pragma once

#include <FS.h>

#include <string>
#include <vector>

namespace seek {

struct Result {
  int book = 0;           // 0-based
  int chapter = 0;        // 1-based
  int first = 0, last = 0;  // verse numbers within the chapter
  int best = 0;           // the best verse's number
  uint32_t bestVerse = 0; // its global verse number
  std::string text;       // the best verse's text
};

// Load the index (about 9 MB, into PSRAM). Called by search() when needed.
bool load(fs::FS& fs, const String& root);
// Let go of the index.
void unload();
bool loaded();

// chapterFirst: global first verse of each chapter (Pack's chapters.bin, 1190
// entries); bookFirstChapter: each book's first global chapter. Up to 20 results.
bool search(const std::string& question, const std::vector<uint32_t>& chapterFirst,
            const std::vector<int>& bookFirstChapter, std::vector<Result>& out);

const String& error();

}  // namespace seek
