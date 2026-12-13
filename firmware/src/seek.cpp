#include "seek.h"

#include <esp_heap_caps.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <set>

#include "rwlog.h"

namespace seek {
namespace {

constexpr int NV = 31102;     // verses in the KJV
constexpr int K = 30;         // rank fusion constant
constexpr int DEPTH = 200;    // how deep each ranked list counts
constexpr float W_WORDS = 1.0f, W_TOPICS = 1.5f, W_WORDTOPIC = 0.7f, W_STRONG = 3.0f, W_MEANING = 0.8f;
constexpr float W_PAIR = 0.05f;   // each pair of the question's words side by side in a verse
constexpr float W_COVER = 0.06f;  // how much of the question's own words a verse holds (squared share)
constexpr size_t RERANK = 300;    // how many of the best verses the pairs and the share are checked in
constexpr int RESULTS = 20;

const char* SAID[] = {"said", "say", "says", "saying", "told", "taught", "claimed", "declared", "spoke"};
const char* WHO[] = {"jesus", "christ", "lord", "he"};
const char* STOPQ =
    " a an the and or of to in on at by for with from is are was were be been am i me my we us our you your he him his"
    " she her it its they them their this that these those what which who but if then so as not no ";
// kjv words read as modern ones when matching the question's word pairs
const char* MODERN_V[][2] = {{"thee", "you"}, {"thou", "you"}, {"thy", "your"}, {"thine", "your"}, {"ye", "you"},
                             {"charity", "love"}, {"armour", "armor"}, {"saith", "says"}, {"hath", "has"}};
const char* modernV(const std::string& w) {
  for (auto& m : MODERN_V)
    if (w == m[0]) return m[1];
  return nullptr;
}

// Everyday words -> the KJV's own, added to the question ("worry" -> "thought careful").
const char* MODERN_Q[][2] = {
    {"tomorrow", "morrow"}, {"brag", "boast vaunt"}, {"brags", "boast vaunt"}, {"bragging", "boast vaunt"},
    {"anonymous", "secret"}, {"anonymously", "secret"}, {"privately", "secret"}, {"secretly", "secret"},
    {"generous", "liberal bountiful"}, {"generosity", "liberal bountiful"}, {"scared", "afraid fear"},
    {"rooster", "cock"}, {"dad", "father"}, {"mom", "mother"}, {"worry", "thought careful"},
    {"worrying", "thought careful"}, {"anxious", "careful"}, {"anxiety", "careful"}, {"others", "men"},
    {"needy", "poor"}, {"everyone", "every man"}, {"anyone", "any man"}, {"donkey", "ass"}, {"charity", "alms"},
    {"donate", "give alms"}, {"donation", "gift alms"}, {"giving", "give"}};
// Words about the asking, not the passage ("where in the bible does it talk about ...").
const char* FILLER =
    " bible verse verses passage passages scripture scriptures talks talk talking says mentions mention mentioned"
    " find looking remember something somewhere about where part chapter tells telling story kjv ";

const char* modernQ(const std::string& w) {
  for (auto& m : MODERN_Q)
    if (w == m[0]) return m[1];
  return nullptr;
}
bool inList(const char* list, const std::string& w) { return strstr(list, (" " + w + " ").c_str()) != nullptr; }

// A rough root, so "giveth", "giving" and "gives" meet.
std::string stem(const std::string& w) {
  static const char* sufs[][2] = {{"ies", "y"}, {"eth", ""}, {"est", ""}, {"ing", ""}, {"ed", ""}, {"es", ""}, {"s", ""}};
  for (auto& s : sufs) {
    size_t n = strlen(s[0]);
    if (w.size() >= n + 3 && w.compare(w.size() - n, n, s[0]) == 0) return w.substr(0, w.size() - n) + s[1];
  }
  return w;
}
String g_error;
bool g_loaded = false;

// A whole file in PSRAM.
struct Blob {
  uint8_t* p = nullptr;
  size_t n = 0;
  bool read(fs::FS& fs, const String& path) {
    free();
    File f = fs.open(path, "r");
    if (!f) return false;
    n = f.size();
    p = (uint8_t*)heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) {
      f.close();
      n = 0;
      return false;
    }
    size_t got = 0;
    while (got < n) {
      int r = f.read(p + got, std::min<size_t>(64 * 1024, n - got));
      if (r <= 0) break;
      got += r;
    }
    f.close();
    if (got != n) {
      free();
      return false;
    }
    return true;
  }
  void free() {
    if (p) heap_caps_free(p);
    p = nullptr;
    n = 0;
  }
};

uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t rd16(const uint8_t* p) { return p[0] | (p[1] << 8); }

Blob g_vocab, g_vpost, g_tpost, g_topics, g_strong, g_wvec, g_vvec, g_red;
uint32_t g_words = 0;
const uint8_t* g_recs = nullptr;
const char* g_strs = nullptr;
int g_dims = 0;
std::vector<std::pair<std::string, std::vector<uint16_t>>> g_skeys;  // sorted
std::vector<std::pair<std::vector<std::string>, std::vector<std::string>>> g_phrases;
std::set<std::string> g_stop;
String g_root;
fs::FS* g_fs = nullptr;

// Postings: "SKP1", u32 n, u32 offs[n+1], entries of (u16 id, u8 weight)
struct Post {
  const Blob* b;
  uint32_t count() const { return rd32(b->p + 4); }
  uint32_t off(uint32_t i) const { return rd32(b->p + 8 + 4 * i); }
  const uint8_t* ents() const { return b->p + 8 + 4 * (count() + 1); }
};
// Lists: "SKT1"/"SKS1", u32 n, u32 offs[n+1], u16 entries
struct Lists {
  const Blob* b;
  uint32_t count() const { return rd32(b->p + 4); }
  uint32_t off(uint32_t i) const { return rd32(b->p + 8 + 4 * i); }
  const uint8_t* ents() const { return b->p + 8 + 4 * (count() + 1); }
};

std::vector<std::string> split(const std::string& s, char c) {
  std::vector<std::string> out;
  size_t a = 0;
  while (true) {
    size_t z = s.find(c, a);
    out.push_back(s.substr(a, z == std::string::npos ? std::string::npos : z - a));
    if (z == std::string::npos) break;
    a = z + 1;
  }
  return out;
}

bool readText(fs::FS& fs, const String& path, std::string& out) {
  Blob b;
  if (!b.read(fs, path)) return false;
  out.assign((const char*)b.p, b.n);
  b.free();
  return true;
}

// Vocabulary: binary search over the sorted words.
int findWord(const std::string& w) {
  int lo = 0, hi = (int)g_words - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    const char* s = g_strs + rd32(g_recs + 24 * mid);
    int c = strcmp(w.c_str(), s);
    if (c == 0) return mid;
    if (c < 0) hi = mid - 1;
    else lo = mid + 1;
  }
  return -1;
}

