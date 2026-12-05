#include "verseref.h"

#include <cctype>

namespace verseref {
namespace {

// Lower case, letters and digits only ("1 Cor." -> "1cor").
std::string key(const std::string& s) {
  std::string k;
  for (char c : s)
    if (std::isalnum((unsigned char)c)) k += (char)std::tolower((unsigned char)c);
  return k;
}

// Common ways of writing a book that are not its name, short name or OSIS id,
// and are not the start of its name either. Keys as made by key().
struct Alias {
  const char* key;
  const char* osis;
};
const Alias ALIASES[] = {
    {"psalm", "Ps"},      {"psa", "Ps"},        {"pss", "Ps"},        {"jn", "John"},     {"jhn", "John"},
    {"mt", "Matt"},       {"mk", "Mark"},       {"mrk", "Mark"},      {"lk", "Luke"},     {"luk", "Luke"},
    {"songofsongs", "Song"}, {"canticles", "Song"}, {"sos", "Song"},   {"revelations", "Rev"},
    {"phm", "Phlm"},      {"philem", "Phlm"},   {"jdg", "Judg"},      {"jg", "Judg"},     {"dt", "Deut"},
    {"ex", "Exod"},       {"gn", "Gen"},        {"lv", "Lev"},        {"nm", "Num"},      {"qoh", "Eccl"},
    {"qoheleth", "Eccl"}, {"ezk", "Ezek"},      {"is", "Isa"},       {"jm", "Jas"},      {"rm", "Rom"},
};

// Leading "first", "second", "third", "i", "ii", "iii" become 1, 2, 3.
std::string ordinals(const std::string& lower) {
  static const char* words[][2] = {{"first ", "1 "}, {"second ", "2 "}, {"third ", "3 "},
                                   {"iii ", "3 "},   {"ii ", "2 "},     {"i ", "1 "}};
  for (auto& w : words) {
    std::string a = w[0];
    if (lower.compare(0, a.size(), a) == 0) return std::string(w[1]) + lower.substr(a.size());
  }
  return lower;
}

int findBook(const std::string& k, const std::vector<BookNames>& books) {
  if (k.empty()) return -1;
  for (size_t i = 0; i < books.size(); i++)
    if (k == key(books[i].name) || k == key(books[i].shortName) || k == key(books[i].osis)) return (int)i;
  for (const Alias& a : ALIASES)
    if (k == a.key)
      for (size_t i = 0; i < books.size(); i++)
        if (books[i].osis == a.osis) return (int)i;
  // The start of a name ("gen", "rev", "1 thes"): at least 3 characters, and
  // the first book in Bible order wins ("jud" is Judges, "jude" is Jude).
  if (k.size() >= 3)
    for (size_t i = 0; i < books.size(); i++)
      if (key(books[i].name).compare(0, k.size(), k) == 0) return (int)i;
  return -1;
}

}  // namespace

bool parse(const std::string& text, const std::vector<BookNames>& books, Ref& out) {
  std::string s;
  for (char c : text) s += (char)std::tolower((unsigned char)c);
  size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t.");
  if (a == std::string::npos) return false;
  s = ordinals(s.substr(a, b - a + 1));

  // Split: the book is everything up to the last run of digits and : . - , that
  // ends the text ("1 cor 13:4-7" -> "1 cor" and "13:4-7").
  size_t n = s.size();
  size_t i = n;
  while (i > 0) {
    char c = s[i - 1];
    if (std::isdigit((unsigned char)c) || c == ':' || c == '.' || c == '-' || c == ' ' || c == ',') i--;
    else break;
  }
  std::string bookPart = s.substr(0, i), numPart = s.substr(i);
  if (key(bookPart).empty()) return false;

  int book = findBook(key(bookPart), books);
  if (book < 0) return false;

  // Numbers: chapter [sep verse [- verse]]
  std::vector<int> nums;
  std::vector<char> seps;
  int cur = -1;
  for (char c : numPart) {
    if (std::isdigit((unsigned char)c)) {
      cur = (cur < 0 ? 0 : cur * 10) + (c - '0');
      if (cur > 999) return false;
    } else {
      if (cur >= 0) {
        nums.push_back(cur);
        cur = -1;
      }
      if (c != ' ') seps.push_back(c);
    }
  }
  if (cur >= 0) nums.push_back(cur);
  if (nums.empty() || nums.size() > 3) return false;
  for (int v : nums)
    if (v < 1) return false;

  Ref r;
  r.book = book;
  bool oneChapter = books[book].chapters == 1;
  if (nums.size() == 1) {
    if (oneChapter) {  // "Jude 3" is verse 3
      r.chapter = 1;
      r.verse = nums[0];
    } else {
      r.chapter = nums[0];
    }
  } else if (nums.size() == 2) {
    bool range = !seps.empty() && seps.back() == '-';
    if (range && oneChapter) {  // "Jude 3-5"
      r.chapter = 1;
      r.verse = nums[0];
      r.lastVerse = nums[1];
    } else if (range) {  // "Ps 23-24": chapters; go to the first
      r.chapter = nums[0];
    } else {
      r.chapter = nums[0];
      r.verse = nums[1];
    }
  } else {
    r.chapter = nums[0];
    r.verse = nums[1];
    r.lastVerse = nums[2];
  }
  if (r.lastVerse && r.lastVerse < r.verse) r.lastVerse = 0;
  out = r;
  return true;
}

}  // namespace verseref
