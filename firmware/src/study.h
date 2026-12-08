// Root Word - Study: ways to study the Bible, read from rootword/study on the
// SD card (one .txt file per guide, shown in file name order), and the names
// of the groups of books used by the chapter-and-verse practice.
//
// A guide file:
//
//     Title: SOAP
//     About: One line shown under the title in the list.
//     Read: Philippians 4:6-7          (optional: the passage "Try it" opens)
//     Note: Scripture:|Observation:    (optional: headings a new note starts with, split by |)
//     ---
//     Paragraphs, separated by blank lines.
//     ## A heading
//     - A list item
//
// Anyone can change the guides or add their own with a computer.
#pragma once

#include <FS.h>

#include <vector>

namespace study {

struct Guide {
  String file, title, about, read, note;
  std::vector<String> body;  // the lines after ---
};

// The guides on the card, in file name order. Empty if there are none.
std::vector<Guide> guides(fs::FS& fs, const String& root);

// "the four Gospels", "the letters of Paul"... for a book (0-based).
const char* bookGroup(int book);

}  // namespace study