int lookup(const std::string& w) {
  int i = findWord(w);
  if (i >= 0) return i;
  static const char* sufs[][2] = {{"ies", "y"}, {"es", ""}, {"s", ""}, {"ed", ""}, {"ing", ""}, {"ly", ""}};
  for (auto& s : sufs) {
    size_t n = strlen(s[0]);
    if (w.size() >= n + 3 && w.compare(w.size() - n, n, s[0]) == 0) {
      i = findWord(w.substr(0, w.size() - n) + s[1]);
      if (i >= 0) return i;
    }
  }
  return -1;
}

std::string skeleton(std::string w) {
  if (w.size() > 5) {
    for (const char* s : {"im", "in", "es", "s"}) {
      size_t n = strlen(s);
      if (w.size() > n && w.compare(w.size() - n, n, s) == 0) {
        w.resize(w.size() - n);
        break;
      }
    }
  }
  std::string out;
  for (char c : w) {
    if (c == 'h' || c == 'y' || c == 'w') continue;
    if (!out.empty() && out.back() == c) continue;
    out += c;
  }
  return out;
}

const std::vector<uint16_t>* strongKey(const std::string& k) {
  auto it = std::lower_bound(g_skeys.begin(), g_skeys.end(), k,
                             [](const std::pair<std::string, std::vector<uint16_t>>& a, const std::string& b) {
                               return a.first < b;
                             });
  return (it != g_skeys.end() && it->first == k) ? &it->second : nullptr;
}

