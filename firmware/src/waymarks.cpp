#include "waymarks.h"

#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "cores.h"
#include "fonts.h"
#include "rwlog.h"

#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#endif

namespace waymarks {
namespace {

using mapview::TILE;

enum Kind : uint8_t { TOWN, REGION, MOUNTAIN, RIVER, WATER, ISLAND, VALLEY, OTHER };
const char* KINDS[] = {"town", "region", "mountain", "river", "water", "island", "valley", "place"};

struct Mark {        // a place, as much as drawing it needs
  uint32_t line;     // where its line starts in places.txt
  float x, y;        // on the world map, 0 to 1 (x < 0: not known)
  uint16_t verses;   // how many verses name it
  Kind kind;
  uint8_t sure;      // 3 agreed, 2 likely, 1 one of several guesses, 0 not known
  int16_t label;     // where its name's picture was last seen in g_labels
};

constexpr uint32_t NONE = 0xFFFFFFFFu;
struct Tile {
  uint32_t key = NONE;
  bool busy = false;  // the reader is filling it
  uint32_t used = 0;
  uint16_t* px = nullptr;
};

struct Label {
  int place;
  bool chosen;
  uint32_t used;
  int16_t w, h;
  uint8_t* mask;
};

struct Shown {
  int16_t x0, y0, x1, y1;
  int16_t place;
};

constexpr int MAX_TILES = 96;    // 128 KB each
constexpr size_t SPARE = 3 << 20;  // PSRAM the tiles leave alone
constexpr int MAX_LABELS = 220;  // about 12 KB each
constexpr int LABEL_W = 640, LABEL_H = 64, PAD = 4;

String g_error;
bool g_open = false, g_night = false;
int g_plate = -1;             // the old map shown, or -1 for the Bible lands
Pack* g_pack = nullptr;
File g_file;
uint32_t* g_index = nullptr;  // key, offset, length for each tile, in key order
uint32_t g_tiles = 0;
char* g_text = nullptr;       // places.txt
Mark* g_marks = nullptr;
uint16_t* g_fame = nullptr;   // places, those in the most verses first
int g_places = 0;
uint8_t* g_jpg = nullptr;
size_t g_jpgSize = 0;
std::vector<Tile> g_cache;
std::vector<Label> g_labels;
std::vector<uint32_t> g_want;  // tiles to read, the most useful last
std::vector<uint32_t> g_next;  // tiles that may be needed soon

// Reading and unpacking a tile takes longer than a frame, so the other core does it.
struct Job {
  uint32_t key;
  int tile;       // where in g_cache it goes
  bool night, shown, ok;
  enum State : int { FREE, WAITING, DONE };
  std::atomic<int> state{FREE};
};
constexpr int JOBS = 3;
Job g_jobs[JOBS];
int g_post = 0, g_take = 0;    // the next job to hand out, and the next to come back

// The land as last drawn, kept so that dragging only draws what comes into view. It
// wraps around: the map pixel (x, y) is at (x mod width, y mod height).
struct Land {
  uint16_t* px = nullptr;
  int w = 0, h = 0;
  float zoom = -1;
  mapview::Rect have{0, 0, 0, 0};  // the part that is drawn, in map pixels
};
Land g_land;

// One tile's place on the map as shown, and the picture that fills it.
struct Piece {
  mapview::Rect to;     // in map pixels
  const uint16_t* src;  // null: nothing yet
  int sx, sy, size;
  bool rough;           // a coarser picture, until its own has been read
};
std::vector<Piece> g_pieces;
int g_edge = 0;                // the map is this many pixels across
std::vector<const uint16_t*> g_arrived;  // tiles read since the last frame
bool g_more = false;           // the last frame left something to finish
std::vector<Shown> g_shown;
uint32_t g_clock = 0;
M5Canvas g_scratch;           // names are written here first
M5Canvas g_tileCanvas;        // and tiles unpacked here

mapview::View g_view;
int g_top = 0, g_covered = 0;
int g_chosen = -1;
Place g_place;
std::vector<std::pair<float, float>> g_others;  // the other places it may have been
float g_zoomTo = 0;           // a button's zoom under way (0: none)

void* big(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

// A whole file in PSRAM, with a 0 after it.
char* load(const char* name, size_t& size) {
  File f = g_pack->storage()->open(g_pack->root() + "/" + name, FILE_READ);
  if (!f) {
    g_error = String(name) + " is missing";
    return nullptr;
  }
  size = f.size();
  char* p = (char*)big(size + 1);
  if (p && f.read((uint8_t*)p, size) == size) {
    p[size] = 0;
    return p;
  }
  free(p);
  g_error = String(name) + (p ? " could not be read" : ": not enough memory");
  return nullptr;
}

std::vector<std::string> split(const std::string& s, char by) {
  std::vector<std::string> out;
  size_t at = 0;
  while (at <= s.size()) {
    size_t e = s.find(by, at);
    if (e == std::string::npos) e = s.size();
    out.push_back(s.substr(at, e - at));
    at = e + 1;
  }
  return out;
}

std::string lineAt(uint32_t start) {
  const char* p = g_text + start;
  const char* e = strchr(p, '\n');
  return e ? std::string(p, e - p) : std::string(p);
}

bool parseMarks(size_t size) {
  g_places = 0;
  for (size_t i = 0; i < size; i++) g_places += g_text[i] == '\n';
  g_marks = (Mark*)big(sizeof(Mark) * g_places);
  g_fame = (uint16_t*)big(sizeof(uint16_t) * g_places);
  if (!g_marks || !g_fame) return false;
  uint32_t at = 0;
  for (int i = 0; i < g_places; i++) {
    auto f = split(lineAt(at), '|');
    if (f.size() < 5) return false;
    Mark& m = g_marks[i];
    m.line = at;
    m.kind = OTHER;
    for (int k = 0; k < 8; k++)
      if (f[1] == KINDS[k]) m.kind = (Kind)k;
    m.sure = (uint8_t)atoi(f[2].c_str());
    m.x = m.y = -1;
    m.label = -1;
    size_t comma = f[3].find(',');
    if (comma != std::string::npos) {
      m.x = (float)mapview::worldX(atof(f[3].c_str()));
      m.y = (float)mapview::worldY(atof(f[3].c_str() + comma + 1));
    }
    m.verses = (uint16_t)(std::count(f[4].begin(), f[4].end(), ',') + 1);
    g_fame[i] = (uint16_t)i;
    at += strchr(g_text + at, '\n') - (g_text + at) + 1;
  }
  std::stable_sort(g_fame, g_fame + g_places,
                   [](uint16_t a, uint16_t b) { return g_marks[a].verses > g_marks[b].verses; });
  return true;
}

inline uint32_t keyOf(int z, int x, int y) {
  if (g_plate >= 0) z += g_plate * 8;  // each old map has eight levels of its own
  return (uint32_t)z << 24 | (uint32_t)x << 12 | (uint32_t)y;
}

// Where a tile is in the file, or null.
const uint32_t* findTile(uint32_t key) {
  uint32_t lo = 0, hi = g_tiles;
  while (lo < hi) {
    uint32_t mid = (lo + hi) / 2;
    if (g_index[mid * 3] < key) lo = mid + 1;
    else hi = mid;
  }
  return lo < g_tiles && g_index[lo * 3] == key ? &g_index[lo * 3] : nullptr;
}

const uint16_t* cached(uint32_t key) {
  for (auto& t : g_cache)
    if (t.key == key) {
      t.used = g_clock;
      return t.px;
    }
  return nullptr;
}

// Read and unpack one tile (on the other core).
bool readTile(uint32_t key, uint16_t* px, bool night) {
  const uint32_t* e = findTile(key);
  if (!e || e[2] > 256 * 1024) return false;
  if (e[2] > g_jpgSize) {
    free(g_jpg);
    g_jpg = (uint8_t*)big(e[2]);
    g_jpgSize = g_jpg ? e[2] : 0;
    if (!g_jpg) return false;
  }
  if (!g_file.seek(e[1]) || g_file.read(g_jpg, e[2]) != e[2]) return false;
  if (!g_tileCanvas.drawJpg(g_jpg, e[2], 0, 0)) return false;
  memcpy(px, g_tileCanvas.getBuffer(), TILE * TILE * 2);
  if (night) mapview::nightTile(px, TILE * TILE);
  return true;
}

void runJob(Job& j) {
  j.ok = readTile(j.key, g_cache[j.tile].px, j.night);
  j.state.store(Job::DONE, std::memory_order_release);
}

#ifdef ESP_PLATFORM
SemaphoreHandle_t g_jobReady = nullptr;
void readerTask(void*) {
  for (int n = 0;; n = (n + 1) % JOBS) {
    xSemaphoreTake(g_jobReady, portMAX_DELAY);
    runJob(g_jobs[n]);
  }
}
// Started with the first map, then kept (it sleeps when there is nothing to read).
bool startReader() {
  static bool ready = false;
  if (ready) return true;
  if (!g_jobReady) g_jobReady = xSemaphoreCreateCounting(JOBS, 0);
  return ready = g_jobReady && xTaskCreatePinnedToCore(readerTask, "maptiles", 16384, nullptr, 1, nullptr, 0) == pdPASS;
}
void handOver(Job&) { xSemaphoreGive(g_jobReady); }
void waitForReader() { delay(1); }
#else
bool startReader() { return true; }
void handOver(Job& j) { runJob(j); }
void waitForReader() {}
#endif

// A tile to read into: a new one while there is memory, else the one that was needed
// longest ago, but never one that is on the screen.
int freeTile() {
  if ((int)g_cache.size() < MAX_TILES && (g_cache.size() < 40 || heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > SPARE)) {
    Tile t;
    t.px = (uint16_t*)big(TILE * TILE * 2);
    if (t.px) {
      g_cache.push_back(t);
      return (int)g_cache.size() - 1;
    }
  }
  int best = -1;
  for (int i = 0; i < (int)g_cache.size(); i++)
    if (!g_cache[i].busy && g_cache[i].used < g_clock && (best < 0 || g_cache[i].used < g_cache[best].used)) best = i;
  return best;
}

Job* jobFor(uint32_t key) {
  for (auto& j : g_jobs)
    if (j.state.load() != Job::FREE && j.key == key) return &j;
  return nullptr;
}

// Take back what has been read. True if any of it belongs on the screen.
bool collect() {
  bool any = false;
  while (g_jobs[g_take].state.load(std::memory_order_acquire) == Job::DONE) {
    Job& j = g_jobs[g_take];
    Tile& t = g_cache[j.tile];
    t.busy = false;
    if (j.ok && j.night == g_night) {
      t.key = j.key;
      t.used = g_clock;
      g_arrived.push_back(t.px);
      any |= j.shown;
    }
    j.state = Job::FREE;
    g_take = (g_take + 1) % JOBS;
  }
  return any;
}

void post(uint32_t key, bool shown) {
  if (jobFor(key) || !findTile(key)) return;
  for (auto& t : g_cache)
    if (t.key == key) return;
  int tile = freeTile();
  if (tile < 0) return;
  g_cache[tile].key = NONE;
  g_cache[tile].busy = true;
  Job& j = g_jobs[g_post];
  j.key = key;
  j.tile = tile;
  j.night = g_night;
  j.shown = shown;
  j.state = Job::WAITING;
  g_post = (g_post + 1) % JOBS;
  handOver(j);
}

bool isArea(Kind k) { return k == REGION || k == VALLEY || k == RIVER || k == WATER; }

// The picture of a place's name. make: false only looks for one that is ready.
const Label* label(int place, bool chosen, bool make) {
  Mark& m = g_marks[place];
  if (chosen) {
    for (auto& l : g_labels)
      if (l.place == place && l.chosen) {
        l.used = g_clock;
        return &l;
      }
  } else if (m.label >= 0 && m.label < (int)g_labels.size() && g_labels[m.label].place == place && !g_labels[m.label].chosen) {
    g_labels[m.label].used = g_clock;
    return &g_labels[m.label];
  }
  if (!make) return nullptr;
  std::string s = g_text + m.line;
  s.resize(s.find('|'));
  if (m.sure == 1 && !chosen) s += " ?";
  g_scratch.setFont(chosen                                ? rwfont::bold(36)
                    : m.verses > 60                       ? rwfont::bold(30)
                    : isArea(m.kind)                      ? rwfont::body(1, rwfont::ITALIC)
                                                          : rwfont::body(1, rwfont::REGULAR));
  int w = std::min(LABEL_W, (int)g_scratch.textWidth(s.c_str()) + 2 * PAD);
  int h = std::min(LABEL_H, (int)g_scratch.fontHeight() + 2 * PAD);
  g_scratch.fillRect(0, 0, w, h, 0u);
  g_scratch.setTextColor(0xFFFFFFu);
  g_scratch.setTextDatum(textdatum_t::top_left);
  g_scratch.drawString(s.c_str(), PAD, PAD);
  Label l{place, chosen, g_clock, (int16_t)w, (int16_t)h, (uint8_t*)big(w * h)};
  if (!l.mask) return nullptr;
  mapview::makeMask((const uint16_t*)g_scratch.getBuffer(), LABEL_W, w, h, l.mask);
  if ((int)g_labels.size() >= MAX_LABELS) {
    auto old = std::min_element(g_labels.begin(), g_labels.end(),
                                [](const Label& a, const Label& b) { return a.used < b.used; });
    free(old->mask);
    *old = l;
    if (!chosen) m.label = (int16_t)(old - g_labels.begin());
    return &*old;
  }
  g_labels.push_back(l);
  if (!chosen) m.label = (int16_t)(g_labels.size() - 1);
  return &g_labels.back();
}

std::string modernName(const std::string& spot) {
  auto f = split(spot, ',');
  std::string s;
  for (size_t i = 3; i < f.size(); i++) s += (i > 3 ? "," : "") + f[i];
  return s.empty() ? "the place shown" : s;
}

// ---- fingers
bool g_down = false, g_drag = false, g_pinch = false, g_wasPinch = false;
bool g_onMap = false;  // the touch began on the map, not on the header or the panel
int g_startX = 0, g_startY = 0, g_lastX = 0, g_lastY = 0;
float g_lastDist = 0;
float g_velX = 0, g_velY = 0;  // pixels per ms
uint32_t g_lastMs = 0;

}  // namespace

std::vector<Mention> inVerse(Pack& pack, uint32_t verse) {
  std::vector<Mention> out;
  std::string line, place;
  if (!pack.readLine("placewords", verse, line) || line.empty()) return out;
  for (auto& w : split(line, ',')) {
    Mention m;
    if (sscanf(w.c_str(), "%d-%d:%d", &m.first, &m.last, &m.place) != 3) {
      if (sscanf(w.c_str(), "%d:%d", &m.first, &m.place) != 2) continue;
      m.last = m.first;
    }
    if (!pack.readLine("places", m.place, place)) continue;
    m.name = place.substr(0, place.find('|'));
    out.push_back(m);
  }
  return out;
}

std::vector<Plate> plates(Pack& pack) {
  std::vector<Plate> out;
  File f = pack.storage()->open(pack.root() + "/atlas.txt", FILE_READ);
  while (f && f.available()) {
    auto p = split(f.readStringUntil('\n').c_str(), '|');
    if (p.size() >= 4) out.push_back({p[0], p[1], atoi(p[2].c_str()), atoi(p[3].c_str())});
  }
  return out;
}

namespace {
bool openFile(Pack& pack, const char* name, bool places) {
  close();
  g_pack = &pack;
  g_error = "";
  uint8_t head[8];
  size_t size = 0;
  g_file = pack.storage()->open(pack.root() + "/" + name, FILE_READ);
  bool ok = false;
  if (!g_file) g_error = String(name) + " is missing";
  else if (g_file.read(head, 8) != 8 || memcmp(head, "SKW1", 4)) g_error = String(name) + " is not a map file";
  else {
    memcpy(&g_tiles, head + 4, 4);
    g_index = g_tiles < 100000 ? (uint32_t*)big(g_tiles * 12) : nullptr;
    if (!g_index || g_file.read((uint8_t*)g_index, g_tiles * 12) != g_tiles * 12) g_error = String(name) + " could not be read";
    else if (!places) ok = true;
    else if ((g_text = load("places.txt", size))) {
      if (!parseMarks(size)) g_error = "places.txt could not be understood";
      else ok = true;
    }
  }
  if (ok) {
    for (M5Canvas* c : {&g_scratch, &g_tileCanvas}) {
      c->setColorDepth(16);
      c->setPsram(true);
    }
    if (!g_scratch.createSprite(LABEL_W, LABEL_H) || !g_tileCanvas.createSprite(TILE, TILE)) {
      g_error = "there is not enough memory for the map";
      ok = false;
    } else if (!startReader()) {
      g_error = "the map reader could not start";
      ok = false;
    }
  }
  g_open = true;  // so that close() tidies up
  if (!ok) {
    String e = g_error;
    close();
    g_error = e;
    return false;
  }
  g_cache.reserve(MAX_TILES);  // the reader relies on these staying where they are
  g_labels.reserve(MAX_LABELS);
  g_chosen = -1;
  g_covered = 0;
  g_down = g_drag = g_pinch = false;
  g_velX = g_velY = g_zoomTo = 0;
  rwlog::log("Waymarks: %s, %d places, %u tiles, free PSRAM %u KB", name, g_places, (unsigned)g_tiles,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  return true;
}
}  // namespace

bool open(Pack& pack) {
  if (g_open && g_plate < 0) return true;
  if (!openFile(pack, "waymarks.map", true)) return false;
  g_plate = -1;
  g_view.west = mapview::worldX(-8);
  g_view.east = mapview::worldX(72);
  g_view.north = mapview::worldY(49);
  g_view.south = mapview::worldY(9);
  g_view.minZoom = 4;
  g_view.maxZoom = 12.6f;
  g_view.minTiles = 3;
  g_view.maxTiles = 11;
  return true;
}

bool openPlate(Pack& pack, int number, const Plate& plate) {
  if (!openFile(pack, "atlas.map", false)) return false;
  g_plate = number;
  // The picture lies in the corner of a square of 16 tiles at its sharpest (4).
  double side = TILE * 16.0;
  g_view.west = g_view.north = 0;
  g_view.east = plate.width / side;
  g_view.south = plate.height / side;
  g_view.maxZoom = 5.6f;
  g_view.minTiles = 0;
  g_view.maxTiles = 4;
  // To begin with, all of it.
  double fit = std::min(g_view.w / g_view.east, g_view.h / g_view.south) / TILE;
  g_view.zoom = g_view.minZoom = (float)std::log2(fit);
  g_view.cx = g_view.east / 2;
  g_view.cy = g_view.south / 2;
  return true;
}

void close() {
  if (!g_open) return;
  for (auto& j : g_jobs) {  // let the reader finish what it has
    while (j.state.load(std::memory_order_acquire) == Job::WAITING) waitForReader();
    j.state = Job::FREE;
  }
  g_take = g_post;
  free(g_land.px);
  g_land = Land();
  std::vector<Piece>().swap(g_pieces);
  std::vector<uint32_t>().swap(g_next);
  g_arrived.clear();
  g_more = false;
  for (auto& t : g_cache) free(t.px);
  for (auto& l : g_labels) free(l.mask);
  std::vector<Tile>().swap(g_cache);
  std::vector<Label>().swap(g_labels);
  std::vector<Shown>().swap(g_shown);
  std::vector<uint32_t>().swap(g_want);
  free(g_index);
  free(g_text);
  free(g_marks);
  free(g_fame);
  free(g_jpg);
  g_index = nullptr;
  g_text = nullptr;
  g_marks = nullptr;
  g_fame = nullptr;
  g_jpg = nullptr;
  g_jpgSize = 0;
  g_places = 0;
  g_tiles = 0;
  g_scratch.deleteSprite();
  g_tileCanvas.deleteSprite();
  if (g_file) g_file.close();
  g_plate = -1;
  g_open = false;
}

bool isOpen() { return g_open; }
const String& error() { return g_error; }

void setArea(int width, int top, int height) {
  g_view.w = width;
  g_view.h = height;
  g_top = top;
  if (g_land.px && (g_land.w != width || g_land.h != height)) {
    free(g_land.px);
    g_land = Land();
  }
}

void setNight(bool night) {
  if (night == g_night) return;
  g_night = night;
  for (auto& t : g_cache) t.key = NONE;
  g_land.zoom = -1;
}

void setCovered(int rows) { g_covered = rows; }

void home() {
  g_view.zoom = 8;
  g_view.cx = mapview::worldX(35.2);
  g_view.cy = mapview::worldY(31.9);
  g_view.hold();
}

void choose(int place, bool goThere) {
  g_chosen = place >= 0 && place < g_places ? place : -1;
  g_others.clear();
  if (g_chosen < 0) return;
  const Mark& m = g_marks[place];
  auto f = split(lineAt(m.line), '|');
  g_place = Place();
  g_place.name = f[0];
  for (auto& v : split(f[4], ',')) g_place.verses.push_back(strtoul(v.c_str(), nullptr, 10));
  auto spots = f[3].empty() ? std::vector<std::string>() : split(f[3], ';');
  std::string where = spots.empty() ? "" : modernName(spots[0]);
  if (m.sure == 3) {
    g_place.about = where == g_place.name || where == "the place shown" ? "The site is well known." : "Known today as " + where + ".";
  } else if (m.sure == 2) {
    g_place.about = "Probably at " + where + ".";
  } else if (m.sure == 1) {
    g_place.about = "The site is not certain. It may have been at " + where;
    for (size_t i = 1; i < spots.size(); i++)
      g_place.about += (i + 1 == spots.size() ? " or " : ", ") + modernName(spots[i]);
    g_place.about += ".";
  } else {
    g_place.about = "No one knows today where this was.";
  }
  if (m.x < 0) return;
  double far = 0;
  if (m.sure == 1)
    for (size_t i = 1; i < spots.size(); i++) {
      auto p = split(spots[i], ',');
      float x = (float)mapview::worldX(atof(p[0].c_str())), y = (float)mapview::worldY(atof(p[1].c_str()));
      g_others.push_back({x, y});
      far = std::max(far, std::hypot((double)x - m.x, (double)y - m.y));
    }
  double shift = g_covered / 2.0;  // the middle of what can be seen
  if (goThere) {
    // Only the Holy Land has pictures sharp enough to go closer than about 8.
    bool near = m.x > mapview::worldX(33.3) && m.x < mapview::worldX(37.7) && m.y > mapview::worldY(34.7) &&
                m.y < mapview::worldY(29.3);
    g_view.zoom = m.kind == REGION ? (near ? 8 : 7) : (near ? 10 : 8);
    if (far > 0) g_view.zoom = std::min(g_view.zoom, (float)std::log2(std::min(g_view.w, g_view.h) * 0.42 / (far * TILE)));
    g_view.cx = m.x;
    g_view.cy = m.y;
    g_view.hold();
    g_view.pan(0, -shift);
  } else {
    // Bring it out from under the panel.
    double y = g_view.toY(m.y), low = g_view.h - g_covered - 60;
    if (y > low) g_view.pan(0, low - y);
  }
}

int chosen() { return g_chosen; }
const Place& chosenPlace() { return g_place; }

bool moving() { return g_drag || g_pinch || g_zoomTo != 0 || std::fabs(g_velX) + std::fabs(g_velY) > 0.05f; }

void nudge(int dx, int dy) { g_view.pan(dx, dy); }

void zoomBy(int steps) {
  float from = g_zoomTo != 0 ? g_zoomTo : g_view.zoom;
  g_zoomTo = std::min(std::max(steps > 0 ? std::floor(from + 0.01f) + steps : std::ceil(from - 0.01f) + steps, g_view.minZoom),
                     std::floor(g_view.maxZoom));
}

bool touch(Tap& tap) {
  uint32_t now = millis();
  int n = 0, x[2] = {0, 0}, y[2] = {0, 0};
  for (int i = 0; i < M5.Touch.getCount() && n < 2; i++) {
    const auto& t = M5.Touch.getDetail(i);
    if (!t.isPressed()) continue;
    x[n] = t.x;
    y[n] = t.y;
    n++;
  }
  bool changed = false;
  float dt = std::max<uint32_t>(1, now - g_lastMs);
  if (n == 2) {
    float dist = std::max(20.0f, (float)std::hypot(x[0] - x[1], y[0] - y[1]));
    int mx = (x[0] + x[1]) / 2, my = (y[0] + y[1]) / 2;
    if (g_pinch) {
      g_view.pan(mx - g_lastX, my - g_lastY);
      g_view.zoomAt(mx, my - g_top, std::log2(dist / g_lastDist));
      changed = true;
    }
    g_pinch = g_down = g_wasPinch = true;
    g_drag = false;
    g_velX = g_velY = g_zoomTo = 0;
    g_lastDist = dist;
    g_lastX = mx;
    g_lastY = my;
  } else if (n == 1) {
    if (!g_down) {
      g_down = true;
      g_wasPinch = false;
      g_onMap = y[0] >= g_top && y[0] < g_top + g_view.h - g_covered;
      g_startX = x[0];
      g_startY = y[0];
      g_velX = g_velY = 0;
    } else if (g_pinch) {  // one finger was lifted: go on with the other
      g_pinch = false;
      g_drag = true;
    } else {
      if (!g_drag && g_onMap && std::abs(x[0] - g_startX) + std::abs(y[0] - g_startY) > 16) g_drag = true;
      if (g_drag && (x[0] != g_lastX || y[0] != g_lastY)) {
        g_zoomTo = 0;
        g_view.pan(x[0] - g_lastX, y[0] - g_lastY);
        changed = true;
      }
      if (g_drag) {
        g_velX = 0.7f * g_velX + 0.3f * (x[0] - g_lastX) / dt;
        g_velY = 0.7f * g_velY + 0.3f * (y[0] - g_lastY) / dt;
      }
    }
    // Until it counts as a drag, remember where it started, so nothing is lost.
    if (g_drag || !g_down) {
      g_lastX = x[0];
      g_lastY = y[0];
    } else {
      g_lastX = g_startX;
      g_lastY = g_startY;
    }
  } else if (g_down) {
    if (!g_drag && !g_wasPinch) {
      tap.happened = true;
      tap.x = g_startX;
      tap.y = g_startY;
    }
    if (g_wasPinch) g_velX = g_velY = 0;
    g_down = g_drag = g_pinch = false;
    changed = true;  // draw it once more, smoothly
  } else {
    if (g_zoomTo != 0) {
      float d = g_zoomTo - g_view.zoom;
      bool last = std::fabs(d) < 0.03f;
      g_view.zoomAt(g_view.w / 2.0, (g_view.h - g_covered) / 2.0, last ? d : d * 0.4f);
      if (last) {
        g_view.zoom = g_zoomTo;
        g_zoomTo = 0;
      }
      changed = true;
    }
    if (std::fabs(g_velX) + std::fabs(g_velY) > 0.05f) {
      float t = std::min(dt, 40.0f);
      g_view.pan(g_velX * t, g_velY * t);
      float slow = std::pow(0.995f, t);
      g_velX *= slow;
      g_velY *= slow;
      if (std::fabs(g_velX) + std::fabs(g_velY) <= 0.05f) g_velX = g_velY = 0;
      changed = true;
    }
  }
  g_lastMs = now;
  return changed;
}

int hit(int x, int y) {
  int best = -1, bestD = 30;  // a finger is not exact
  for (auto& s : g_shown) {
    int dx = std::max({s.x0 - x, x - s.x1, 0}), dy = std::max({s.y0 - y, y - s.y1, 0});
    if (dx + dy < bestD) {
      bestD = dx + dy;
      best = s.place;
    }
  }
  return best;
}

bool work() {
  bool any = collect();
  while (g_jobs[g_post].state.load() == Job::FREE && !(g_want.empty() && g_next.empty())) {
    bool shown = !g_want.empty();
    auto& from = shown ? g_want : g_next;
    uint32_t key = from.back();
    from.pop_back();
    post(key, shown);
  }
  any |= collect();
  return any || g_more;
}

namespace {

uint32_t sea() { return g_plate >= 0 ? (g_night ? 0x64605Au : 0xEDE0C4u) : g_night ? 0x49555Bu : 0xB0CBD1u; }

mapview::Rect both(const mapview::Rect& a, const mapview::Rect& b) {
  return {std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1)};
}
bool empty(const mapview::Rect& r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }

// Work out which tiles make up `view` (in map pixels), and which must be read.
void findPieces(const mapview::Rect& view) {
  g_pieces.clear();
  g_want.clear();
  g_next.clear();
  int z = g_view.tileZoom(), count = 1 << z;
  double side = g_view.scale() / count;  // a tile's size on the screen
  g_edge = (int)std::floor(g_view.scale());
  // (Up to the edge itself: a tile's first pixel is rounded down, so it can begin a hair past it.)
  int tx0 = std::max(0, (int)std::floor(view.x0 / side)), tx1 = std::min(count - 1, (int)std::floor(view.x1 / side));
  int ty0 = std::max(0, (int)std::floor(view.y0 / side)), ty1 = std::min(count - 1, (int)std::floor(view.y1 / side));
  auto add = [](std::vector<uint32_t>& to, uint32_t key) {
    if (std::find(to.begin(), to.end(), key) == to.end()) to.push_back(key);
  };
  for (int ty = ty0; ty <= ty1; ty++) {
    for (int tx = tx0; tx <= tx1; tx++) {
      Piece p{{(int)std::floor(tx * side), (int)std::floor(ty * side), (int)std::floor((tx + 1) * side),
               (int)std::floor((ty + 1) * side)}, nullptr, 0, 0, TILE, false};
      // A tile that is not here yet is filled from a coarser one.
      for (int up = 0; z - up >= g_view.minTiles && up < 8; up++) {
        uint32_t key = keyOf(z - up, tx >> up, ty >> up);
        p.src = cached(key);
        if (p.src) {
          int size = TILE >> up, mask = (1 << up) - 1;
          p.sx = (tx & mask) * size;
          p.sy = (ty & mask) * size;
          p.size = size;
          break;
        }
        if (!p.rough && findTile(key)) {
          p.rough = true;
          if (Job* j = jobFor(key)) j->shown = true;
          else add(g_want, key);
        }
      }
      g_pieces.push_back(p);
    }
  }
  // The middle of the screen first, and before that one coarse tile to fill it all.
  auto away = [&](uint32_t key) {
    int kz = (key >> 24) - (g_plate >= 0 ? g_plate * 8 : 0);
    double n = 1 << kz, x = ((key >> 12 & 0xFFF) + 0.5) / n, y = ((key & 0xFFF) + 0.5) / n;
    return std::hypot(x - g_view.cx, y - g_view.cy);
  };
  std::sort(g_want.begin(), g_want.end(), [&](uint32_t a, uint32_t b) { return away(a) > away(b); });
  if (g_want.size() > 4 && z - 3 >= g_view.minTiles) {
    int s = z - 3, n = 1 << s;
    uint32_t key = keyOf(s, (int)(g_view.cx * n), (int)(g_view.cy * n));
    if (findTile(key) && !cached(key) && !jobFor(key)) g_want.push_back(key);
  }
  // Then what a drag or a pinch would show next: the tiles around the screen, and
  // before those the coarser ones that cover it.
  for (int ty = ty0 - 1; ty <= ty1 + 1; ty++)
    for (int tx = tx0 - 1; tx <= tx1 + 1; tx++)
      if ((ty < ty0 || ty > ty1 || tx < tx0 || tx > tx1) && tx >= 0 && ty >= 0 && tx < count && ty < count) {
        uint32_t key = keyOf(z, tx, ty);
        if (!cached(key)) g_next.push_back(key);
      }
  if (z - 2 >= g_view.minTiles)
    for (int ty = ty0 >> 2; ty <= ty1 >> 2; ty++)
      for (int tx = tx0 >> 2; tx <= tx1 >> 2; tx++) {
        uint32_t key = keyOf(z - 2, tx, ty);
        if (!cached(key)) g_next.push_back(key);
      }
}

// Draw the part `r` of the map (in map pixels) with the map pixel (dx, dy) at the
// start of `dst`. Both cores do this at once, on different rows.
void paint(uint16_t* dst, int stride, const mapview::Rect& r, int dx, int dy, bool fine) {
  mapview::Rect clip{r.x0 - dx, r.y0 - dy, r.x1 - dx, r.y1 - dy};
  if (empty(clip)) return;
  if (r.x0 < 0 || r.y0 < 0 || r.x1 > g_edge || r.y1 > g_edge) mapview::fill(dst, stride, clip, sea());
  for (auto& p : g_pieces) {
    mapview::Rect to{p.to.x0 - dx, p.to.y0 - dy, p.to.x1 - dx, p.to.y1 - dy};
    if (empty(both(to, clip))) continue;
    if (p.src) mapview::blit(dst, stride, clip, to, p.src, p.sx, p.sy, p.size, fine && !p.rough);
    else mapview::fill(dst, stride, both(to, clip), sea());
  }
}

int wrap(int v, int n) { return (v % n + n) % n; }

// Draw the part `r` of the map into the kept land, across its joins.
void paintLand(const mapview::Rect& r) {
  if (empty(r)) return;
  cores::both([&](int half) {
    int mid = (r.y0 + r.y1) / 2, y0 = half ? mid : r.y0, y1 = half ? r.y1 : mid;
    for (int y = y0; y < y1;) {
      int ly = wrap(y, g_land.h), rows = std::min(y1 - y, g_land.h - ly);
      for (int x = r.x0; x < r.x1;) {
        int lx = wrap(x, g_land.w), cols = std::min(r.x1 - x, g_land.w - lx);
        paint(g_land.px, g_land.w, {x, y, x + cols, y + rows}, x - lx, y - ly, true);
        x += cols;
      }
      y += rows;
    }
  });
}

// Bring the kept land up to date with `view`, a limited number of rows at a time so
// that a frame is never late. What is missing is drawn quickly for now.
void updateLand(const mapview::Rect& view, bool still) {
  mapview::Rect& have = g_land.have;
  if (g_land.zoom != g_view.zoom) {
    g_land.zoom = g_view.zoom;
    have = {0, 0, 0, 0};
  }
  have = both(have, view);
  if (empty(have)) have = {view.x0, view.y0, view.x1, view.y0};
  // Tiles that have been read since: draw them where a coarser one stood in.
  for (auto& p : g_pieces)
    if (p.src && std::find(g_arrived.begin(), g_arrived.end(), p.src) != g_arrived.end()) paintLand(both(p.to, have));
  paintLand({view.x0, have.y0, have.x0, have.y1});
  paintLand({have.x1, have.y0, view.x1, have.y1});
  have.x0 = view.x0;
  have.x1 = view.x1;
  bool exact = g_view.zoom == std::floor(g_view.zoom) && (int)g_view.zoom == g_view.tileZoom();  // only copying
  int rows = exact ? view.y1 - view.y0 : still ? 400 : 160;
  int n = std::min(rows, view.y1 - have.y1);
  paintLand({view.x0, have.y1, view.x1, have.y1 + n});
  have.y1 += n;
  n = std::min(rows - n, have.y0 - view.y0);
  paintLand({view.x0, have.y0 - n, view.x1, have.y0});
  have.y0 -= n;
  if (have.y0 > view.y0 || have.y1 < view.y1) g_more = true;
}

}  // namespace

void draw(M5Canvas& c) {
  g_clock++;
  g_more = false;
  uint16_t* px = (uint16_t*)c.getBuffer();
  int stride = c.width();
  mapview::Rect area{0, g_top, g_view.w, g_top + g_view.h - g_covered};
  bool still = !moving();
  // The map pixel in the corner of the area. Everything is placed from it, so the
  // land and the names move together.
  int ox = (int)std::floor(g_view.cx * g_view.scale() - g_view.w / 2.0);
  int oy = (int)std::floor(g_view.cy * g_view.scale() - g_view.h / 2.0);
  mapview::Rect view{ox, oy, ox + g_view.w, oy + area.y1 - area.y0};
  findPieces(view);

  if (!g_land.px && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > SPARE) {
    g_land.px = (uint16_t*)big((size_t)g_view.w * g_view.h * 2);
    g_land.w = g_view.w;
    g_land.h = g_view.h;
    g_land.zoom = -1;
  }
  bool keep = g_land.px && !g_pinch && g_zoomTo == 0;  // while the size changes there is nothing to keep
  if (keep) updateLand(view, still);
  else g_land.zoom = -1;
  g_arrived.clear();
  cores::both([&](int half) {
    int mid = (view.y0 + view.y1) / 2, y0 = half ? mid : view.y0, y1 = half ? view.y1 : mid;
    auto quick = [&](int from, int to) {
      if (from < to) paint(px, stride, {view.x0, from, view.x1, to}, ox, oy - g_top, still && !keep);
    };
    if (!keep) return quick(y0, y1);
    int h0 = std::min(std::max(g_land.have.y0, y0), y1), h1 = std::max(std::min(g_land.have.y1, y1), h0);
    quick(y0, h0);
    int lx = wrap(ox, g_land.w), first = g_land.w - lx;
    for (int y = h0; y < h1; y++) {
      const uint16_t* row = g_land.px + (size_t)wrap(y, g_land.h) * g_land.w;
      uint16_t* d = px + (size_t)(y - oy + g_top) * stride;
      memcpy(d, row + lx, first * 2);
      memcpy(d + first, row, lx * 2);
    }
    quick(h1, y1);
  });

  // The names, those in the most verses first, never over one another.
  uint32_t ink = g_night ? 0xEDE3CFu : 0x3A2C1Cu, glow = g_night ? 0x181818u : 0xFBF5E4u;
  uint32_t wet = g_night ? 0x9CC7D6u : 0x2B5F73u, red = g_night ? 0xFF9C8Fu : 0xA3201Au;
  g_shown.clear();
  c.setClipRect(area.x0, area.y0, area.x1 - area.x0, area.y1 - area.y0);
  // Writing a new name takes a while, so only for so long in one frame; the rest follow.
  uint32_t until = millis() + (still ? 25 : 4);
  bool late = false;
  float scale = (float)g_view.scale();
  auto placeX = [&](float x) { return (int)std::floor(x * scale + 0.5f) - ox; };
  auto placeY = [&](float y) { return (int)std::floor(y * scale + 0.5f) - oy + g_top; };
  auto name = [&](int i, bool chosen) {
    const Mark& m = g_marks[i];
    int x = placeX(m.x), y = placeY(m.y);
    if (!chosen && (x < area.x0 - 20 || x > area.x1 + 20 || y < area.y0 - 10 || y > area.y1 + 10)) return;
    const Label* l = label(i, chosen, false);
    if (!l && (chosen || !late)) {
      l = label(i, chosen, true);
      late = (int32_t)(millis() - until) >= 0;
    } else if (!l) {
      g_more = true;
    }
    if (!l) return;
    bool dot = !isArea(m.kind) || chosen;
    int lx = dot ? x + (chosen ? 18 : 10) : x - l->w / 2, ly = y - l->h / 2;
    Shown s{(int16_t)(dot ? x - 8 : lx), (int16_t)(ly + 4), (int16_t)(lx + l->w), (int16_t)(ly + l->h - 4), (int16_t)i};
    if (!chosen)
      for (auto& o : g_shown)
        if (s.x0 < o.x1 + 4 && s.x1 > o.x0 - 4 && s.y0 < o.y1 + 2 && s.y1 > o.y0 - 2) return;
    g_shown.push_back(s);
    uint32_t col = chosen ? red : m.kind == RIVER || m.kind == WATER ? wet : ink;
    if (chosen) {
      c.fillCircle(x, y, 14, glow);
      c.fillCircle(x, y, 11, col);
      c.fillCircle(x, y, 4, glow);
    } else if (m.kind == MOUNTAIN) {
      c.fillTriangle(x, y - 9, x + 9, y + 7, x - 9, y + 7, glow);
      c.fillTriangle(x, y - 7, x + 7, y + 6, x - 7, y + 6, col);
    } else if (dot) {
      c.fillCircle(x, y, 7, glow);
      c.fillCircle(x, y, 5, col);
      if (m.sure == 1) c.fillCircle(x, y, 3, glow);
    }
    mapview::drawMask(px, stride, area, lx, ly, l->mask, l->w, l->h, col, glow);
  };
  if (g_chosen >= 0 && g_marks[g_chosen].x >= 0) {
    for (auto& o : g_others) {
      int x = placeX(o.first), y = placeY(o.second);
      c.fillCircle(x, y, 12, glow);
      c.fillCircle(x, y, 10, red);
      c.fillCircle(x, y, 6, glow);
    }
    name(g_chosen, true);
  }
  float zoom = g_view.zoom;
  int least = zoom >= 10.3f ? 1 : (int)std::ceil(std::pow(2.0f, (10.3f - zoom) * 0.9f));
  for (int k = 0; k < g_places; k++) {
    int i = g_fame[k];
    if (g_marks[i].verses < least) break;
    if (i != g_chosen && g_marks[i].x >= 0) name(i, false);
  }
  c.clearClipRect();
}

}  // namespace waymarks
