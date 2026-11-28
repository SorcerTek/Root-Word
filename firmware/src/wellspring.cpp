#include "wellspring.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "fonts.h"

namespace wellspring {
namespace {

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (size_t i = 0; i <= s.size(); i++) {
    if (i == s.size() || s[i] == sep) {
      out.emplace_back(s, start, i - start);
      start = i + 1;
    }
  }
  return out;
}

void add(std::string& out, const char* part) {
  if (!part || !*part) return;
  if (!out.empty()) out += ' ';
  out += part;
}

// ---------------------------------------------------------------- Greek grammar

const char* greekCase(char c) {
  switch (c) {
    case 'N': return "nominative";
    case 'G': return "genitive";
    case 'D': return "dative";
    case 'A': return "accusative";
    case 'V': return "vocative";
  }
  return nullptr;
}
const char* number(char c) { return c == 'S' ? "singular" : c == 'P' ? "plural" : nullptr; }
const char* greekGender(char c) {
  return c == 'M' ? "masculine" : c == 'F' ? "feminine" : c == 'N' ? "neuter" : nullptr;
}
const char* person(char c) {
  return c == '1' ? "1st person" : c == '2' ? "2nd person" : c == '3' ? "3rd person" : nullptr;
}

// "NSM" -> "nominative singular masculine"
std::string caseNumGender(const std::string& s) {
  std::string out;
  if (s.size() >= 1) add(out, greekCase(s[0]));
  if (s.size() >= 2) add(out, number(s[1]));
  if (s.size() >= 3) add(out, greekGender(s[2]));
  return out;
}

const char* greekExtra(const std::string& s) {
  if (s == "C") return "comparative";
  if (s == "S") return "superlative";
  if (s == "T") return "title";
  if (s == "L") return "name of a place";
  if (s == "P") return "name of a person";
  if (s == "LG" || s == "PG") return "name of a people";
  if (s == "N") return "negative";
  if (s == "I") return "interrogative";
  return nullptr;
}

std::string greekVerb(const std::vector<std::string>& p) {
  if (p.size() < 2) return "verb";
  std::string tvm = p[1];
  std::string out = "verb,";
  size_t i = 0;
  bool second = false;
  if (i < tvm.size() && tvm[i] == '2') {
    second = true;
    i++;
  }
  const char* tense = nullptr;
  switch (i < tvm.size() ? tvm[i] : 0) {
    case 'P': tense = "present"; break;
    case 'I': tense = "imperfect"; break;
    case 'F': tense = second ? "second future" : "future"; break;
    case 'A': tense = second ? "second aorist" : "aorist"; break;
    case 'R': tense = second ? "second perfect" : "perfect"; break;
    case 'L': tense = second ? "second pluperfect" : "pluperfect"; break;
  }
  i++;
  const char* voice = nullptr;
  switch (i < tvm.size() ? tvm[i] : 0) {
    case 'A': voice = "active"; break;
    case 'M': voice = "middle"; break;
    case 'P': voice = "passive"; break;
    case 'E': voice = "middle or passive"; break;
    case 'D': voice = "middle (deponent)"; break;
    case 'O': voice = "passive (deponent)"; break;
    case 'N': voice = "middle or passive (deponent)"; break;
    case 'Q': voice = "impersonal active"; break;
  }
  i++;
  const char* mood = nullptr;
  char m = i < tvm.size() ? tvm[i] : 0;
  switch (m) {
    case 'I': mood = "indicative"; break;
    case 'S': mood = "subjunctive"; break;
    case 'O': mood = "optative"; break;
    case 'M': mood = "imperative"; break;
    case 'N': mood = "infinitive"; break;
    case 'P': mood = "participle"; break;
    case 'R': mood = "imperative participle"; break;
  }
  if (!tense && !voice && !mood) return "verb";
  add(out, tense);
  add(out, voice);
  add(out, mood);
  if (p.size() >= 3) {
    const std::string& q = p[2];
    if (m == 'P' || m == 'R') {
      out += ",";
      add(out, caseNumGender(q).c_str());
    } else if (q.size() >= 2) {
      out += ",";
      add(out, person(q[0]));
      add(out, number(q[1]));
    }
  }
  return out;
}

const char* greekPronoun(char c) {
  switch (c) {
    case 'P': return "personal pronoun";
    case 'R': return "relative pronoun";
    case 'D': return "demonstrative pronoun";
    case 'I': return "interrogative pronoun";
    case 'X': return "indefinite pronoun";
    case 'K': return "correlative pronoun";
    case 'Q': return "correlative or interrogative pronoun";
    case 'C': return "reciprocal pronoun";
    case 'F': return "reflexive pronoun";
    case 'S': return "possessive pronoun";
  }
  return nullptr;
}

// ---------------------------------------------------------------- Hebrew grammar

const char* hebGender(char c) {
  switch (c) {
    case 'm': return "masculine";
    case 'f': return "feminine";
    case 'b': case 'c': return "common";
  }
  return nullptr;
}
const char* hebNumber(char c) {
  switch (c) {
    case 's': return "singular";
    case 'p': return "plural";
    case 'd': return "dual";
  }
  return nullptr;
}
const char* hebState(char c) {
  switch (c) {
    case 'a': return "absolute";
    case 'c': return "construct";
    case 'd': return "determined";
  }
  return nullptr;
}

const char* hebStem(char c, bool aramaic) {
  switch (c) {
    case 'q': return aramaic ? "Peal" : "Qal";
    case 'N': return "Niphal";
    case 'p': return aramaic ? "Pael" : "Piel";
    case 'P': return "Pual";
    case 'h': return aramaic ? "Haphel" : "Hiphil";
    case 'H': return "Hophal";
    case 't': return aramaic ? "Hithpeel" : "Hithpael";
    case 'o': return "Polel";
    case 'O': return "Polal";
    case 'r': return "Hithpolel";
    case 'm': return "Poel";
    case 'M': return "Poal";
    case 'k': return "Palel";
    case 'K': return "Pulal";
    case 'Q': return "Qal passive";
    case 'l': return "Pilpel";
    case 'L': return "Polpal";
    case 'f': return "Hithpalpel";
    case 'D': return "Nithpael";
    case 'j': return "Pealal";
    case 'i': return "Pilel";
    case 'u': return "Hothpaal";
    case 'c': return "Tiphil";
    case 'v': return "Hishtaphel";
    case 'w': return "Nithpalel";
    case 'y': return "Nithpoel";
    case 'z': return "Hithpoel";
    case 'a': return "Aphel";
    case 'e': return "Hithpaal";
  }
  return nullptr;
}

const char* hebConjugation(char c) {
  switch (c) {
    case 'p': return "perfect";
    case 'q': return "perfect with waw (sequential)";
    case 'i': return "imperfect";
    case 'w': return "imperfect with waw (sequential)";
    case 'h': return "cohortative";
    case 'j': return "jussive";
    case 'v': return "imperative";
    case 'r': return "participle";
    case 's': return "passive participle";
    case 'a': return "infinitive absolute";
    case 'c': return "infinitive construct";
    case 'u': return "imperfect with waw";
  }
  return nullptr;
}

// person/gender/number (+ state), e.g. "3ms" or "msa"
std::string hebPGN(const std::string& s, size_t i) {
  std::string out;
  if (i < s.size() && s[i] >= '1' && s[i] <= '3') add(out, person(s[i++]));
  if (i < s.size()) add(out, hebGender(s[i++]));
  if (i < s.size()) add(out, hebNumber(s[i++]));
  if (i < s.size()) add(out, hebState(s[i++]));
  return out;
}

std::string hebSegment(const std::string& s, bool aramaic) {
  if (s.empty()) return "";
  std::string out;
  char k = s[0];
  char t = s.size() > 1 ? s[1] : 0;
  switch (k) {
    case 'V': {
      char conj = s.size() > 2 ? s[2] : 0;
      out = "verb,";
      add(out, hebStem(t, aramaic));
      add(out, hebConjugation(conj));
      if (conj == 'a' || conj == 'c') return out;  // infinitives have no person
      std::string pgn = hebPGN(s, 3);
      if (!pgn.empty()) out += ", " + pgn;
      return out;
    }
    case 'N': {
      if (t == 'c') out = "noun";
      else if (t == 'g') out = "noun (people or nation)";
      else if (t == 't') out = "noun (title)";
      else if (t == 'p') {
        char u = s.size() > 2 ? s[2] : 0;
        out = u == 'l' ? "name of a place" : u == 't' ? "name (title)" : "personal name";
        return out;
      } else out = "noun";
      std::string pgn = hebPGN(s, 2);
      if (!pgn.empty()) out += ", " + pgn;
      return out;
    }
    case 'A': {
      out = t == 'c' ? "number" : t == 'o' ? "ordinal number" : t == 'g' ? "adjective (people or nation)" : "adjective";
      std::string pgn = hebPGN(s, 2);
      if (!pgn.empty()) out += ", " + pgn;
      return out;
    }
    case 'P': {
      out = t == 'p' ? "personal pronoun" : t == 'd' ? "demonstrative pronoun" : t == 'i' ? "interrogative pronoun"
          : t == 'f' ? "indefinite pronoun" : t == 'r' ? "relative pronoun" : "pronoun";
      std::string pgn = hebPGN(s, 2);
      if (!pgn.empty()) out += ", " + pgn;
      return out;
    }
    case 'S': {
      if (t == 'd') return "suffix: toward";
      if (t == 'h') return "suffix: extra he";
      if (t == 'n') return "suffix: extra nun";
      out = "suffix";
      std::string pgn = hebPGN(s, 2);
      if (!pgn.empty()) out += " (" + pgn + ")";
      return out;
    }
    case 'R': return t == 'd' ? "preposition + the" : "preposition";
    case 'C': return "and";
    case 'c': return "and (sequential)";
    case 'D': return "adverb";
    case 'T': {
      switch (t) {
        case 'd': return "the";
        case 'o': return "object marker";
        case 'n': return "negative";
        case 'i': return "question marker";
        case 'j': return "interjection";
        case 'm': return "demonstrative";
        case 'r': return "relative (who, which)";
        case 'a': return "affirmation";
        case 'e': return "exhortation";
        case 'c': return "conjunction";
      }
      return "particle";
    }
  }
  return "";
}

// ---------------------------------------------------------------- page building

struct OrigWord {
  std::string text, translit, strong, morph, gloss;
};

std::string clean(const std::string& s) {
  std::string out;
  for (char c : s) {
    if (c == '<' || c == '>') continue;
    out += c;
  }
  if (out == "obj.") out = "(marks the object of the verb)";
  return out;
}

// Drop punctuation stuck to the end of a Greek or Hebrew word for display.
std::string bare(std::string s) {
  static const char* const tails[] = {",", ".", ";", ":", "\xCD\xBE" /* ; */, "\xCE\x87" /* · */, "\xD7\x83" /* ׃ */};
  bool again = true;
  while (again && !s.empty()) {
    again = false;
    for (auto* t : tails) {
      size_t n = strlen(t);
      if (s.size() > n && s.compare(s.size() - n, n, t) == 0) {
        s.resize(s.size() - n);
        again = true;
      }
    }
  }
  return s;
}

int strongNumber(const std::string& code, char& lang) {
  lang = code.empty() ? 0 : code[0];
  int n = 0;
  for (size_t i = 1; i < code.size() && isdigit((unsigned char)code[i]); i++) n = n * 10 + (code[i] - '0');
  return n;
}

}  // namespace