template <typename T>
T* psalloc(size_t n) {
  return (T*)heap_caps_calloc(n, sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

// The DEPTH best entries of a score list, best first (stable for ties).
void topIndices(const float* s, std::vector<int>& idx) {
  idx.clear();
  std::vector<int> all;
  all.reserve(4096);
  for (int i = 0; i < NV; i++)
    if (s[i] > 0) all.push_back(i);
  size_t n = std::min<size_t>(DEPTH, all.size());
  std::partial_sort(all.begin(), all.begin() + n, all.end(), [&](int a, int b) {
    return s[a] > s[b] || (s[a] == s[b] && a < b);
  });
  idx.assign(all.begin(), all.begin() + n);
}

void fuse(const float* s, float w, float* h) {
  std::vector<int> idx;
  topIndices(s, idx);
  for (size_t r = 0; r < idx.size(); r++) h[idx[r]] += w / (K + r);
}

void words(const std::string& s, std::vector<std::string>& out) {
  std::string cur;
  for (char c : s) {
    if (c >= 'a' && c <= 'z') cur += c;
    else if (!cur.empty()) {
      out.push_back(cur);
      cur.clear();
    }
  }
  if (!cur.empty()) out.push_back(cur);
}

}  // namespace

const String& error() { return g_error; }
bool loaded() { return g_loaded; }

void unload() {
  for (Blob* b : {&g_vocab, &g_vpost, &g_tpost, &g_topics, &g_strong, &g_wvec, &g_vvec, &g_red}) b->free();
  std::vector<std::pair<std::string, std::vector<uint16_t>>>().swap(g_skeys);
  g_phrases.clear();
  g_stop.clear();
  g_loaded = false;
}

bool load(fs::FS& fs, const String& root) {
  if (g_loaded) return true;
  g_fs = &fs;
  g_root = root;
  String d = root + "/seek/";
  struct F {
    Blob* b;
    const char* name;
    const char* magic;
  } files[] = {{&g_vocab, "vocab.bin", "SKV1"}, {&g_vpost, "vpost.bin", "SKP1"}, {&g_tpost, "tpost.bin", "SKP1"},
               {&g_topics, "topics.bin", "SKT1"}, {&g_strong, "strong.bin", "SKS1"}, {&g_wvec, "wvec.bin", "SKW1"},
               {&g_vvec, "vvec.bin", "SKE1"}, {&g_red, "red.bin", nullptr}};
  for (auto& f : files) {
    if (!f.b->read(fs, d + f.name)) {
      g_error = String("Seek: could not read seek/") + f.name +
                ". Copy the seek folder from the data pack into rootword on the SD card.";
      unload();
      return false;
    }
    if (f.magic && (f.b->n < 8 || memcmp(f.b->p, f.magic, 4) != 0)) {
      g_error = String("Seek: seek/") + f.name + " is not a Seek file.";
      unload();
      return false;
    }
  }
  g_words = rd32(g_vocab.p + 4);
  uint32_t recBytes = rd32(g_vocab.p + 8);
  g_recs = g_vocab.p + 12;
  g_strs = (const char*)(g_vocab.p + 12 + recBytes);
  g_dims = rd16(g_wvec.p + 8);
  if (rd32(g_vvec.p + 4) != NV || rd16(g_vvec.p + 8) != g_dims || rd32(g_wvec.p + 4) != g_words) {
    g_error = "Seek: the seek files do not belong together. Copy the whole seek folder again.";
    unload();
    return false;
  }
  std::string text;
  if (readText(fs, d + "strongk.txt", text)) {
    for (auto& line : split(text, '\n')) {
      size_t tab = line.find('\t');
      if (tab == std::string::npos) continue;
      std::vector<uint16_t> ids;
      for (auto& x : split(line.substr(tab + 1), ',')) ids.push_back((uint16_t)atoi(x.c_str()));
      g_skeys.emplace_back(line.substr(0, tab), ids);
    }
  }
  if (readText(fs, d + "phrases.txt", text)) {
    for (auto& line : split(text, '\n')) {
      size_t tab = line.find('\t');
      if (tab == std::string::npos) continue;
      std::vector<std::string> add;
      words(line.substr(tab + 1), add);
      g_phrases.emplace_back(split(line.substr(0, tab), '|'), add);
    }
  }
  if (readText(fs, d + "stop.txt", text)) {
    std::vector<std::string> ws;
    words(text, ws);
    g_stop.insert(ws.begin(), ws.end());
  }
  g_loaded = true;
  rwlog::log("Seek: index loaded (%u words), free PSRAM %u KB", (unsigned)g_words,
               (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  return true;
}

bool search(const std::string& question, const std::vector<uint32_t>& chapterFirst,
            const std::vector<int>& bookFirstChapter, std::vector<Result>& out) {
  out.clear();
  if (!g_loaded && (!g_fs || !load(*g_fs, g_root))) return false;
  uint32_t t0 = millis();

  // The question, lowercased, letters, digits and apostrophes only.
  std::string q;
  for (char c : question) {
    char l = (char)tolower((unsigned char)c);
    if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '\'') q += l;
    else if (!q.empty() && q.back() != ' ') q += ' ';
  }
  while (!q.empty() && q.back() == ' ') q.pop_back();
  std::vector<std::string> all, ws;
  words(q, all);
  for (auto& w : all)
    if (!inList(FILLER, w)) ws.push_back(w);
  std::vector<std::string> qwords;  // as typed (KJV words read as modern), for pairs and the share
  for (auto& w : ws) {
    const char* m = modernV(w);
    qwords.push_back(m ? m : w);
  }
  for (size_t i = 0, n = ws.size(); i < n; i++) {
    const char* m = modernQ(ws[i]);
    if (m) words(m, ws);
  }
  bool said = false, who = false;
  for (auto& w : ws) {
    for (auto s : SAID) said |= w == s;
    for (auto s : WHO) who |= w == s;
  }
  said = said && who;
  for (auto& p : g_phrases) {
    for (auto& alt : p.first) {
      if (!alt.empty() && q.find(alt) != std::string::npos) {
        ws.insert(ws.end(), p.second.begin(), p.second.end());
        break;
      }
    }
  }

  float* s = psalloc<float>(NV);
  float* tv = psalloc<float>(NV);
  float* sv = psalloc<float>(NV);
  float* e = psalloc<float>(NV);
  float* h = psalloc<float>(NV);
  float* tmp = psalloc<float>(NV);
  if (!s || !tv || !sv || !e || !h || !tmp) {
    for (float* p : {s, tv, sv, e, h, tmp}) heap_caps_free(p);
    g_error = "Seek: not enough memory.";
    return false;
  }

  Post vpost{&g_vpost}, tpost{&g_tpost};
  Lists topics{&g_topics}, strong{&g_strong};
  std::vector<uint32_t> termsAll;
  std::vector<std::vector<uint32_t>> perWord;
  std::vector<uint16_t> strongV;
  std::vector<int32_t> qv(g_dims, 0);
  bool anyVec = false;
  std::set<std::string> seen;
  const int8_t* W = (const int8_t*)(g_wvec.p + 10);
  for (auto& w : ws) {
    if (!seen.insert(w).second) continue;
    int hit = lookup(w);
    if (hit >= 0) {
      const uint8_t* r = g_recs + 24 * hit;
      int n = r[4];
      for (int d = 0; d < g_dims; d++) qv[d] += W[(size_t)hit * g_dims + d];
      anyVec = true;
      std::vector<uint32_t> mine;
      for (int k = 0; k < n && k < 4; k++) {
        uint32_t t = rd32(r + 8 + 4 * k);
        if (std::find(termsAll.begin(), termsAll.end(), t) == termsAll.end()) {
          termsAll.push_back(t);
          mine.push_back(t);
        }
      }
      perWord.push_back(mine);
    }
    if (w.size() >= 4 && !g_stop.count(w)) {
      const std::vector<uint16_t>* ids = strongKey(w);
      if (!ids && hit < 0 && w.size() >= 5) ids = strongKey("~" + skeleton(w));
      if (ids) {
        for (uint16_t id : *ids) {
          if (id >= strong.count()) continue;
          const uint8_t* p = strong.ents();
          for (uint32_t k = strong.off(id); k < strong.off(id + 1); k++) {
            uint16_t v = rd16(p + 2 * k);
            if (std::find(strongV.begin(), strongV.end(), v) == strongV.end()) strongV.push_back(v);
          }
        }
      }
    }
  }

  // Verse words (BM25).
  for (uint32_t t : termsAll) {
    if (t >= vpost.count()) continue;
    const uint8_t* p = vpost.ents();
    for (uint32_t k = vpost.off(t); k < vpost.off(t + 1); k++) {
      uint16_t v = rd16(p + 3 * k);
      if (v < NV) s[v] += p[3 * k + 2] / 16.0f;
    }
  }
  // Topics: the whole question.
  std::map<uint16_t, float> tsc;
  for (uint32_t t : termsAll) {
    if (t >= tpost.count()) continue;
    const uint8_t* p = tpost.ents();
    for (uint32_t k = tpost.off(t); k < tpost.off(t + 1); k++) tsc[rd16(p + 3 * k)] += p[3 * k + 2] / 16.0f;
  }
  auto topicVerses = [&](uint16_t ti, float base, float* into) {
    if (ti >= topics.count()) return;
    const uint8_t* p = topics.ents();
    int k = 0;
    for (uint32_t j = topics.off(ti); j < topics.off(ti + 1); j++, k++) {
      uint16_t v = rd16(p + 2 * j);
      if (v < NV) into[v] = std::max(into[v], base - 0.01f * k);
    }
  };
  if (!tsc.empty()) {
    std::vector<std::pair<uint16_t, float>> best(tsc.begin(), tsc.end());
    std::stable_sort(best.begin(), best.end(), [](auto& a, auto& b) { return a.second > b.second; });
    float top = best[0].second;
    for (size_t r = 0; r < best.size() && r < 25; r++) {
      if (best[r].second < 0.5f * top) break;
      topicVerses(best[r].first, best[r].second, tv);
    }
  }
  if (said) {  // "Jesus said ...": his own words first
    for (int i = 0; i < NV; i++) {
      bool red = (g_red.p[i / 8] >> (i % 8)) & 1;
      s[i] *= red ? 1.5f : 0.7f;
      tv[i] *= red ? 1.5f : 0.5f;
    }
  }
  for (size_t k = 0; k < strongV.size(); k++) sv[strongV[k]] = 1000.0f - k;
  if (anyVec) {
    const int8_t* V = (const int8_t*)(g_vvec.p + 10);
    for (int i = 0; i < NV; i++) {
      int32_t acc = 0;
      const int8_t* row = V + (size_t)i * g_dims;
      for (int d = 0; d < g_dims; d++) acc += row[d] * qv[d];
      e[i] = acc > 0 ? (float)acc : 0.0f;
    }
  }
  fuse(s, W_WORDS, h);
  fuse(tv, W_TOPICS, h);
  fuse(sv, W_STRONG, h);
  fuse(e, W_MEANING, h);
  // Topics for each word on its own (its two best topics).
  for (auto& mine : perWord) {
    std::map<uint16_t, float> wsc;
    for (uint32_t t : mine) {
      if (t >= tpost.count()) continue;
      const uint8_t* p = tpost.ents();
      for (uint32_t k = tpost.off(t); k < tpost.off(t + 1); k++) wsc[rd16(p + 3 * k)] += p[3 * k + 2] / 16.0f;
    }
    if (wsc.empty()) continue;
    std::vector<std::pair<uint16_t, float>> best(wsc.begin(), wsc.end());
    std::stable_sort(best.begin(), best.end(), [](auto& a, auto& b) { return a.second > b.second; });
    memset(tmp, 0, sizeof(float) * NV);
    for (size_t r = 0; r < best.size() && r < 2; r++) topicVerses(best[r].first, 10.0f - r, tmp);
    fuse(tmp, W_WORDTOPIC, h);
  }

  // Read verse texts straight from kjv.idx / kjv.txt.
  File idx = g_fs->open(g_root + "/kjv.idx", "r");
  File txt = g_fs->open(g_root + "/kjv.txt", "r");
  auto verseText = [&](uint32_t v, std::string& t) {
    t.clear();
    if (!idx || !txt) return false;
    uint8_t b[8];
    idx.seek(v * 4);
    if (idx.read(b, 8) != 8) return false;
    uint32_t a = rd32(b), z = rd32(b + 4);
    if (z <= a || z - a > 4000) return false;
    t.resize(z - a);
    txt.seek(a);
    if (txt.read((uint8_t*)&t[0], z - a) != (int)(z - a)) return false;
    while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
    return true;
  };

  // The question's own word pairs, side by side in a verse, and how much of the
  // question's own words a verse holds.
  std::vector<std::pair<std::string, std::string>> pairs;
  for (size_t i = 0; i + 1 < qwords.size(); i++) {
    bool sa = inList(STOPQ, qwords[i]), sb = inList(STOPQ, qwords[i + 1]);
    if (!(sa && sb)) pairs.emplace_back(qwords[i], qwords[i + 1]);
  }
  std::sort(pairs.begin(), pairs.end());
  pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
  std::vector<std::string> cw;                    // the question's own words, as roots
  std::vector<std::vector<std::string>> cwAlt;    // and their KJV stand-ins
  for (auto& w : qwords) {
    if (inList(STOPQ, w) || w.size() <= 2) continue;
    std::string r = stem(w);
    if (std::find(cw.begin(), cw.end(), r) != cw.end()) continue;
    cw.push_back(r);
    std::vector<std::string> alt;
    if (const char* m = modernQ(w)) {
      std::vector<std::string> mw;
      words(m, mw);
      for (auto& x : mw) alt.push_back(stem(x));
    }
    cwAlt.push_back(alt);
  }
  std::vector<int> order;
  for (int i = 0; i < NV; i++)
    if (h[i] > 0) order.push_back(i);
  auto byScore = [&](int a, int b) { return h[a] > h[b] || (h[a] == h[b] && a < b); };
  size_t nTop = std::min<size_t>(RERANK, order.size());
  std::partial_sort(order.begin(), order.begin() + nTop, order.end(), byScore);
  if (!pairs.empty() || !cw.empty()) {
    std::string t;
    std::vector<float> add(nTop, 0.0f);
    for (size_t r = 0; r < nTop; r++) {
      int v = order[r];
      if (!verseText(v, t)) continue;
      std::string low;
      for (char c : t) low += (char)tolower((unsigned char)c);
      std::vector<std::string> vw;
      words(low, vw);
      for (auto& w : vw)
        if (const char* m = modernV(w)) w = m;
      int n = 0;
      for (auto& pr : pairs) {
        for (size_t i = 0; i + 1 < vw.size(); i++) {
          if (vw[i] == pr.first && vw[i + 1] == pr.second) {
            n++;
            break;
          }
        }
      }
      add[r] += W_PAIR * n;
      if (!cw.empty()) {
        std::set<std::string> vs;
        for (auto& w : vw) vs.insert(stem(w));
        int got = 0;
        for (size_t k = 0; k < cw.size(); k++) {
          bool hit = vs.count(cw[k]) > 0;
          for (auto& x : cwAlt[k]) hit = hit || vs.count(x) > 0;
          got += hit;
        }
        float share = (float)got / cw.size();
        add[r] += W_COVER * share * share;
      }
    }
    for (size_t r = 0; r < nTop; r++) h[order[r]] += add[r];
  }
  nTop = std::min<size_t>(300, order.size());
  std::partial_sort(order.begin(), order.begin() + nTop, order.end(), byScore);

  // Group neighbouring verses of one chapter into passages.
  auto locate = [&](uint32_t v, int& book, int& chapter, int& verse) {
    int gc = (int)(std::upper_bound(chapterFirst.begin(), chapterFirst.end(), v) - chapterFirst.begin()) - 1;
    book = (int)(std::upper_bound(bookFirstChapter.begin(), bookFirstChapter.end(), gc) - bookFirstChapter.begin()) - 1;
    chapter = gc - bookFirstChapter[book] + 1;
    verse = (int)(v - chapterFirst[gc]) + 1;
  };
  struct G {
    int book, chapter, lo, hi;
    uint32_t best;
    float score;
  };
  std::vector<G> groups;
  for (size_t r = 0; r < nTop; r++) {
    int v = order[r];
    int b, c, vn;
    locate(v, b, c, vn);
    bool merged = false;
    for (auto& g : groups) {
      if (g.book == b && g.chapter == c && vn >= g.lo - 3 && vn <= g.hi + 3) {
        g.lo = std::min(g.lo, vn);
        g.hi = std::max(g.hi, vn);
        g.score += 0.15f * h[v];
        merged = true;
        break;
      }
    }
    if (!merged && groups.size() < (size_t)RESULTS * 2) groups.push_back({b, c, vn, vn, (uint32_t)v, h[v]});
  }
  std::stable_sort(groups.begin(), groups.end(), [](const G& a, const G& b) { return a.score > b.score; });
  for (size_t i = 0; i < groups.size() && i < (size_t)RESULTS; i++) {
    Result res;
    res.book = groups[i].book;
    res.chapter = groups[i].chapter;
    res.first = groups[i].lo;
    res.last = groups[i].hi;
    res.bestVerse = groups[i].best;
    int b, c, vn;
    locate(groups[i].best, b, c, vn);
    res.best = vn;
    verseText(groups[i].best, res.text);
    out.push_back(res);
  }
  if (idx) idx.close();
  if (txt) txt.close();
  for (float* p : {s, tv, sv, e, h, tmp}) heap_caps_free(p);
  rwlog::log("Seek: \"%s\": %u results in %u ms", question.c_str(), (unsigned)out.size(),
               (unsigned)(millis() - t0));
  return true;
}

}  // namespace seek
