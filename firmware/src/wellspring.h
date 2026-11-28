// Root Word - Wellspring: the Greek or Hebrew behind an English word.
//
// Tapping a word in the reader opens a word study: the original word, how to
// say it, what it means in this verse, its grammar, and its entry in Strong's
// dictionary. Everything is read from the SD card when the word is tapped, so
// Wellspring keeps nothing in memory except its fonts (see rwfont::loadWellspring).
#pragma once

#include <string>

#include "doc.h"
#include "pack.h"

namespace wellspring {

struct Word {
  uint32_t verse;       // global verse number
  bool nt;              // New Testament (Greek) or Old Testament (Hebrew)
  std::string english;  // the word as printed in the KJV
  std::string tag;      // its kjv_tags entry: "flags;strongs;links"
};

// Fill `doc` with the word study. large: bigger text; points: Hebrew vowel points.
void build(Pack& pack, const Word& w, Doc& doc, bool large, bool points);

// Spell out a grammar code, e.g. "V-AAI-3S" -> "verb, aorist active indicative,
// 3rd person singular" (Greek) or "HVqp3ms" -> "verb, Qal perfect, 3rd person
// masculine singular" (Hebrew). Returns "" if the code is not understood.
std::string greekGrammar(const std::string& code);
std::string hebrewGrammar(const std::string& code);

}  // namespace wellspring