std::string greekGrammar(const std::string& codeIn) {
  std::string code = codeIn.substr(0, codeIn.find(' '));  // "CONJ + G1565" (two words written as one)
  auto p = split(code, '-');
  if (p.empty() || p[0].empty()) return "";
  const std::string& k = p[0];
  if (k == "V") return greekVerb(p);
  if (k == "ADV") return "adverb";
  if (k == "CONJ") return "conjunction";
  if (k == "COND") return "conditional (if)";
  if (k == "PREP") return "preposition";
  if (k == "INJ") return "interjection";
  if (k == "PRT") return p.size() > 1 && p[1] == "N" ? "particle (not)" : p.size() > 1 && p[1] == "I" ? "particle (question)" : "particle";
  if (k == "HEB") return "Hebrew word";
  if (k == "ARAM") return "Aramaic word";
  std::string out;
  if (k == "N") out = "noun";
  else if (k == "A") out = "adjective";
  else if (k == "T") out = "article (the)";
  else if (k.size() == 1 && greekPronoun(k[0])) out = greekPronoun(k[0]);
  else return "";
  if (p.size() >= 2) {
    std::string f = p[1];
    std::string detail;
    // Pronouns may start with a person (P-1GS) or, for possessives, person and
    // possessor number (S-1SGSN).
    if (!f.empty() && f[0] >= '1' && f[0] <= '3') {
      add(detail, person(f[0]));
      f = f.substr(1);
      if (k == "S" && !f.empty()) {
        std::string owner = number(f[0]) ? std::string("(of ") + (f[0] == 'S' ? "one" : "many") + ")" : "";
        add(detail, owner.c_str());
        f = f.substr(1);
      }
    }
    if (f == "PRI") add(detail, "proper name, not declined");
    else if (f == "NUI") add(detail, "number, not declined");
    else if (f == "LI" || f == "OI") add(detail, "not declined");
    else add(detail, caseNumGender(f).c_str());
    if (!detail.empty()) out += ", " + detail;
  }
  if (p.size() >= 3) {
    const char* x = greekExtra(p[2]);
    if (x) out += std::string(" (") + x + ")";
  }
  return out;
}

