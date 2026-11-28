#include "pack.h"

namespace {

String path(const String& root, const char* name) { return root + "/" + name; }

bool readAll(fs::FS& fs, const String& p, std::vector<uint8_t>& out) {
  File f = fs.open(p, FILE_READ);
  if (!f) return false;
  size_t n = f.size();
  out.resize(n);
  size_t got = f.read(out.data(), n);
  f.close();
  return got == n;
}

uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

// Split a line on a separator character.
std::vector<String> split(const String& s, char sep) {
  std::vector<String> parts;
  int start = 0;
  for (int i = 0; i <= (int)s.length(); i++) {
    if (i == (int)s.length() || s[i] == sep) {
      parts.push_back(s.substring(start, i));
      start = i + 1;
    }
  }
  return parts;
}

}  // namespace

bool Pack::open(fs::FS& fs, const char* root) {
  fs_ = &fs;
  root_ = root;
  books_.clear();
  chapters_.clear();
  headings_.clear();

  // manifest.txt: check the format version.
  File m = fs.open(path(root_, "manifest.txt"), FILE_READ);
  if (!m) {
    error_ = "The rootword folder was not found on the SD card.";
    return false;
  }
  bool formatOk = false;
  while (m.available()) {
    String line = m.readStringUntil('\n');
    line.trim();
    if (line == "format=1") formatOk = true;
  }
  m.close();
  if (!formatOk) {
    error_ = "The data pack on the SD card is a different version. Rebuild it with build_datapack.py.";
    return false;
  }

  // books.tsv
  File b = fs.open(path(root_, "books.tsv"), FILE_READ);
  if (!b) {
    error_ = "books.tsv is missing.";
    return false;
  }
  while (b.available()) {
    String line = b.readStringUntil('\n');
    if (line.length() == 0 || line[0] == '#') continue;
    auto f = split(line, '\t');
    if (f.size() < 7) continue;
    Book bk;
    bk.index = f[0].toInt();
    bk.osis = f[1];
    bk.name = f[2];
    bk.shortName = f[3];
    bk.nt = f[4] == "NT";
    bk.firstChapter = f[5].toInt();
    bk.chapters = f[6].toInt();
    books_.push_back(bk);
  }
  b.close();

  std::vector<uint8_t> raw;
  if (!readAll(fs, path(root_, "chapters.bin"), raw) || raw.size() < 8) {
    error_ = "chapters.bin is missing.";
    return false;
  }
  chapters_.resize(raw.size() / 4);
  for (size_t i = 0; i < chapters_.size(); i++) chapters_[i] = le32(&raw[i * 4]);

  if (!readAll(fs, path(root_, "verseflags.bin"), verseFlags_)) {
    error_ = "verseflags.bin is missing.";
    return false;
  }

  File h = fs.open(path(root_, "headings.txt"), FILE_READ);
  if (h) {
    while (h.available()) {
      String line = h.readStringUntil('\n');
      auto f = split(line, '\t');
      if (f.size() < 3) continue;
      Heading hd;
      hd.verse = f[0].toInt();
      hd.kind = f[1] == "psalm" ? 'p' : f[1] == "acrostic" ? 'a' : 'c';
      hd.text = f[2];
      headings_.push_back(hd);
    }
    h.close();
  }

  if (books_.size() != 66 || chapters_.size() != 1190) {
    error_ = "The data pack looks incomplete. Copy the rootword folder to the SD card again.";
    return false;
  }
  return true;
}

bool Pack::readLines(const char* name, uint32_t first, uint32_t count, std::vector<std::string>& out) {
  out.clear();
  String base = path(root_, name);
  File idx = fs_->open(base + ".idx", FILE_READ);
  File txt = fs_->open(base + ".txt", FILE_READ);
  if (!idx || !txt) return false;

  std::vector<uint8_t> offs((count + 1) * 4);
  idx.seek(first * 4);
  if (idx.read(offs.data(), offs.size()) != offs.size()) return false;
  uint32_t start = le32(&offs[0]);
  uint32_t end = le32(&offs[count * 4]);

  std::string buf;
  buf.resize(end - start);
  txt.seek(start);
  if (txt.read((uint8_t*)&buf[0], buf.size()) != buf.size()) return false;

  for (uint32_t i = 0; i < count; i++) {
    uint32_t a = le32(&offs[i * 4]) - start;
    uint32_t z = le32(&offs[(i + 1) * 4]) - start;
    if (z > a && buf[z - 1] == '\n') z--;  // drop the newline
    out.emplace_back(buf, a, z - a);
  }
  return true;
}

bool Pack::loadChapter(int book, int chapter, std::vector<VerseData>& out) {
  out.clear();
  int gc = chapterIndex(book, chapter);
  uint32_t first = chapters_[gc];
  uint32_t count = versesInChapter(gc);
  std::vector<std::string> text, tags;
  if (!readLines("kjv", first, count, text)) return false;
  if (!readLines("kjv_tags", first, count, tags)) tags.assign(count, std::string());
  out.resize(count);
  for (uint32_t i = 0; i < count; i++) {
    out[i].verse = first + i;
    out[i].number = i + 1;
    out[i].flags = first + i < verseFlags_.size() ? verseFlags_[first + i] : 0;
    out[i].text = std::move(text[i]);
    out[i].tags = std::move(tags[i]);
  }
  return true;
}

bool Pack::readLine(const char* name, uint32_t line, std::string& out) {
  std::vector<std::string> lines;
  if (!readLines(name, line, 1, lines) || lines.empty()) return false;
  out = std::move(lines[0]);
  return true;
}

void Pack::headingsFor(uint32_t verse, std::vector<const Heading*>& out) const {
  out.clear();
  for (auto& h : headings_) {
    if (h.verse == verse) out.push_back(&h);
  }
}