std::string hebrewGrammar(const std::string& code) {
  if (code.size() < 2) return "";
  bool aramaic = code[0] == 'A';
  std::string out;
  for (auto& seg : split(code.substr(1), '/')) {
    std::string d = hebSegment(seg, aramaic);
    if (d.empty()) continue;
    if (!out.empty()) out += " + ";
    out += d;
  }
  if (!out.empty() && aramaic) out = "Aramaic: " + out;
  return out;
}

void build(Pack& pack, const Word& w, Doc& doc, bool large, bool points) {
  doc.clear();
  const lgfx::IFont* text = rwfont::ws(large);
  const lgfx::IFont* big = rwfont::wsBig();
  const lgfx::IFont* label = rwfont::bold(large ? 30 : 26);
  auto shaped = [&](const std::string& s) { return rwfont::shape(s, points); };

  auto f = split(w.tag, ';');
  std::string flags = f.size() > 0 ? f[0] : "";
  std::string strongs = f.size() > 1 ? f[1] : "";
  std::string links = f.size() > 2 ? f[2] : "";

  // The English word, in curly quotes, as the page title.
  std::string word = w.english;
  while (!word.empty() && strchr(",.;:!?)'\"", word.back())) word.pop_back();
  while (!word.empty() && strchr("('\"", word.front())) word.erase(0, 1);
  doc.para("\xE2\x80\x9C" + word + "\xE2\x80\x9D", rwfont::bold(40), Doc::ACCENT, 0, true);

  // Original words this English word translates.
  std::vector<OrigWord> orig;
  std::string line;
  if (pack.readLine("orig", w.verse, line)) {
    for (auto& item : split(line, '\t')) {
      auto p = split(item, '|');
      if (p.size() >= 5) orig.push_back({p[0], p[1], p[2], p[3], p[4]});
    }
  }
  std::vector<const OrigWord*> linked;
  for (auto& l : split(links, ',')) {
    int k = atoi(l.c_str());
    if (k >= 1 && k <= (int)orig.size()) linked.push_back(&orig[k - 1]);
  }

  std::vector<std::string> shown;  // Strong's numbers already given a dictionary entry
  auto dictionary = [&](const std::string& strong) {
    char lang;
    int n = strongNumber(strong, lang);
    if (n <= 0 || (lang != 'G' && lang != 'H')) return;
    for (auto& s : shown)
      if (s == strong) return;
    shown.push_back(strong);
    std::string entry;
    if (!pack.readLine(lang == 'G' ? "lex_greek" : "lex_hebrew", n, entry) || entry.empty()) return;
    auto e = split(entry, '|');  // lemma|translit|pronunciation|definition|KJV|derivation
    auto field = [&](size_t i) { return i < e.size() ? e[i] : std::string(); };
    doc.para(std::string("Strong's ") + lang + std::to_string(n), label, Doc::MUTED, 28);
    std::string head = field(0);
    if (!field(1).empty()) head += "  " + field(1);
    if (!field(2).empty()) head += "  (" + field(2) + ")";
    doc.para(shaped(head), text, Doc::ACCENT, 6);
    if (!field(3).empty()) doc.para(shaped(field(3)), text, Doc::BODY, 10);
    if (!field(4).empty()) doc.para(shaped("In the KJV: " + field(4)), text, Doc::BODY, 10);
    if (!field(5).empty()) doc.para(shaped("Origin: " + field(5)), text, Doc::MUTED, 10);
  };

  bool first = true;
  for (auto* o : linked) {
    if (!first) doc.rule(28);
    first = false;
    bool hebrew = !o->strong.empty() && o->strong[0] == 'H';
    doc.para(shaped(bare(o->text)), big, Doc::BODY, 24, true);
    std::string say = o->translit;
    if (!o->strong.empty()) say += "   \xC2\xB7   " + o->strong;  // ·
    doc.para(shaped(say), text, Doc::MUTED, 4, true);
    if (!o->gloss.empty()) doc.para("Here it means: " + shaped(clean(o->gloss)), text, Doc::BODY, 20);
    std::string g = hebrew ? hebrewGrammar(o->morph) : greekGrammar(o->morph);
    if (!g.empty()) {
      g[0] = toupper(g[0]);
      doc.para(g + ".", text, Doc::BODY, 10);
    }
    dictionary(o->strong);
  }
  if (linked.empty()) {
    // No word in the Greek or Hebrew: show the dictionary entries of any Strong's numbers.
    bool any = false;
    for (auto& s : split(strongs, ',')) {
      if (s.empty()) continue;
      size_t before = shown.size();
      dictionary(s);
      any |= shown.size() > before;
    }
    if (!any) {
      std::string why = flags.find('i') != std::string::npos
                            ? "This word is in italics in the KJV. The translators added it so the English "
                              "reads well; there is no Greek or Hebrew word behind it."
                            : "There is no Greek or Hebrew word linked to this English word.";
      doc.para(why, text, Doc::MUTED, 24);
    }
  }
}

}  // namespace wellspring
