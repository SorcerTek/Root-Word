// Root Word - offline KJV Bible reader with Greek and Hebrew word study.
//
// Pick a book and chapter, scroll through the text, change the text size,
// switch to night mode. Root Word remembers where you stopped reading.
// Wellspring: tap a word to see the Greek or Hebrew behind it.
// Daily Bread: a verse drawn at random each time Root Word starts, on a card above the chapter.
// Shema: the chapter read aloud; Lamplight lights each word as it is read.
// Settings: every feature can be turned on and off (features.h).

#include <M5Unified.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_lcd_mipi_dsi.h>
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>

#include "board.h"
#include "seek.h"
#include "boot.h"
#include "dailybread.h"
#include "doc.h"
#include "features.h"
#include "fonts.h"
#include "grid.h"
#include "pack.h"
#include "reader.h"
#include "screen.h"
#include "shema.h"
#include "ui.h"
#include "rwlog.h"
#include "tab5kb.h"
#include "verseref.h"
#include "wellspring.h"

#ifndef ROOTWORD_VERSION
#define ROOTWORD_VERSION "dev"
#endif

namespace {

enum class Screen { Reader, Books, Chapters, Message, Settings, Word, About, Seek, Bookmarks };

enum ButtonId {
  BTN_BOOKS = 1,
  BTN_TITLE,
  BTN_PREV,
  BTN_NEXT,
  BTN_SMALLER,
  BTN_LARGER,
  BTN_NIGHT,
  BTN_BACK,
  BTN_SETTINGS,
  BTN_SEEK,
  BTN_BOOKMARKS,
  BTN_LISTEN,
};

M5Canvas g_canvas(&M5.Display);
// The reader's text area, kept as a ring: screen row BAR_H + i shows row
// (i + g_ring) % height of this canvas. Scrolling moves g_ring and draws only the
// rows that come into view, so nothing already drawn has to be moved.
M5Canvas g_text(&M5.Display);
int g_ring = 0;
Pack g_pack;
Reader g_reader;
Grid g_grid;
Doc g_doc;            // word study and About pages
String g_docTitle;    // header title for those pages
int g_readerScroll = 0;  // reader position while another screen is open
bool g_relayout = false; // a setting changed how the reader lays out text
dailybread::Card g_card;  // Daily Bread: the card above the chapter shown at startup
bool g_cardShown = false;
int g_cardBook = -1, g_cardChapter = 0;  // the chapter the card sits above
int g_cardReturn = 0;     // where the reader was before the card took the top
bool g_shemaNext = false;   // Shema is going on to the next chapter by itself
uint32_t g_userScrollMs = 0; // last time the reader was scrolled by hand
uint32_t g_lampCheckMs = 0;  // last time Lamplight looked at which word is being read
Scroller g_scroll;
Preferences g_prefs;

Screen g_screen = Screen::Message;
String g_message;
bool g_tapToContinue = false;  // message screen: a tap opens the reader
bool g_dirty = true;      // redraw the whole screen
bool g_scrolled = false;  // only the scroll position changed
int g_drawnScroll = 0;    // scroll position the canvas currently shows
uint32_t g_lastFrameMs = 0;
constexpr uint32_t FRAME_MS = 16;  // used only if the screen's refresh signal is not available

// ---------------------------------------------------------------- screen refresh sync
// The Tab5 screen shows its one frame buffer directly, so copying a new picture in
// while the screen is half-way through showing the old one gives a visible tear,
// and copying at times unrelated to the screen's refresh gives uneven motion.
// The DSI driver tells us each time a refresh finishes: copy right after that.
namespace vsync {
SemaphoreHandle_t g_sem = nullptr;
volatile uint32_t g_count = 0;

// Panel_DSI keeps its esp_lcd handle protected; this reads it.
struct PanelAccess : lgfx::Panel_DSI {
  static esp_lcd_panel_handle_t handle(lgfx::Panel_DSI* p) { return static_cast<PanelAccess*>(p)->_disp_panel_handle; }
};

bool IRAM_ATTR onRefresh(esp_lcd_panel_handle_t, esp_lcd_dpi_panel_event_data_t*, void*) {
  g_count = g_count + 1;  // (++ on a volatile is deprecated in C++20)
  BaseType_t woke = pdFALSE;
  xSemaphoreGiveFromISR(g_sem, &woke);
  return woke == pdTRUE;
}

bool begin() {
  auto* panel = static_cast<lgfx::Panel_DSI*>(M5.Display.getPanel());
  esp_lcd_panel_handle_t h = panel ? PanelAccess::handle(panel) : nullptr;
  if (!h) return false;
  g_sem = xSemaphoreCreateBinary();
  esp_lcd_dpi_panel_event_callbacks_t cbs = {};
  cbs.on_refresh_done = onRefresh;
  if (esp_lcd_dpi_panel_register_event_callbacks(h, &cbs, nullptr) != ESP_OK) {
    vSemaphoreDelete(g_sem);
    g_sem = nullptr;
    return false;
  }
  return true;
}

bool available() { return g_sem != nullptr; }

// Wait for the next refresh to finish (gives up after 30 ms). If the signal
// never arrives, stop waiting for it and fall back to a 16 ms timer.
int g_misses = 0;
void wait() {
  if (!g_sem) return;
  xSemaphoreTake(g_sem, 0);  // forget a refresh that already happened
  if (xSemaphoreTake(g_sem, pdMS_TO_TICKS(30)) == pdTRUE) {
    g_misses = 0;
  } else if (++g_misses >= 3) {
    g_sem = nullptr;
    rwlog::log("Root Word: no refresh signal from the screen, using a timer");
  }
}
}  // namespace vsync

// ---------------------------------------------------------------- scroll timing
// Measured once a second while scrolling; shown small in the header and printed
// to the serial log.
struct Perf {
  uint32_t start = 0, frames = 0, drawUs = 0, drawMaxUs = 0, waitUs = 0, gapMaxMs = 0, lastFrame = 0;
  uint32_t scrollUs = 0, textUs = 0, pushUs = 0, pushMaxUs = 0, pixels = 0, full = 0;
  uint32_t touchUpdates = 0, refreshStart = 0;
  int lastTouchY = -1;
} g_perf;
String g_perfText;
bool g_perfChanged = false;

void perfFrame(uint32_t drawUs, uint32_t waitUs) {
  uint32_t now = millis();
  if (!g_perf.start) {
    g_perf.start = now;
    g_perf.refreshStart = vsync::g_count;
  }
  if (g_perf.lastFrame && now - g_perf.lastFrame > g_perf.gapMaxMs) g_perf.gapMaxMs = now - g_perf.lastFrame;
  g_perf.lastFrame = now;
  g_perf.frames++;
  g_perf.drawUs += drawUs;
  g_perf.waitUs += waitUs;
  if (drawUs > g_perf.drawMaxUs) g_perf.drawMaxUs = drawUs;
}

void perfReport() {
  uint32_t now = millis();
  // Touch reports: count each new finger position the panel gives us.
  const auto& td = M5.Touch.getDetail();
  if (td.isPressed() && td.y != g_perf.lastTouchY) {
    g_perf.touchUpdates++;
    g_perf.lastTouchY = td.y;
  }
  if (!g_perf.start || now - g_perf.start < 1000) {
    if (g_perf.start && g_perf.lastFrame && now - g_perf.lastFrame > 300) g_perf = Perf();  // stopped
    return;
  }
  uint32_t el = now - g_perf.start, f = g_perf.frames ? g_perf.frames : 1;
  char buf[160];
  snprintf(buf, sizeof(buf), "%u fps  draw %.1f/%.1f ms  wait %.1f ms  gap %u ms  touch %u/s  screen %u Hz",
           (unsigned)(g_perf.frames * 1000 / el), g_perf.drawUs / 1000.0f / f, g_perf.drawMaxUs / 1000.0f,
           g_perf.waitUs / 1000.0f / f, (unsigned)g_perf.gapMaxMs, (unsigned)(g_perf.touchUpdates * 1000 / el),
           vsync::available() ? (unsigned)((vsync::g_count - g_perf.refreshStart) * 1000 / el) : 0u);
#ifdef ROOTWORD_PERF_OVERLAY  // build with -DROOTWORD_PERF_OVERLAY to show timing in the header
  g_perfText = buf;
  g_perfChanged = true;
#endif
  rwlog::log("[scroll] %s | shift %.1f text %.1f copy %.1f (max %.1f) ms | %u px/s | %u full redraws", buf,
               g_perf.scrollUs / 1000.0f / f, g_perf.textUs / 1000.0f / f, g_perf.pushUs / 1000.0f / f,
               g_perf.pushMaxUs / 1000.0f, (unsigned)(g_perf.pixels * 1000 / el), (unsigned)g_perf.full);
  g_perf = Perf();
  g_perf.lastTouchY = td.y;
}

int g_book = 42;     // John
int g_chapter = 1;
int g_size = rwfont::DEFAULT_BODY;
bool g_night = false;
int g_pickBook = 0;  // book shown in the chapter picker

uint32_t g_saveAt = 0;  // when to write settings (0 = nothing pending)

int W = 720, H = 1280;

// Screen orientation (Settings > Screen): portrait, landscape, or landscape only
// while the Tab5 keyboard is attached. Changing it restarts Root Word.
const char* ORIENT_NAMES[] = {"Portrait", "Landscape", "Auto"};
constexpr int ORIENT_COUNT = 3, ORIENT_AUTO = 2;
int g_orient = 0;
bool g_landscape = false;
// Set just before a restart to turn the screen, so the startup animation is skipped.
RTC_NOINIT_ATTR uint32_t g_quickBoot;
constexpr uint32_t QUICK_BOOT = 0x52545354;
constexpr int BAR_H = 110;

std::vector<Button> g_buttons;

const Theme& theme() { return g_night ? THEME_NIGHT : THEME_DAY; }

int g_lampColor = 0;  // index into LAMP_COLORS (0: Auto)
int g_battPct = -1;   // battery percentage shown in the top bar (-1: unknown)

// ---- Screen brightness (Settings), dimming when idle, and Shema's sleep timer.
constexpr int BRIGHT_LEVELS = 10;
int g_bright = 6;               // 1..10
uint32_t g_lastTouchMs = 0;
bool g_dimmed = false;
constexpr uint32_t DIM_AFTER_MS = 3 * 60 * 1000;
const char* SLEEP_NAMES[] = {"Off", "15 minutes", "30 minutes", "60 minutes", "120 minutes", "End of the chapter"};
const int SLEEP_MIN[] = {0, 15, 30, 60, 120, 0};
constexpr int SLEEP_COUNT = 6;
int g_sleep = 0;                // index into SLEEP_NAMES
uint32_t g_sleepEndMs = 0;      // when the timer runs out (0: not running)
uint32_t g_fadeStartMs = 0;     // fading out before it stops (0: not fading)

// Level 1 is still readable in a dim room; the screen never goes black.
int brightnessValue(int level) { return 20 + (255 - 20) * (level - 1) / (BRIGHT_LEVELS - 1); }
void applyBrightness() { M5.Display.setBrightness(brightnessValue(g_bright)); }

// Give the reader the Lamplight colours for the chosen colour and day/night.
void applyLampColor() {
  const LampColor& lc = lampColor(g_lampColor, g_night);
  g_reader.setHighlightColors(lc.fill, lc.text);
}

// ---------------------------------------------------------------- settings

void loadSettings() {
  features::load();
  g_prefs.begin("rootword", true);
  g_book = g_prefs.getUChar("book", 42);
  g_chapter = g_prefs.getUShort("chapter", 1);
  g_size = g_prefs.getUChar("size", rwfont::DEFAULT_BODY);
  g_night = g_prefs.getBool("night", false);
  g_scroll.pos = g_prefs.getUInt("scroll", 0);
  shema::setVoice(g_prefs.getString("voice", ""));
  shema::setLevel(g_prefs.getUChar("vol", 8));
  g_lampColor = g_prefs.getUChar("lampcol", 0);
  g_bright = g_prefs.getUChar("bright", 6);
  if (g_bright < 1 || g_bright > BRIGHT_LEVELS) g_bright = 6;
  g_sleep = g_prefs.getUChar("sleep", 0);
  if (g_sleep < 0 || g_sleep >= SLEEP_COUNT) g_sleep = 0;
  g_prefs.end();
  if (g_lampColor < 0 || g_lampColor >= LAMP_COLOR_COUNT) g_lampColor = 0;
  applyLampColor();
  if (g_book < 0 || g_book > 65) g_book = 42;
  if (g_size < 0 || g_size >= rwfont::BODY_COUNT) g_size = rwfont::DEFAULT_BODY;
}

void saveSoon() { g_saveAt = millis() + 2000; }

void saveNow() {
  g_prefs.begin("rootword", false);
  g_prefs.putUChar("book", g_book);
  g_prefs.putUShort("chapter", g_chapter);
  g_prefs.putUChar("size", g_size);
  g_prefs.putBool("night", g_night);
  int scroll = (int)g_scroll.pos;
  // The saved place must not count the card: it is gone after a restart.
  if (g_cardShown) scroll = scroll < g_card.height() ? g_cardReturn : scroll - g_card.height();
  g_prefs.putUInt("scroll", (uint32_t)scroll);
  g_prefs.end();
  g_saveAt = 0;
}

// ---------------------------------------------------------------- screens

void leaveReader();

void showMessage(const String& msg) {
  g_message = msg;
  g_screen = Screen::Message;
  g_dirty = true;
}

// Lay out the reader, leaving room at the top for the Daily Bread card if it is shown.
void layoutReader() {
  g_reader.setTopInset(g_cardShown ? g_card.layout(g_canvas, W, g_size) : 0);
  g_reader.layout(g_canvas, W, g_size);
}

void openChapter(int book, int chapter, int scrollTo = 0) {
  // The card belongs to the chapter shown at startup; another chapter puts it away.
  if (g_cardShown && (book != g_cardBook || chapter != g_cardChapter)) g_cardShown = false;
  if (!g_shemaNext) shema::stop();
  if (!g_reader.load(g_pack, book, chapter)) {
    showMessage("Could not read this chapter from the SD card.");
    return;
  }
  g_book = book;
  g_chapter = chapter;
  g_reader.setVersePerLine(features::on(features::VERSE_PER_LINE));
  g_reader.setRedLetters(features::on(features::RED_LETTERS));
  layoutReader();
  g_relayout = false;
  g_scroll.stop();
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_scroll.pos = scrollTo;
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_screen = Screen::Reader;
  g_dirty = true;
  saveSoon();
}

void stepChapter(int delta) {
  int b = g_book, c = g_chapter + delta;
  if (c < 1) {
    if (b == 0) return;
    b--;
    c = g_pack.book(b).chapters;
  } else if (c > g_pack.book(b).chapters) {
    if (b == g_pack.bookCount() - 1) return;
    b++;
    c = 1;
  }
  openChapter(b, c);
}

void changeSize(int delta) {
  int s = constrain(g_size + delta, 0, rwfont::BODY_COUNT - 1);
  if (s == g_size) return;
  int verse = g_reader.verseAt((int)g_scroll.pos);  // keep the same verse at the top
  g_size = s;
  layoutReader();
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_scroll.pos = verse == 0 ? 0 : g_reader.verseY(verse);
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_dirty = true;
  saveSoon();
}

void openBooks() {
  leaveReader();
  g_grid.clear();
  g_grid.addHeader("Old Testament");
  for (int i = 0; i < g_pack.bookCount(); i++) {
    if (i == 39) g_grid.addHeader("New Testament");
    g_grid.add(g_pack.book(i).shortName, i);
  }
  g_grid.layout(W, W > H ? 8 : 4);
  g_scroll.stop();
  g_scroll.setMax(g_grid.contentHeight() - (H - BAR_H));
  // Start with the current book in view.
  g_scroll.pos = g_book >= 39 ? g_grid.contentHeight() - (H - BAR_H) : 0;
  g_scroll.setMax(g_grid.contentHeight() - (H - BAR_H));
  g_screen = Screen::Books;
  g_dirty = true;
}

void openChapters(int book) {
  g_pickBook = book;
  const Book& b = g_pack.book(book);
  if (b.chapters == 1) {  // Obadiah, Philemon, 2 John, 3 John, Jude
    openChapter(book, 1);
    return;
  }
  g_grid.clear();
  for (int c = 1; c <= b.chapters; c++) g_grid.add(String(c), c);
  g_grid.layout(W, W > H ? 10 : 5);
  g_scroll.stop();
  g_scroll.pos = 0;
  g_scroll.setMax(g_grid.contentHeight() - (H - BAR_H));
  g_screen = Screen::Chapters;
  g_dirty = true;
}

// Daily Bread: put the card away. Unless the reader has scrolled into the
// chapter, go back to where reading stopped last time.
void closeCard() {
  int cardH = g_card.height();
  int pos = (int)g_scroll.pos;
  g_cardShown = false;
  layoutReader();
  g_scroll.stop();
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_scroll.pos = pos < cardH ? g_cardReturn : pos - cardH;
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_dirty = true;
  saveSoon();
}

// Daily Bread: open the card's verse in its chapter.
void openCardVerse() {
  dailybread::Verse v = g_card.verse();
  g_cardShown = false;
  openChapter(v.book, v.chapter, 0);
  if (g_screen != Screen::Reader) return;  // the chapter could not be read
  g_scroll.pos = g_reader.verseY(v.first - 1);
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_dirty = true;
}

// Go back to the reader where it was, without reading the chapter again.
void backToReader() {
  if (g_relayout) {
    int verse = g_reader.verseAt(g_readerScroll);
    g_reader.setVersePerLine(features::on(features::VERSE_PER_LINE));
    layoutReader();
    g_readerScroll = verse == 0 ? 0 : g_reader.verseY(verse);
    g_relayout = false;
  }
  g_reader.setRedLetters(features::on(features::RED_LETTERS));
  g_scroll.stop();
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_scroll.pos = g_readerScroll;
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_screen = Screen::Reader;
  g_dirty = true;
}

// Leave the reader for another screen, remembering where it was.
void leaveReader() {
  if (g_screen == Screen::Reader) g_readerScroll = (int)g_scroll.pos;
}

void showDoc(Screen screen, const String& title) {
  g_doc.layout(g_canvas, W, std::max(40, (W - 900) / 2));
  g_docTitle = title;
  g_scroll.stop();
  g_scroll.pos = 0;
  g_scroll.setMax(g_doc.contentHeight() - (H - BAR_H));
  g_screen = screen;
  g_dirty = true;
}

// ---- Wellspring: the word study for a tapped word.
void openWord(int verse, int word) {
  leaveReader();
  bool large = g_size >= 3;
  if (!rwfont::wellspringLoaded() && !rwfont::loadWellspring(*g_pack.storage(), g_pack.root())) {
    g_doc.clear();
    g_doc.para("Wellspring could not start: " + std::string(rwfont::error().c_str()) +
                   ". Copy the fonts folder from the new data pack into the rootword folder on the SD card.",
               rwfont::body(1, rwfont::REGULAR), Doc::BODY, 20);
    showDoc(Screen::Word, "Wellspring");
    return;
  }
  const VerseData& v = g_reader.verse(verse);
  wellspring::Word w;
  w.verse = v.verse;
  w.nt = g_pack.book(g_book).nt;
  w.english = g_reader.wordText(verse, word);
  w.tag = g_reader.wordTag(verse, word);
  wellspring::build(g_pack, w, g_doc, large, features::on(features::HEBREW_POINTS));
  g_reader.setHighlight(verse, word);
  showDoc(Screen::Word, g_pack.book(g_book).name + " " + String(g_chapter) + ":" + String(v.number));
}

// ---- About: version, memory and the credits the data licences ask for.
void openAbout() {
  leaveReader();
  g_doc.clear();
  const lgfx::IFont* body = rwfont::body(1, rwfont::REGULAR);
  const lgfx::IFont* small = rwfont::body(0, rwfont::REGULAR);
  const lgfx::IFont* head = rwfont::bold(30);
  g_doc.para("Root Word", rwfont::bold(40), Doc::ACCENT, 10, true);
  g_doc.para(std::string("Version ") + ROOTWORD_VERSION + "  \xC2\xB7  " + board::name(), body, Doc::MUTED, 6, true);
  char buf[200];
  snprintf(buf, sizeof(buf), "Free memory: %.1f MB of PSRAM, %u KB of internal RAM.",
           heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1048576.0f,
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  g_doc.para("This device", head, Doc::MUTED, 34);
  g_doc.para(buf, body, Doc::BODY, 8);
  if (rwfont::wellspringLoaded())
    snprintf(buf, sizeof(buf), "Wellspring is on and its fonts use %.1f MB.", rwfont::wellspringBytes() / 1048576.0f);
  else
    snprintf(buf, sizeof(buf), "Wellspring is off, so its fonts are not loaded.");
  g_doc.para(buf, body, Doc::BODY, 8);
  g_doc.para(std::string("SD card: ") + board::sdMode() + ".", body, Doc::BODY, 8);
  g_doc.para(std::string("Screen: ") + (g_landscape ? "landscape" : "portrait") + " (setting: " +
                 ORIENT_NAMES[g_orient] + "), " +
                 (!screen::direct() ? "slow copy." : screen::hardware() ? "fast copy (picture processor)." : "fast copy (CPU)."),
             body, Doc::BODY, 8);
  g_doc.para(std::string("Tab5 keyboard: ") +
                 (!features::on(features::KEYBOARD) ? "switched off in Settings."
                  : tab5kb::attached()              ? "attached."
                                                    : "not found."),
             body, Doc::BODY, 8);

  g_doc.para("Credits", head, Doc::MUTED, 34);
  File f = g_pack.storage()->open(g_pack.root() + "/LICENSES.txt", FILE_READ);
  if (f) {
    // Lines of the file; a line starting with spaces continues the paragraph above.
    std::string para;
    auto flush = [&]() {
      if (!para.empty()) g_doc.para(para, small, Doc::BODY, 10);
      para.clear();
    };
    while (f.available()) {
      String line = f.readStringUntil('\n');
      line.trim();
      if (line.isEmpty() || line.startsWith("====")) {
        flush();
        continue;
      }
      if (!para.empty()) para += ' ';
      para += line.c_str();
    }
    flush();
    f.close();
  }
  g_doc.para("Fonts: Gentium Plus (SIL International) and Noto Serif Hebrew (Google), under the SIL Open Font "
             "License 1.1.",
             small, Doc::BODY, 10);
  // Shema voices: each voice.txt carries its own credit line.
  for (auto& v : shema::voices(*g_pack.storage(), g_pack.root())) {
    if (v.credit.isEmpty()) continue;
    g_doc.para(std::string("Shema voice \xE2\x80\x9C") + v.name.c_str() + "\xE2\x80\x9D: " + v.credit.c_str(), small,
               Doc::BODY, 10);
  }
  if (g_pack.storage()->exists(g_pack.root() + "/seek/vocab.bin"))
    g_doc.para("Seek: built from Nave's Topical Bible, R. A. Torrey's New Topical Textbook and the Treasury of "
               "Scripture Knowledge (public domain), and the model2vec potion-retrieval-32M word meanings (MIT "
               "licence, Minish Lab).",
               small, Doc::BODY, 10);
  showDoc(Screen::About, "About");
}

// ---- Settings: a switch for every feature, plus About.
constexpr int VOL_BTN = 84;  // size of the Volume row's − and + buttons

struct SettingsRow {
  enum Kind : uint8_t { SWITCH, VOICE, VOLUME, SLEEP, LAMPCOLOR, BRIGHT, ORIENT, ABOUT } kind;
  int8_t feature;
  int y, h;
};
std::vector<SettingsRow> g_rows;
std::vector<shema::Voice> g_voices;  // Shema voices on the card (read when Settings opens)
String g_settingsNote;  // shown at the top after a switch could not be turned on
int g_settingsH = 0;

// Break text into lines that fit maxW.
std::vector<String> wrap(const String& text, const lgfx::IFont* f, int maxW) {
  std::vector<String> lines;
  g_canvas.setFont(f);
  String line, word;
  String t = text + " ";
  for (size_t i = 0; i < t.length(); i++) {
    if (t[i] != ' ') {
      word += t[i];
      continue;
    }
    if (word.isEmpty()) continue;
    String test = line.isEmpty() ? word : line + " " + word;
    if (!line.isEmpty() && g_canvas.textWidth(test.c_str()) > maxW) {
      lines.push_back(line);
      line = word;
    } else {
      line = test;
    }
    word = "";
  }
  if (!line.isEmpty()) lines.push_back(line);
  return lines;
}

constexpr int ROW_M = 20;        // outside margin
constexpr int SWITCH_W = 104, SWITCH_H = 56;

int rowIndent(const SettingsRow& r) {
  if (r.kind == SettingsRow::VOICE || r.kind == SettingsRow::VOLUME || r.kind == SettingsRow::SLEEP) return 44;
  if (r.kind == SettingsRow::LAMPCOLOR) return 88;  // under Lamplight
  return r.kind == SettingsRow::SWITCH && features::info((features::Id)r.feature).parent >= 0 ? 44 : 0;
}

void layoutSettings() {
  g_rows.clear();
  int y = 20;
  if (!g_settingsNote.isEmpty()) y += 40 * (int)wrap(g_settingsNote, rwfont::body(0, rwfont::REGULAR), W - 2 * ROW_M - 20).size() + 30;
  y += 50;  // "Features" heading
  for (int i = 0; i < features::COUNT; i++) {
    const auto& inf = features::info((features::Id)i);
    if (inf.parent >= 0 && !features::on((features::Id)inf.parent)) continue;  // shown only under its parent
    SettingsRow r{SettingsRow::SWITCH, (int8_t)i, y, 0};
    int textW = W - 2 * ROW_M - rowIndent(r) - 40 - SWITCH_W - 20;
    r.h = 70 + 34 * (int)wrap(inf.about, rwfont::body(0, rwfont::REGULAR), textW).size();
    g_rows.push_back(r);
    y += r.h + 14;
    if (i == features::SHEMA && features::on(features::SHEMA)) {  // the voice choice sits under Shema
      g_rows.push_back({SettingsRow::VOICE, -1, y, 136});
      y += 136 + 14;
      g_rows.push_back({SettingsRow::VOLUME, -1, y, 136});
      y += 136 + 14;
      g_rows.push_back({SettingsRow::SLEEP, -1, y, 120});
      y += 120 + 14;
    }
    if (i == features::LAMPLIGHT && features::on(features::LAMPLIGHT)) {  // its colour sits under it
      g_rows.push_back({SettingsRow::LAMPCOLOR, -1, y, 120});
      y += 120 + 14;
    }
  }
  y += 50;  // "More" heading
  g_rows.push_back({SettingsRow::BRIGHT, -1, y, 136});
  y += 136 + 14;
  g_rows.push_back({SettingsRow::ORIENT, -1, y, 120});
  y += 134;
  g_rows.push_back({SettingsRow::ABOUT, -1, y, 120});
  y += 134;
  g_settingsH = y + 30;
}

// The chosen voice, or the first one on the card.
const shema::Voice* currentVoice() {
  for (auto& v : g_voices)
    if (v.folder == shema::voice()) return &v;
  return g_voices.empty() ? nullptr : &g_voices[0];
}

void openSettings() {
  leaveReader();
  g_settingsNote = "";
  g_voices = shema::voices(*g_pack.storage(), g_pack.root());
  layoutSettings();
  g_scroll.stop();
  g_scroll.pos = 0;
  g_scroll.setMax(g_settingsH - (H - BAR_H));
  g_screen = Screen::Settings;
  g_dirty = true;
}

void drawSwitch(int x, int y, bool on, const Theme& t) {
  uint32_t track = on ? t.verseNum : t.line;
  g_canvas.fillRoundRect(x, y, SWITCH_W, SWITCH_H, SWITCH_H / 2, track);
  int kx = on ? x + SWITCH_W - SWITCH_H / 2 : x + SWITCH_H / 2;
  g_canvas.fillCircle(kx, y + SWITCH_H / 2, SWITCH_H / 2 - 6, t.button);
}

void drawSettings(const Theme& t, int scroll) {
  int top = BAR_H;
  g_canvas.setClipRect(0, top, W, H - top);
  g_canvas.setTextDatum(textdatum_t::top_left);
  const lgfx::IFont* small = rwfont::body(0, rwfont::REGULAR);
  int y0 = top - scroll;
  int y = y0 + 20;
  if (!g_settingsNote.isEmpty()) {
    g_canvas.setFont(small);
    g_canvas.setTextColor(t.red);
    for (auto& l : wrap(g_settingsNote, small, W - 2 * ROW_M - 20)) {
      g_canvas.drawString(l.c_str(), ROW_M + 10, y);
      y += 40;
    }
  }
  bool moreDone = false;
  g_canvas.setFont(rwfont::bold(26));
  g_canvas.setTextColor(t.heading);
  g_canvas.drawString("Features", ROW_M + 10, (g_rows.empty() ? y : y0 + g_rows[0].y) - 44);
  for (auto& r : g_rows) {
    int ry = y0 + r.y;
    if ((r.kind == SettingsRow::BRIGHT || r.kind == SettingsRow::ABOUT) && !moreDone) {
      g_canvas.setFont(rwfont::bold(26));
      g_canvas.setTextColor(t.heading);
      g_canvas.drawString("More", ROW_M + 10, ry - 44);
      moreDone = true;
    }
    if (ry > H || ry + r.h < top) continue;
    int x = ROW_M + rowIndent(r);
    int w = W - ROW_M - x;
    g_canvas.fillRoundRect(x, ry, w, r.h, 16, t.button);
    g_canvas.drawRoundRect(x, ry, w, r.h, 16, t.line);
    g_canvas.setFont(rwfont::bold(30));
    g_canvas.setTextColor(t.buttonText);
    if (r.kind == SettingsRow::SWITCH) {
      const auto& inf = features::info((features::Id)r.feature);
      g_canvas.drawString(inf.title, x + 20, ry + 18);
      g_canvas.setFont(small);
      g_canvas.setTextColor(t.heading);
      int ly = ry + 62;
      int textW = w - 40 - SWITCH_W - 20;
      for (auto& l : wrap(inf.about, small, textW)) {
        g_canvas.drawString(l.c_str(), x + 20, ly);
        ly += 34;
      }
      drawSwitch(x + w - 20 - SWITCH_W, ry + (r.h - SWITCH_H) / 2, features::on((features::Id)r.feature), t);
    } else if (r.kind == SettingsRow::VOICE) {
      const shema::Voice* v = currentVoice();
      String title = v ? String("Voice: " + v->name) : String("Voice");
      String about = !v ? String("No voices on the SD card yet. Copy a voice folder into rootword/shema.")
                     : g_voices.size() > 1 ? String(v->about + (v->about.isEmpty() ? "" : " ") + "Tap for another voice.")
                                           : v->about;
      g_canvas.drawString(title.c_str(), x + 20, ry + 18);
      g_canvas.setFont(small);
      g_canvas.setTextColor(t.heading);
      int ly = ry + 62;
      for (auto& l : wrap(about, small, w - 80)) {
        if (ly > ry + r.h - 34) break;
        g_canvas.drawString(l.c_str(), x + 20, ly);
        ly += 34;
      }
      if (g_voices.size() > 1) {
        g_canvas.setFont(rwfont::bold(36));
        g_canvas.setTextColor(t.buttonText);
        g_canvas.setTextDatum(textdatum_t::middle_right);
        g_canvas.drawString("\xE2\x80\xBA", x + w - 30, ry + r.h / 2);  // ›
        g_canvas.setTextDatum(textdatum_t::top_left);
      }
    } else if (r.kind == SettingsRow::LAMPCOLOR) {
      const LampColor& lc = lampColor(g_lampColor, g_night);
      String title = String("Lamplight color: ") + LAMP_COLORS[g_lampColor].name;
      g_canvas.drawString(title.c_str(), x + 20, ry + 18);
      g_canvas.setFont(small);
      g_canvas.setTextColor(t.heading);
      g_canvas.drawString(g_lampColor == 0 ? "Orange at night, dark green by day. Tap for another color."
                                           : "Tap for another color.",
                          x + 20, ry + 62);
      // A sample word, lit the way Lamplight will show it.
      const lgfx::IFont* f = rwfont::body(1, rwfont::REGULAR);
      g_canvas.setFont(f);
      int sw = g_canvas.textWidth("Light") + 36, sh = g_canvas.fontHeight() + 16;
      int sx = x + w - 30 - sw, sy = ry + (r.h - sh) / 2;
      g_canvas.fillRoundRect(sx, sy, sw, sh, 8, lc.fill);
      g_canvas.setTextColor(lc.text);
      g_canvas.drawString("Light", sx + 18, sy + 8);
    } else if (r.kind == SettingsRow::ORIENT) {
      String title = String("Screen: ") + ORIENT_NAMES[g_orient];
      g_canvas.drawString(title.c_str(), x + 20, ry + 18);
      g_canvas.setFont(small);
      g_canvas.setTextColor(t.heading);
      g_canvas.drawString(g_orient == ORIENT_AUTO ? "Landscape while the Tab5 keyboard is attached. Tap to change."
                                                  : "Tap to change. Root Word restarts to turn the screen.",
                          x + 20, ry + 62);
    } else if (r.kind == SettingsRow::SLEEP) {
      String title = String("Sleep timer: ") + SLEEP_NAMES[g_sleep];
      g_canvas.drawString(title.c_str(), x + 20, ry + 18);
      g_canvas.setFont(small);
      g_canvas.setTextColor(t.heading);
      g_canvas.drawString("Shema stops reading after this time. Tap to change.", x + 20, ry + 62);
    } else if (r.kind == SettingsRow::VOLUME || r.kind == SettingsRow::BRIGHT) {
      char title[40];
      bool vol = r.kind == SettingsRow::VOLUME;
      if (vol) snprintf(title, sizeof(title), "Volume: %d of %d", shema::level(), shema::MAX_LEVEL);
      else snprintf(title, sizeof(title), "Brightness: %d of %d", g_bright, BRIGHT_LEVELS);
      g_canvas.drawString(title, x + 20, ry + 18);
      g_canvas.setFont(small);
      g_canvas.setTextColor(t.heading);
      g_canvas.drawString(!vol ? "Tap \xE2\x88\x92 or + for the screen."
                          : shema::headphones() ? "Headphones plugged in: the speaker is off."
                                                : "Tap \xE2\x88\x92 or + (also while it reads).",
                          x + 20, ry + 62);
      // − and + buttons at the right end of the row.
      for (int k = 0; k < 2; k++) {
        int bx = x + w - (2 - k) * (VOL_BTN + 16);
        int by = ry + (r.h - VOL_BTN) / 2;
        g_canvas.fillRoundRect(bx, by, VOL_BTN, VOL_BTN, 14, t.bar);
        g_canvas.drawRoundRect(bx, by, VOL_BTN, VOL_BTN, 14, t.line);
        g_canvas.setFont(rwfont::bold(36));
        g_canvas.setTextColor(t.buttonText);
        g_canvas.setTextDatum(textdatum_t::middle_center);
        g_canvas.drawString(k == 0 ? "\xE2\x88\x92" : "+", bx + VOL_BTN / 2, by + VOL_BTN / 2);
        g_canvas.setTextDatum(textdatum_t::top_left);
      }
    } else {
      const char* title = "About Root Word";
      const char* about = "Version, memory and credits.";
      g_canvas.drawString(title, x + 20, ry + 18);
      g_canvas.setFont(small);
      g_canvas.setTextColor(t.heading);
      g_canvas.drawString(about, x + 20, ry + 62);
      g_canvas.setFont(rwfont::bold(36));
      g_canvas.setTextColor(t.buttonText);
      g_canvas.setTextDatum(textdatum_t::middle_right);
      g_canvas.drawString("\xE2\x80\xBA", x + w - 30, ry + r.h / 2);  // ›
      g_canvas.setTextDatum(textdatum_t::top_left);
    }
  }
  g_canvas.clearClipRect();
}

// Turn a feature on or off and do what that needs (load or free memory).
void toggleFeature(features::Id id) {
  bool on = !features::on(id);
  g_settingsNote = "";
  switch (id) {
    case features::WELLSPRING:
      if (on && !rwfont::loadWellspring(*g_pack.storage(), g_pack.root())) {
        g_settingsNote = "Wellspring could not start: " + rwfont::error() +
                         ". Copy the fonts folder from the new data pack to the SD card.";
        on = false;
      } else if (!on) {
        rwfont::unloadWellspring();
        g_reader.setHighlight(-1, -1);
      }
      break;
    case features::VERSE_PER_LINE: g_relayout = true; break;
    case features::DAILY_BREAD:  // turning it on shows a card from the next start
      if (!on && g_cardShown) {
        g_cardShown = false;
        g_relayout = true;
      }
      break;
    case features::SEEK:
      if (!on) seek::unload();  // frees its index
      break;
    case features::SHEMA:
    case features::LAMPLIGHT:
      if (!on) {
        if (id == features::SHEMA) shema::stop();  // frees its buffers
        g_reader.setHighlight(-1, -1);
      }
      break;
    default: break;
  }
  features::set(id, on);
  rwlog::log("Root Word: %s %s, free PSRAM %u KB", features::info(id).title, on ? "on" : "off",
               (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  layoutSettings();  // a switch may show or hide the ones under it
  g_scroll.setMax(g_settingsH - (H - BAR_H));
  g_dirty = true;
}

// Settings: tap the Voice row to go on to the next voice on the card.
void nextVoice() {
  if (g_voices.size() < 2) return;
  const shema::Voice* v = currentVoice();
  size_t i = v ? (size_t)(v - g_voices.data()) : 0;
  const shema::Voice& next = g_voices[(i + 1) % g_voices.size()];
  shema::stop();  // the next Listen starts in the new voice
  g_reader.setHighlight(-1, -1);
  shema::setVoice(next.folder);
  g_prefs.begin("rootword", false);
  g_prefs.putString("voice", next.folder);
  g_prefs.end();
  g_dirty = true;
}

// Settings: tap the Lamplight color row to go on to the next colour.
// Restart Root Word to turn the screen (the place in the Bible is kept).
void restartForScreen() {
  saveNow();
  rwlog::log("Root Word: restarting to turn the screen");
  g_quickBoot = QUICK_BOOT;
  delay(50);
  ESP.restart();
}

bool wantLandscape() {
  if (g_orient == 1) return true;
  if (g_orient == ORIENT_AUTO) return features::on(features::KEYBOARD) && tab5kb::attached();
  return false;
}

void nextOrient() {
  g_orient = (g_orient + 1) % ORIENT_COUNT;
  g_prefs.begin("rootword", false);
  g_prefs.putUChar("orient", (uint8_t)g_orient);
  g_prefs.end();
  g_dirty = true;
  if (wantLandscape() != g_landscape) restartForScreen();
}

// Auto: turn the screen when the keyboard is plugged in or out (once it has
// stayed that way for a moment).
void updateOrient() {
  static uint32_t since = 0;
  if (g_orient != ORIENT_AUTO || wantLandscape() == g_landscape) {
    since = 0;
    return;
  }
  if (!since) since = millis();
  else if (millis() - since > 1500) restartForScreen();
}

void nextLampColor() {
  g_lampColor = (g_lampColor + 1) % LAMP_COLOR_COUNT;
  applyLampColor();
  g_prefs.begin("rootword", false);
  g_prefs.putUChar("lampcol", (uint8_t)g_lampColor);
  g_prefs.end();
  g_dirty = true;
}

// Settings: the − and + buttons on the Volume row (the rest of the row does nothing).
void volumeTap(int x, const SettingsRow& r) {
  int right = W - ROW_M;
  int minusX = right - 2 * (VOL_BTN + 16), plusX = right - (VOL_BTN + 16);
  int step = x >= plusX - 8 ? +1 : x >= minusX - 8 ? -1 : 0;
  if (!step) return;
  int l = shema::level() + step;
  if (l < 1 || l > shema::MAX_LEVEL) return;
  shema::setLevel(l);  // heard straight away if it is reading
  g_prefs.begin("rootword", false);
  g_prefs.putUChar("vol", (uint8_t)l);
  g_prefs.end();
  g_dirty = true;
}

void brightTap(int x) {
  int right = W - ROW_M;
  int minusX = right - 2 * (VOL_BTN + 16), plusX = right - (VOL_BTN + 16);
  int step = x >= plusX - 8 ? +1 : x >= minusX - 8 ? -1 : 0;
  int l = g_bright + step;
  if (!step || l < 1 || l > BRIGHT_LEVELS) return;
  g_bright = l;
  applyBrightness();
  g_prefs.begin("rootword", false);
  g_prefs.putUChar("bright", (uint8_t)l);
  g_prefs.end();
  g_dirty = true;
}

void startSleepTimer() {
  g_fadeStartMs = 0;
  g_sleepEndMs = SLEEP_MIN[g_sleep] ? millis() + SLEEP_MIN[g_sleep] * 60000UL : 0;
}

void nextSleep() {
  g_sleep = (g_sleep + 1) % SLEEP_COUNT;
  if (shema::active()) startSleepTimer();  // counts from now
  g_prefs.begin("rootword", false);
  g_prefs.putUChar("sleep", (uint8_t)g_sleep);
  g_prefs.end();
  g_dirty = true;
}

void settingsTap(int x, int y) {
  int docY = y - BAR_H + (int)g_scroll.pos;
  for (auto& r : g_rows) {
    if (docY < r.y || docY >= r.y + r.h || x < ROW_M + rowIndent(r)) continue;
    if (r.kind == SettingsRow::SWITCH) toggleFeature((features::Id)r.feature);
    else if (r.kind == SettingsRow::VOICE) nextVoice();
    else if (r.kind == SettingsRow::VOLUME) volumeTap(x, r);
    else if (r.kind == SettingsRow::BRIGHT) brightTap(x);
    else if (r.kind == SettingsRow::SLEEP) nextSleep();
    else if (r.kind == SettingsRow::LAMPCOLOR) nextLampColor();
    else if (r.kind == SettingsRow::ORIENT) nextOrient();
    else openAbout();
    return;
  }
}

// ---------------------------------------------------------------- drawing

void layoutButtons() {
  g_buttons.clear();
  int m = 14;
  if (g_screen == Screen::Reader) {
    g_buttons.push_back({(int16_t)m, (int16_t)m, 170, (int16_t)(BAR_H - 2 * m), BTN_BOOKS, "Books"});
    // The book/chapter button; the battery sits on the bar to its right.
    int battW = g_battPct >= 0 ? 160 : 0;
    g_buttons.push_back({(int16_t)(170 + 2 * m), (int16_t)m, (int16_t)(W - 170 - 3 * m - battW),
                         (int16_t)(BAR_H - 2 * m), BTN_TITLE, ""});
    // Footer: ‹ Prev | A- | A+ | Night | (Listen) | Next ›
    bool listen = features::on(features::SHEMA);
    static char listenBuf[24];
    const char* listenLabel = shema::active() && !shema::paused() ? "Pause" : "Listen";
    if (shema::active() && g_sleepEndMs) {  // sleep timer: minutes left
      uint32_t now = millis();
      int left = g_sleepEndMs > now ? (int)((g_sleepEndMs - now + 59999) / 60000) : 0;
      snprintf(listenBuf, sizeof(listenBuf), "%s %dm", listenLabel, left);
      listenLabel = listenBuf;
    } else if (shema::active() && g_sleep == SLEEP_COUNT - 1) {
      snprintf(listenBuf, sizeof(listenBuf), "%s \xC2\xB7", listenLabel);  // ends with the chapter
      listenLabel = listenBuf;
    }
    const int ids[] = {BTN_PREV, BTN_SMALLER, BTN_LARGER, BTN_NIGHT, BTN_LISTEN, BTN_NEXT};
    const char* labels[] = {"‹ Prev", "A−", "A+", g_night ? "Day" : "Night", listenLabel, "Next ›"};
    const int weights[] = {3, 2, 2, 3, 3, 3};
    int n = listen ? 6 : 5;
    int total = listen ? 16 : 13, avail = W - (n + 1) * m, x = m, y = H - BAR_H + m;
    for (int k = 0; k < n; k++) {
      int i = (!listen && k == 4) ? 5 : k;  // without Shema: no Listen button
      int w = avail * weights[i] / total;
      if (k == n - 1) w = W - m - x;  // last button takes what rounding left over
      g_buttons.push_back({(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)(BAR_H - 2 * m), ids[i], labels[i]});
      x += w + m;
    }
  } else if (g_screen == Screen::Books || g_screen == Screen::Chapters) {
    bool seekOn = g_screen == Screen::Books && features::on(features::SEEK);
    bool marksOn = g_screen == Screen::Books && features::on(features::BOOKMARKS);
    int16_t bh = (int16_t)(BAR_H - 2 * m);
    g_buttons.push_back({(int16_t)m, (int16_t)m, (int16_t)(seekOn && marksOn ? 140 : 170), bh, BTN_BACK,
                         g_screen == Screen::Chapters ? "‹ Books" : "‹ Back"});
    if (g_screen == Screen::Books) {
      int sw = seekOn && marksOn ? 170 : 190;
      g_buttons.push_back({(int16_t)(W - m - sw), (int16_t)m, (int16_t)sw, bh, BTN_SETTINGS, "Settings"});
      if (seekOn && marksOn) {
        g_buttons.push_back({(int16_t)(2 * m + 140), (int16_t)m, 140, bh, BTN_SEEK, "Seek"});
        g_buttons.push_back({(int16_t)(3 * m + 280), (int16_t)m, (int16_t)(W - 5 * m - 280 - sw), bh, BTN_BOOKMARKS,
                             "Bookmarks"});
      } else if (seekOn) {
        g_buttons.push_back({(int16_t)(W / 2 - 110), (int16_t)m, 220, bh, BTN_SEEK, "Seek"});
      } else if (marksOn) {
        g_buttons.push_back({(int16_t)(W / 2 - 120), (int16_t)m, 240, bh, BTN_BOOKMARKS, "Bookmarks"});
      }
    }
  } else if (g_screen == Screen::Settings || g_screen == Screen::Word || g_screen == Screen::About ||
             g_screen == Screen::Seek || g_screen == Screen::Bookmarks) {
    g_buttons.push_back({(int16_t)m, (int16_t)m, 170, (int16_t)(BAR_H - 2 * m), BTN_BACK, "\xE2\x80\xB9 Back"});
  }
}

void drawBar(int y, const Theme& t) {
  g_canvas.fillRect(0, y, W, BAR_H, t.bar);
  g_canvas.drawFastHLine(0, y == 0 ? BAR_H - 1 : y, W, t.line);
}

// Thin progress bar along the bottom of the header showing where you are in the chapter.
void drawProgress(const Theme& t) {
  g_canvas.fillRect(0, BAR_H - 4, W, 3, t.bar);
  g_canvas.drawFastHLine(0, BAR_H - 1, W, t.line);
  if (g_scroll.max() > 0) {
    int w = (int)(W * g_scroll.pos / g_scroll.max());
    g_canvas.fillRect(0, BAR_H - 4, w, 4, t.verseNum);
  }
}

// Small timing readout in the bottom-right corner of the header (diagnostic builds).
void drawPerf(const Theme& t) {
  g_canvas.fillRect(184, BAR_H - 24, W - 184, 20, t.bar);
  if (g_perfText.isEmpty()) return;
  g_canvas.setFont(rwfont::bold(16));
  g_canvas.setTextColor(t.heading);
  g_canvas.setTextDatum(textdatum_t::bottom_right);
  g_canvas.drawString(g_perfText.c_str(), W - 10, BAR_H - 6);
  g_canvas.setTextDatum(textdatum_t::top_left);
  g_perfChanged = false;
}

void drawCentered(const String& s, int y, const lgfx::IFont* f, uint32_t color) {
  g_canvas.setFont(f);
  g_canvas.setTextColor(color);
  g_canvas.setTextDatum(textdatum_t::middle_center);
  g_canvas.drawString(s.c_str(), W / 2, y);
  g_canvas.setTextDatum(textdatum_t::top_left);
}

// Word-wrap a message in the middle of the screen.
void drawMessage(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  drawCentered("Root Word", H / 3, rwfont::bold(40), t.verseNum);
  const lgfx::IFont* f = rwfont::body(1, rwfont::REGULAR);
  g_canvas.setFont(f);
  g_canvas.setTextColor(t.text);
  int y = H / 3 + 80, left = W / 12, right = W - W / 12, x = left, lh = 46;
  String word;
  String msg = g_message + " ";
  for (size_t i = 0; i < msg.length(); i++) {
    char ch = msg[i];
    if (ch == ' ' || ch == '\n') {
      int w = g_canvas.textWidth(word.c_str());
      if (x + w > right && x > left) {
        x = left;
        y += lh;
      }
      g_canvas.drawString(word.c_str(), x, y);
      x += w + g_canvas.textWidth(" ");
      if (ch == '\n') {
        x = left;
        y += lh;
      }
      word = "";
    } else {
      word += ch;
    }
  }
  drawCentered(String("Version ") + ROOTWORD_VERSION + "  ·  " + board::name(), H - 80, rwfont::bold(22),
               t.heading);
}

// Where each screen row comes from: the text ring for the reader's text area,
// otherwise the full-screen canvas.
const uint16_t* rowSource(int y, void*) {
  if (g_screen == Screen::Reader && y >= BAR_H && y < H - BAR_H) {
    int viewH = H - 2 * BAR_H;
    return (const uint16_t*)g_text.getBuffer() + ((y - BAR_H + g_ring) % viewH) * W;
  }
  return (const uint16_t*)g_canvas.getBuffer() + y * W;
}

// Copy screen rows [y0, y1) to the screen.
// Canvas rows [y0, y1) to the screen. In landscape they go through copyRows(),
// which turns them with the picture processor.
void presentCanvas(int y0, int y1) {
  if (y0 >= y1) return;
  if (screen::turned()) screen::copyRows((const uint16_t*)g_canvas.getBuffer(), H, y0, y1 - y0, y0);
  else screen::present(y0, y1, rowSource, nullptr);
}

void present(int y0, int y1) {
  if (screen::direct()) {
    if (g_screen != Screen::Reader) {
      presentCanvas(y0, y1);
      return;
    }
    // Reader: the bars come from the canvas, the text area from the ring, which
    // is copied as at most two blocks (before and after the ring wraps).
    int top = BAR_H, bottom = H - BAR_H, viewH = bottom - top;
    if (y0 < top) presentCanvas(y0, std::min(y1, top));
    int a = std::max(y0, top), b = std::min(y1, bottom);
    const uint16_t* ring = (const uint16_t*)g_text.getBuffer();
    while (a < b) {
      int r = (a - top + g_ring) % viewH;
      int n = std::min(b - a, viewH - r);
      screen::copyRows(ring, viewH, r, n, a);
      a += n;
    }
    if (y1 > bottom) presentCanvas(std::max(y0, bottom), y1);
    return;
  }
  // Fallback: assemble the rows in the canvas and let M5GFX copy them.
  if (g_screen == Screen::Reader) {
    for (int y = std::max(y0, BAR_H); y < std::min(y1, H - BAR_H); y++)
      memcpy((uint16_t*)g_canvas.getBuffer() + y * W, rowSource(y, nullptr), W * 2);
  }
  M5.Display.setClipRect(0, y0, W, y1 - y0);
  g_canvas.pushSprite(0, 0);
  M5.Display.clearClipRect();
}

void drawSeek(const Theme& t);
void drawBookmarks(const Theme& t);
void drawToast(const Theme& t);
void refreshMarks();
void drawBattery(const Theme& t, int x, int y, uint32_t bg);

void render() {
  const Theme& t = theme();
  layoutButtons();
  if (g_screen == Screen::Message) {
    drawMessage(t);
  } else if (g_screen == Screen::Seek) {
    drawSeek(t);
  } else if (g_screen == Screen::Bookmarks) {
    drawBookmarks(t);
  } else if (g_screen == Screen::Settings || g_screen == Screen::Word || g_screen == Screen::About) {
    g_canvas.fillScreen(t.bg);
    if (g_screen == Screen::Settings) drawSettings(t, (int)g_scroll.pos);
    else g_doc.render(g_canvas, t, BAR_H, H - BAR_H, (int)g_scroll.pos);
    drawBar(0, t);
    String title = g_screen == Screen::Settings ? String("Settings") : g_docTitle;
    g_canvas.setFont(rwfont::bold(36));
    g_canvas.setTextColor(t.barText);
    g_canvas.setTextDatum(textdatum_t::middle_center);
    g_canvas.drawString(title.c_str(), (W + 184) / 2, BAR_H / 2);
    g_canvas.setTextDatum(textdatum_t::top_left);
    for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
    drawBattery(t, W - 20, BAR_H / 2, t.bar);
  } else if (g_screen == Screen::Reader) {
    g_canvas.fillScreen(t.bg);
    g_ring = 0;
    g_text.fillScreen(t.bg);
    refreshMarks();
    g_reader.render(g_text, t, 0, H - 2 * BAR_H, (int)g_scroll.pos);
    if (g_cardShown) g_card.render(g_text, t, g_night, -(int)g_scroll.pos, 0, H - 2 * BAR_H);
    drawBar(0, t);
    drawBar(H - BAR_H, t);
    for (auto& b : g_buttons) {
      if (b.id == BTN_TITLE) {
        String title = g_pack.book(g_book).name + " " + String(g_chapter);
        g_canvas.setFont(rwfont::bold(36));
        if (g_canvas.textWidth(title.c_str()) > b.w - 16) g_canvas.setFont(rwfont::bold(28));  // long book names
        g_canvas.setTextColor(t.barText);
        g_canvas.setTextDatum(textdatum_t::middle_center);
        g_canvas.drawString(title.c_str(), b.x + b.w / 2, b.y + b.h / 2);
        g_canvas.setTextDatum(textdatum_t::top_left);
      } else {
        drawButton(g_canvas, b, t, rwfont::bold(30));
      }
    }
    drawPerf(t);
    drawProgress(t);
    drawBattery(t, W - 20, BAR_H / 2, t.bar);
    drawToast(t);
  } else {
    g_canvas.fillScreen(t.bg);
    int selected = g_screen == Screen::Books ? g_book : (g_pickBook == g_book ? g_chapter : -1);
    g_grid.render(g_canvas, t, BAR_H, H - BAR_H, (int)g_scroll.pos, selected);
    drawBar(0, t);
    String title = g_screen == Screen::Books
                       ? String(features::on(features::SEEK) || features::on(features::BOOKMARKS) ? "" : "Choose a book")
                                             : g_pack.book(g_pickBook).name;
    g_canvas.setFont(rwfont::bold(36));
    g_canvas.setTextColor(t.barText);
    g_canvas.setTextDatum(textdatum_t::middle_center);
    g_canvas.drawString(title.c_str(), g_screen == Screen::Books ? (184 + W - 14 - 190) / 2 : (W + 200) / 2, BAR_H / 2);
    g_canvas.setTextDatum(textdatum_t::top_left);
    for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
  }
  present(0, H);
  g_drawnScroll = (int)g_scroll.pos;
  g_dirty = false;
  g_scrolled = false;
}

// Scrolling the reader: move what is already drawn and draw only the rows that
// scrolled into view, instead of redrawing every line of text each frame.
uint32_t g_lastWaitUs = 0;

void renderScroll() {
  g_scrolled = false;
  g_lastWaitUs = 0;
  int top = BAR_H, viewH = H - 2 * BAR_H;
  int s = (int)g_scroll.pos;
  int d = s - g_drawnScroll;
  if (d == 0) return;
  if (g_screen != Screen::Reader || std::abs(d) >= viewH) {
    if (g_screen == Screen::Reader) g_perf.full++;
    render();
    return;
  }
  const Theme& t = theme();
  g_perf.pixels += std::abs(d);
  uint32_t a = micros();
  // Move the ring by d rows, then draw the rows that came into view.
  g_ring = ((g_ring + d) % viewH + viewH) % viewH;
  uint32_t b = micros();
  int first = d > 0 ? viewH - d : 0, count = std::abs(d);  // text-area rows to draw
  while (count > 0) {
    int r0 = (first + g_ring) % viewH;
    int n = std::min(count, viewH - r0);  // stop at the end of the ring
    g_text.fillRect(0, r0, W, n, t.bg);
    g_reader.render(g_text, t, r0 - first, viewH, s, r0, n);
    if (g_cardShown) g_card.render(g_text, t, g_night, r0 - first - s, r0, n);
    first += n;
    count -= n;
  }
  g_perf.scrollUs += b - a;
  g_perf.textUs += micros() - b;
  if (g_perfChanged) drawPerf(t);
  drawProgress(t);
  // Copy to the screen just after it finishes a refresh, and only the rows that
  // changed (timing readout, progress line, text area).
  uint32_t w0 = micros();
  vsync::wait();
  g_lastWaitUs = micros() - w0;
  uint32_t c = micros();
  present(BAR_H - 24, top + viewH);
  uint32_t pu = micros() - c;
  g_perf.pushUs += pu;
  if (pu > g_perf.pushMaxUs) g_perf.pushMaxUs = pu;
  g_drawnScroll = s;
}

// ---------------------------------------------------------------- input

// ---------------------------------------------------------------- battery

// The Tab5 runs on two Li-ion cells in series. M5Unified reads the pack voltage
// (INA226) and whether current flows in (charging). The voltage is smoothed and
// turned into a percentage with a Li-ion curve, so the number does not jump.
bool g_battCharging = false;
float g_battCellMv = 0;    // smoothed voltage per cell
uint32_t g_battMs = 0;

int cellPercent(float mv) {
  static const float V[] = {3400, 3550, 3650, 3700, 3750, 3800, 3850, 3920, 4000, 4100, 4180};
  if (mv <= V[0]) return 0;
  for (int i = 1; i < 11; i++) {
    if (mv < V[i]) return (int)((i - 1) * 10 + 10 * (mv - V[i - 1]) / (V[i] - V[i - 1]));
  }
  return 100;
}

void updateBattery() {
  uint32_t now = millis();
  if (g_battMs && now - g_battMs < 5000) return;
  g_battMs = now;
  int mv = M5.Power.getBatteryVoltage();  // the whole pack
  if (mv < 5000 || mv > 9000) return;     // no reading
  float cell = mv / 2.0f;
  g_battCellMv = g_battCellMv == 0 ? cell : g_battCellMv * 0.85f + cell * 0.15f;
  bool charging = M5.Power.isCharging();
  int pct = cellPercent(g_battCellMv);
  // Move the shown number only by whole steps that last (no flicker at a boundary).
  if (g_battPct < 0 || abs(pct - g_battPct) >= 2 || charging != g_battCharging) {
    if (pct != g_battPct || charging != g_battCharging) g_dirty = true;
    g_battPct = pct;
    g_battCharging = charging;
  }
}

// Battery outline with its fill, the percentage to its left, and a bolt when
// charging. Right edge at x, centred on y.
void drawBattery(const Theme& t, int x, int y, uint32_t bg) {
  if (g_battPct < 0) return;
  int bw = 40, bh = 20, bx = x - bw - 4, by = y - bh / 2;
  uint32_t col = g_battPct <= 15 && !g_battCharging ? 0xC62828u : t.barText;
  (void)bg;  // drawn on a freshly drawn bar or button, so nothing to clear
  g_canvas.drawRoundRect(bx, by, bw, bh, 4, col);
  g_canvas.fillRect(bx + bw, y - 4, 4, 8, col);
  int fw = (bw - 6) * g_battPct / 100;
  if (fw > 0) g_canvas.fillRect(bx + 3, by + 3, fw, bh - 6, col);
  if (g_battCharging) {  // a small bolt over the battery
    int cx = bx + bw / 2;
    g_canvas.fillTriangle(cx + 3, by - 2, cx - 7, y + 1, cx + 1, y + 1, 0xF9A825u);
    g_canvas.fillTriangle(cx - 3, by + bh + 2, cx + 7, y - 1, cx - 1, y - 1, 0xF9A825u);
  }
  g_canvas.setFont(rwfont::bold(22));
  g_canvas.setTextColor(col);
  g_canvas.setTextDatum(textdatum_t::middle_right);
  g_canvas.drawString((String(g_battPct) + "%").c_str(), bx - 8, y);
  g_canvas.setTextDatum(textdatum_t::top_left);
}

// ---------------------------------------------------------------- Seek

// Find a passage from a question in your own words (see seek.h). The screen:
// a text box, the results (scrolling), and an on-screen keyboard. A keyboard
// attached to the Tab5 types into the same box (seekChar()).
std::string g_seekText;
std::vector<seek::Result> g_seekResults;
String g_seekNote;            // shown instead of results (hint, "Seeking...", error)
std::vector<int> g_seekRowY;  // document y of each result
int g_seekDocH = 0;

constexpr int SEEK_BOX_H = 88;
constexpr int KEY_H = 96, KEY_GAP = 7;
const char* KEY_ROWS[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};

// Go to a verse adds a row of digits and a ':' key.
int seekKeyRows() { return features::on(features::SEEK_GOTO) ? 5 : 4; }
int seekResultsTop() { return BAR_H + 16 + SEEK_BOX_H + 12; }

// Where the keyboard and the results go. Portrait: results above a full-width
// keyboard. Landscape: results on the left, a smaller keyboard on the right.
struct SeekGeom {
  int kbX, kbW, kbTop, keyH;  // on-screen keyboard
  int resX, resW, resBottom;  // results
};
SeekGeom seekGeom() {
  SeekGeom g;
  int rows = seekKeyRows();
  if (W > H) {
    g.keyH = 72;
    g.kbW = W * 11 / 20;
    g.kbX = W - g.kbW;
    g.resX = 0;
    g.resW = g.kbX;
    g.resBottom = H;
  } else {
    g.keyH = KEY_H;
    g.kbW = W;
    g.kbX = 0;
    g.resX = 0;
    g.resW = W;
  }
  g.kbTop = H - (rows * (g.keyH + KEY_GAP) + KEY_GAP);
  if (W <= H) g.resBottom = g.kbTop;
  return g;
}
int seekResultsBottom() { return seekGeom().resBottom; }

struct Key {
  int x, y, w, h;
  int ch;  // a letter or digit, ' ', ':', 8 (backspace), '\n' (seek), 1 (clear)
  const char* label;
};

void seekKeys(std::vector<Key>& keys) {
  keys.clear();
  SeekGeom g = seekGeom();
  bool digits = features::on(features::SEEK_GOTO);
  int top = g.kbTop + KEY_GAP, kh = g.keyH, L = g.kbX, R = g.kbX + g.kbW;  // keyboard's left and right edges
  int kw = (g.kbW - 11 * KEY_GAP) / 10;
  if (digits) {
    int x = L + KEY_GAP;
    for (const char* d = "1234567890"; *d; d++, x += kw + KEY_GAP) keys.push_back({x, top, kw, kh, *d, nullptr});
    top += kh + KEY_GAP;
  }
  for (int r = 0; r < 3; r++) {
    const char* row = KEY_ROWS[r];
    int n = strlen(row);
    int x = L + (g.kbW - (n * kw + (n - 1) * KEY_GAP)) / 2;
    if (r == 2) x = L + KEY_GAP + kw / 2;
    int y = top + r * (kh + KEY_GAP);
    for (int i = 0; i < n; i++, x += kw + KEY_GAP) keys.push_back({x, y, kw, kh, row[i], nullptr});
    if (r == 2) keys.push_back({x, y, R - KEY_GAP - x, kh, 8, nullptr});  // backspace, drawn
  }
  // Bottom row: Clear, [:], space, Seek.
  int y = top + 3 * (kh + KEY_GAP);
  int cw = kw * 2;
  int seekW = cw + kw / 2;
  keys.push_back({L + KEY_GAP, y, cw, kh, 1, "Clear"});
  int x = L + KEY_GAP * 2 + cw;
  if (digits) {
    keys.push_back({x, y, kw, kh, ':', nullptr});
    x += kw + KEY_GAP;
  }
  keys.push_back({R - KEY_GAP - seekW, y, seekW, kh, '\n', "Seek"});
  keys.push_back({x, y, (R - KEY_GAP - seekW) - KEY_GAP - x, kh, ' ', "space"});
}

void layoutSeekResults() {
  g_seekRowY.clear();
  int y = 8;
  for (size_t i = 0; i < g_seekResults.size(); i++) {
    g_seekRowY.push_back(y);
    y += 46 + 2 * 38 + 22;  // reference, two lines of the verse, gap
  }
  g_seekDocH = y;
  g_scroll.stop();
  g_scroll.pos = 0;
  g_scroll.setMax(g_seekDocH - (seekResultsBottom() - seekResultsTop()));
}

void openSeek() {
  leaveReader();
  g_screen = Screen::Seek;
  if (g_seekResults.empty() && g_seekNote.isEmpty())
    g_seekNote = features::on(features::SEEK_GOTO)
                     ? "Describe what you remember, in your own words: \"the man swallowed by a fish\", "
                       "\"love is patient\". Or type a verse, such as John 3:16. Then tap Seek."
                     : "Describe what you remember, in your own words: \"the man swallowed by a fish\", "
                       "\"Jesus said he is God\", \"love is patient\". Then tap Seek.";
  layoutSeekResults();
  g_dirty = true;
}

// Go to a verse: if the Seek text is a reference ("John 3:16", "Ps 23"), open it
// straight away. Returns false if it is not one (then it is sought as words).
bool goToReference() {
  if (!features::on(features::SEEK_GOTO)) return false;
  std::vector<verseref::BookNames> names;
  for (int i = 0; i < g_pack.bookCount(); i++) {
    const Book& b = g_pack.book(i);
    names.push_back({b.name.c_str(), b.shortName.c_str(), b.osis.c_str(), b.chapters});
  }
  verseref::Ref r;
  if (!verseref::parse(g_seekText, names, r)) return false;
  const Book& b = g_pack.book(r.book);
  if (r.chapter > b.chapters) {
    g_seekResults.clear();
    g_seekNote = b.name + (b.chapters == 1 ? " has 1 chapter." : " has " + String(b.chapters) + " chapters.");
    layoutSeekResults();
    g_dirty = true;
    return true;
  }
  int verses = g_pack.versesInChapter(g_pack.chapterIndex(r.book, r.chapter));
  if (r.verse > verses) {
    g_seekResults.clear();
    g_seekNote = b.name + " " + String(r.chapter) + " has " + String(verses) + " verses.";
    layoutSeekResults();
    g_dirty = true;
    return true;
  }
  rwlog::log("Root Word: Seek goes to %s %d:%d", b.name.c_str(), r.chapter, r.verse);
  openChapter(r.book, r.chapter, 0);
  if (g_screen != Screen::Reader) return true;
  if (r.verse > 1) g_scroll.pos = g_reader.verseY(r.verse - 1);
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_dirty = true;
  return true;
}

void runSeek() {
  if (g_seekText.find_first_not_of(' ') == std::string::npos) return;
  if (goToReference()) return;
  g_seekResults.clear();
  g_seekNote = seek::loaded() ? "Seeking..." : "Opening the Seek index (the first time takes a few seconds)...";
  layoutSeekResults();
  render();
  if (!seek::loaded() && !seek::load(*g_pack.storage(), g_pack.root())) {
    g_seekNote = seek::error();
    g_dirty = true;
    return;
  }
  std::vector<uint32_t> chapterFirst;
  for (int i = 0; i <= 1189; i++) chapterFirst.push_back(g_pack.chapterFirstVerse(i));
  std::vector<int> bookFirst;
  for (int i = 0; i < g_pack.bookCount(); i++) bookFirst.push_back(g_pack.book(i).firstChapter);
  if (!seek::search(g_seekText, chapterFirst, bookFirst, g_seekResults)) {
    g_seekNote = seek::error();
  } else {
    g_seekNote = g_seekResults.empty() ? "Nothing found. Try other words." : "";
  }
  layoutSeekResults();
  g_dirty = true;
}

// One character from the on-screen keyboard or an attached keyboard.
void seekChar(int ch) {
  if (ch == 8) {
    if (!g_seekText.empty()) g_seekText.pop_back();
  } else if (ch == 1) {
    g_seekText.clear();
  } else if (ch == '\n' || ch == '\r') {
    runSeek();
    return;
  } else if (ch >= 32 && ch < 127 && g_seekText.size() < 120) {
    g_seekText += (char)ch;
  }
  g_dirty = true;
}

String seekRef(const seek::Result& r) {
  String s = g_pack.book(r.book).name + " " + String(r.chapter) + ":" + String(r.first);
  if (r.last > r.first) s += "-" + String(r.last);
  return s;
}

void seekTap(int x, int y) {
  std::vector<Key> keys;
  seekKeys(keys);
  // Each key's touch area reaches halfway into the gaps around it.
  for (auto& k : keys) {
    int g = KEY_GAP / 2 + 1;
    if (x >= k.x - g && x < k.x + k.w + g && y >= k.y - g && y < k.y + k.h + g) {
      seekChar(k.ch);
      return;
    }
  }
  int top = seekResultsTop();
  SeekGeom g = seekGeom();
  if (y < top || y >= g.resBottom || x < g.resX || x >= g.resX + g.resW) return;
  int docY = y - top + (int)g_scroll.pos;
  for (size_t i = 0; i < g_seekRowY.size(); i++) {
    int y0 = g_seekRowY[i], y1 = i + 1 < g_seekRowY.size() ? g_seekRowY[i + 1] : g_seekDocH;
    if (docY >= y0 && docY < y1) {
      const seek::Result& r = g_seekResults[i];
      openChapter(r.book, r.chapter, 0);
      if (g_screen != Screen::Reader) return;
      g_scroll.pos = g_reader.verseY(r.best - 1);
      g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
      g_dirty = true;
      return;
    }
  }
}

// Cut a verse to fit `lines` lines of `width` pixels, with "..." at the end.
std::vector<std::string> seekLines(const std::string& text, int width, int lines) {
  std::vector<std::string> out;
  std::string line, word;
  size_t i = 0;
  auto fits = [&](const std::string& s) { return g_canvas.textWidth(s.c_str()) <= width; };
  while (i <= text.size()) {
    if (i == text.size() || text[i] == ' ') {
      std::string test = line.empty() ? word : line + " " + word;
      if (!line.empty() && !fits(test)) {
        out.push_back(line);
        line = word;
        if ((int)out.size() == lines) break;
      } else {
        line = test;
      }
      word.clear();
    } else {
      word += text[i];
    }
    i++;
  }
  if ((int)out.size() < lines && !line.empty()) out.push_back(line);
  if ((int)out.size() == lines && i < text.size()) {
    std::string& last = out.back();
    while (!last.empty() && !fits(last + "...")) last.pop_back();
    last += "...";
  }
  return out;
}

void drawSeek(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  SeekGeom g = seekGeom();
  int top = seekResultsTop(), resBottom = g.resBottom, rx = g.resX, rw = g.resW;
  // Results (or a note), clipped to their area.
  g_canvas.setClipRect(rx, top, rw, resBottom - top);
  int scroll = (int)g_scroll.pos;
  if (!g_seekNote.isEmpty()) {
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_canvas.setTextColor(t.heading);
    int y = top + 20;
    for (auto& l : seekLines(g_seekNote.c_str(), rw - 80, 8)) {
      g_canvas.drawString(l.c_str(), rx + 40, y);
      y += 40;
    }
  }
  for (size_t i = 0; i < g_seekResults.size(); i++) {
    int y = top + g_seekRowY[i] - scroll;
    if (y > resBottom || y + 140 < top) continue;
    const seek::Result& r = g_seekResults[i];
    g_canvas.setFont(rwfont::bold(30));
    g_canvas.setTextColor(t.verseNum);
    g_canvas.drawString(seekRef(r).c_str(), rx + 32, y);
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_canvas.setTextColor(t.text);
    std::string text = std::to_string(r.best) + " " + r.text;
    int ly = y + 46;
    for (auto& l : seekLines(text, rw - 64, 2)) {
      g_canvas.drawString(l.c_str(), rx + 32, ly);
      ly += 38;
    }
    g_canvas.drawFastHLine(rx + 32, y + 46 + 2 * 38 + 10, rw - 64, t.line);
  }
  g_canvas.clearClipRect();

  // The text box.
  int bx = 24, by = BAR_H + 16, bw = W - 48;
  g_canvas.fillRoundRect(bx, by, bw, SEEK_BOX_H, 16, t.button);
  g_canvas.drawRoundRect(bx, by, bw, SEEK_BOX_H, 16, t.line);
  g_canvas.setFont(rwfont::body(1, rwfont::REGULAR));
  g_canvas.setTextDatum(textdatum_t::middle_left);
  if (g_seekText.empty()) {
    g_canvas.setTextColor(t.heading);
    g_canvas.drawString("What do you remember?", bx + 20, by + SEEK_BOX_H / 2);
  } else {
    // Show the end of what was typed if it is too long for the box.
    std::string shown = g_seekText + "|";
    while (shown.size() > 1 && g_canvas.textWidth(shown.c_str()) > bw - 40) shown.erase(0, 1);
    g_canvas.setTextColor(t.text);
    g_canvas.drawString(shown.c_str(), bx + 20, by + SEEK_BOX_H / 2);
  }
  g_canvas.setTextDatum(textdatum_t::top_left);

  // The keyboard.
  g_canvas.fillRect(g.kbX, g.kbTop, g.kbW, H - g.kbTop, t.bar);
  g_canvas.drawFastHLine(g.kbX, g.kbTop, g.kbW, t.line);
  if (g.kbX > 0) g_canvas.drawFastVLine(g.kbX, g.kbTop, H - g.kbTop, t.line);
  std::vector<Key> keys;
  seekKeys(keys);
  for (auto& k : keys) {
    bool action = k.ch == '\n';
    g_canvas.fillRoundRect(k.x, k.y, k.w, k.h, 12, action ? t.verseNum : t.button);
    g_canvas.drawRoundRect(k.x, k.y, k.w, k.h, 12, t.line);
    g_canvas.setFont(k.label && k.ch != 8 ? rwfont::bold(28) : rwfont::bold(36));
    g_canvas.setTextColor(action ? t.bg : t.buttonText);
    g_canvas.setTextDatum(textdatum_t::middle_center);
    if (k.ch == 8) {
      // Backspace: drawn, since the fonts have no \u232B (it showed as an empty box).
      uint32_t ink = t.buttonText, bg = t.button;
      int cx = k.x + k.w / 2, cy = k.y + k.h / 2;
      int bw = 60, bh = 40, tip = 18;  // body width/height, length of the point
      int left = cx - bw / 2, top = cy - bh / 2;
      g_canvas.fillRoundRect(left + tip, top, bw - tip, bh, 6, ink);  // round on the right only:
      g_canvas.fillRect(left + tip - 1, top, 8, bh, ink);              // square where it meets the point
      g_canvas.fillTriangle(left, cy, left + tip, top, left + tip, top + bh, ink);
      int xc = left + tip + (bw - tip) / 2, d = 8;  // the cross, in the key's colour
      g_canvas.drawWideLine(xc - d, cy - d, xc + d, cy + d, 2.5f, bg);
      g_canvas.drawWideLine(xc - d, cy + d, xc + d, cy - d, 2.5f, bg);
    } else {
      char one[2] = {(char)k.ch, 0};
      g_canvas.drawString(k.label ? (k.ch == ' ' ? "" : k.label) : one, k.x + k.w / 2, k.y + k.h / 2);
    }
    g_canvas.setTextDatum(textdatum_t::top_left);
  }

  drawBar(0, t);
  g_canvas.setFont(rwfont::bold(36));
  g_canvas.setTextColor(t.barText);
  g_canvas.setTextDatum(textdatum_t::middle_center);
  g_canvas.drawString("Seek", (W + 184) / 2, BAR_H / 2);
  g_canvas.setTextDatum(textdatum_t::top_left);
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
  drawBattery(t, W - 20, BAR_H / 2, t.bar);
}

// ---------------------------------------------------------------- Bookmarks

// Kept on the SD card as rootword/bookmarks.txt, one "Book chapter:verse" per
// line ("John 3:16"), newest first; the file can be edited by hand.
struct Bookmark {
  int book, chapter, verse;
};
std::vector<Bookmark> g_marks;
bool g_marksLoaded = false;
std::vector<std::string> g_markText;  // verse text, for the list
String g_toast;                        // a short note over the reader ("Bookmarked John 3:16")
uint32_t g_toastUntil = 0;

String markRef(const Bookmark& b) {
  return g_pack.book(b.book).name + " " + String(b.chapter) + ":" + String(b.verse);
}

void loadBookmarks() {
  if (g_marksLoaded) return;
  g_marksLoaded = true;
  g_marks.clear();
  File f = g_pack.storage()->open(g_pack.root() + "/bookmarks.txt", FILE_READ);
  if (!f) return;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    int sp = line.lastIndexOf(' '), colon = line.lastIndexOf(':');
    if (sp <= 0 || colon < sp) continue;
    String name = line.substring(0, sp);
    int c = line.substring(sp + 1, colon).toInt(), v = line.substring(colon + 1).toInt();
    for (int b = 0; b < g_pack.bookCount(); b++) {
      const Book& bk = g_pack.book(b);
      if (bk.name.equalsIgnoreCase(name) || bk.shortName.equalsIgnoreCase(name) || bk.osis.equalsIgnoreCase(name)) {
        if (c >= 1 && c <= bk.chapters && v >= 1) g_marks.push_back({b, c, v});
        break;
      }
    }
  }
  f.close();
}

void saveBookmarks() {
  File f = g_pack.storage()->open(g_pack.root() + "/bookmarks.txt", FILE_WRITE);
  if (!f) return;
  for (auto& b : g_marks) f.print(markRef(b) + "\n");
  f.close();
}

// Tell the reader which verses of the open chapter are bookmarked.
void refreshMarks() {
  std::vector<uint8_t> m;
  if (features::on(features::BOOKMARKS)) {
    loadBookmarks();
    int n = g_pack.versesInChapter(g_pack.chapterIndex(g_book, g_chapter));
    m.assign(n, 0);
    for (auto& b : g_marks)
      if (b.book == g_book && b.chapter == g_chapter && b.verse >= 1 && b.verse <= n) m[b.verse - 1] = 1;
  }
  g_reader.setMarked(m);
}

void showToast(const String& s) {
  g_toast = s;
  g_toastUntil = millis() + 2000;
  g_dirty = true;
}

// verse: index within the chapter shown in the reader
void toggleBookmark(int verse) {
  loadBookmarks();
  int vn = g_reader.verse(verse).number;
  for (size_t i = 0; i < g_marks.size(); i++) {
    if (g_marks[i].book == g_book && g_marks[i].chapter == g_chapter && g_marks[i].verse == vn) {
      String ref = markRef(g_marks[i]);
      g_marks.erase(g_marks.begin() + i);
      saveBookmarks();
      showToast("Bookmark removed: " + ref);
      return;
    }
  }
  g_marks.insert(g_marks.begin(), {g_book, g_chapter, vn});
  saveBookmarks();
  showToast("Bookmark added: " + markRef(g_marks.front()));
}

// Shown over the reader's bottom bar (the text area is drawn from its own buffer).
void drawToast(const Theme& t) {
  if (!g_toastUntil) return;
  g_canvas.setFont(rwfont::bold(30));
  int w = W - 28, h = BAR_H - 28;
  int x = 14, y = H - BAR_H + 14;
  g_canvas.fillRoundRect(x, y, w, h, 20, t.verseNum);
  g_canvas.setTextColor(t.bg);
  g_canvas.setTextDatum(textdatum_t::middle_center);
  g_canvas.drawString(g_toast.c_str(), W / 2, y + h / 2);
  g_canvas.setTextDatum(textdatum_t::top_left);
}

constexpr int MARK_ROW_H = 46 + 2 * 38 + 22;
constexpr int MARK_X_W = 90;  // the remove (×) area at the right of each row

void layoutBookmarks() {
  g_markText.clear();
  for (auto& b : g_marks) {
    std::string t;
    uint32_t gv = g_pack.chapterFirstVerse(g_pack.chapterIndex(b.book, b.chapter)) + b.verse - 1;
    g_pack.readLine("kjv", gv, t);
    g_markText.push_back(t);
  }
  g_scroll.stop();
  g_scroll.pos = 0;
  g_scroll.setMax(8 + (int)g_marks.size() * MARK_ROW_H - (H - BAR_H));
}

void openBookmarks() {
  leaveReader();
  loadBookmarks();
  layoutBookmarks();
  g_screen = Screen::Bookmarks;
  g_dirty = true;
}

void bookmarksTap(int x, int y) {
  int docY = y - BAR_H + (int)g_scroll.pos - 8;
  if (docY < 0) return;
  size_t i = docY / MARK_ROW_H;
  if (i >= g_marks.size()) return;
  if (x >= W - MARK_X_W) {  // remove it
    g_marks.erase(g_marks.begin() + i);
    saveBookmarks();
    float keep = g_scroll.pos;
    layoutBookmarks();
    g_scroll.pos = std::min<float>(keep, (float)g_scroll.max());
    g_dirty = true;
    return;
  }
  Bookmark b = g_marks[i];
  openChapter(b.book, b.chapter, 0);
  if (g_screen != Screen::Reader) return;
  g_scroll.pos = g_reader.verseY(b.verse - 1);
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_dirty = true;
}

void drawBookmarks(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  int top = BAR_H, scroll = (int)g_scroll.pos;
  if (g_marks.empty()) {
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_canvas.setTextColor(t.heading);
    int y = top + 40;
    for (auto& l : seekLines("No bookmarks yet. In the reader, press and hold a verse to bookmark it; do the same "
                             "again to remove it. The list is kept in rootword/bookmarks.txt on the SD card.",
                             W - 80, 8)) {
      g_canvas.drawString(l.c_str(), 40, y);
      y += 40;
    }
  }
  for (size_t i = 0; i < g_marks.size(); i++) {
    int y = top + 8 + (int)i * MARK_ROW_H - scroll;
    if (y > H || y + MARK_ROW_H < top) continue;
    g_canvas.setFont(rwfont::bold(30));
    g_canvas.setTextColor(t.verseNum);
    g_canvas.drawString(markRef(g_marks[i]).c_str(), 32, y);
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_canvas.setTextColor(t.text);
    int ly = y + 46;
    for (auto& l : seekLines(g_markText[i], W - 64 - MARK_X_W, 2)) {
      g_canvas.drawString(l.c_str(), 32, ly);
      ly += 38;
    }
    g_canvas.setFont(rwfont::bold(40));
    g_canvas.setTextColor(t.heading);
    g_canvas.setTextDatum(textdatum_t::middle_center);
    g_canvas.drawString("\xC3\x97", W - MARK_X_W / 2 - 10, y + MARK_ROW_H / 2 - 10);  // ×
    g_canvas.setTextDatum(textdatum_t::top_left);
    g_canvas.drawFastHLine(32, y + MARK_ROW_H - 12, W - 64, t.line);
  }
  drawBar(0, t);
  g_canvas.setFont(rwfont::bold(36));
  g_canvas.setTextColor(t.barText);
  g_canvas.setTextDatum(textdatum_t::middle_center);
  g_canvas.drawString("Bookmarks", (W + 184) / 2, BAR_H / 2);
  g_canvas.setTextDatum(textdatum_t::top_left);
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
  drawBattery(t, W - 20, BAR_H / 2, t.bar);
}

// ---------------------------------------------------------------- Shema and Lamplight

// The Listen / Pause button.
void listen() {
  if (shema::active()) {
    if (shema::paused()) shema::resume();
    else shema::pause();
    g_dirty = true;  // button label
    return;
  }
  // Start with the verse at the top of the screen.
  int verse = g_scroll.pos <= 0 ? 0 : g_reader.verseAt((int)g_scroll.pos);
  if (!shema::play(*g_pack.storage(), g_pack.root(), g_book, g_chapter, verse)) {
    g_readerScroll = (int)g_scroll.pos;
    g_doc.clear();
    g_doc.para(shema::error(), rwfont::body(1, rwfont::REGULAR), Doc::BODY, 20);
    g_doc.para("Shema reads from the shema folder inside rootword on the SD card. Copy it over from the "
               "Shema audio pack with a card reader, or turn Shema off in Settings.",
               rwfont::body(1, rwfont::REGULAR), Doc::MUTED, 20);
    showDoc(Screen::Word, "Shema");
    return;
  }
  startSleepTimer();
  rwlog::log("Root Word: Shema reading %s %d from verse %d, free PSRAM %u KB",
               g_pack.book(g_book).name.c_str(), g_chapter, verse + 1,
               (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  g_dirty = true;
}

// Called every loop: go on to the next chapter, and move the Lamplight.
// Sleep timer: fade the reading out over 4 seconds, then stop it. Also keeps the
// Listen button's minutes current.
void updateSleep() {
  static int shownLeft = -1;
  if (!g_sleepEndMs || !shema::active()) {
    if (!shema::active()) g_sleepEndMs = 0;
    return;
  }
  uint32_t now = millis();
  int left = g_sleepEndMs > now ? (int)((g_sleepEndMs - now + 59999) / 60000) : 0;
  if (left != shownLeft) {
    shownLeft = left;
    if (g_screen == Screen::Reader) g_dirty = true;
  }
  if (shema::paused() || now < g_sleepEndMs) return;
  if (!g_fadeStartMs) g_fadeStartMs = now;
  uint32_t f = now - g_fadeStartMs;
  if (f < 4000) {
    M5.Speaker.setVolume((uint8_t)(255 * shema::level() / 10 * (4000 - f) / 4000));
    return;
  }
  shema::stop();
  shema::setLevel(shema::level());  // the volume as it was, for next time
  g_sleepEndMs = 0;
  g_fadeStartMs = 0;
  g_reader.setHighlight(-1, -1);
  g_dirty = true;
}

// Dim the screen after a while without a touch; a touch wakes it (and is not
// taken as a tap).
bool updateDim() {
  uint32_t now = millis();
  bool touching = M5.Touch.getCount() > 0;
  if (touching || !g_lastTouchMs || (shema::active() && !shema::paused())) g_lastTouchMs = now;
  if (g_dimmed) {
    if (!touching) return false;
    g_dimmed = false;
    applyBrightness();
    while (M5.Touch.getDetail().isPressed()) {  // let go of the waking touch
      M5.update();
      delay(10);
    }
    return true;
  }
  if (features::on(features::DIM_IDLE) && now - g_lastTouchMs > DIM_AFTER_MS) {
    g_dimmed = true;
    M5.Display.setBrightness(std::max(6, brightnessValue(g_bright) / 6));
  }
  return false;
}

void updateShema() {
  bool hp = shema::headphones();
  shema::poll();  // headphone jack
  if (hp != shema::headphones() && g_screen == Screen::Settings) g_dirty = true;
  if (shema::finishedChapter()) {
    bool last = g_book == g_pack.bookCount() - 1 && g_chapter == g_pack.book(g_book).chapters;
    bool sleepHere = g_sleep == SLEEP_COUNT - 1;  // sleep timer: "End of the chapter"
    if (!last && !sleepHere && g_screen == Screen::Reader) {
      g_shemaNext = true;
      stepChapter(+1);
      g_shemaNext = false;
      if (!shema::play(*g_pack.storage(), g_pack.root(), g_book, g_chapter, 0)) g_dirty = true;
    }
    g_reader.setHighlight(-1, -1);
    g_dirty = true;
    return;
  }
  if (!shema::active()) return;
  if (!features::on(features::LAMPLIGHT) || g_screen != Screen::Reader) return;
  uint32_t now = millis();
  if (now - g_lampCheckMs < 40 || g_scroll.moving()) return;
  g_lampCheckMs = now;
  int verse, word;
  if (!shema::current(verse, word)) return;
  if (verse == g_reader.highlightVerse() && word == g_reader.highlightWord()) return;
  g_reader.setHighlight(verse, word);
  // Keep the word being read in view, unless the reader was just scrolled by hand.
  int y = g_reader.wordY(verse, word);
  int viewH = H - 2 * BAR_H;
  int lineH = g_reader.lineHeight();
  if (y >= 0 && now - g_userScrollMs > 4000 &&
      (y < (int)g_scroll.pos || y + 2 * lineH > (int)g_scroll.pos + viewH)) {
    g_scroll.pos = constrain(y - viewH / 4, 0, std::max(0, g_reader.contentHeight() - viewH));
  }
  g_dirty = true;
}

void onButton(int id);

// ---------------------------------------------------------------- Tab5 keyboard

// Scroll the current screen by dy pixels (keyboard arrows and page keys).
void keyScroll(int dy) {
  float before = g_scroll.pos;
  g_scroll.stop();
  g_scroll.pos = constrain(g_scroll.pos + dy, 0.0f, (float)g_scroll.max());
  if (g_scroll.pos == before) return;
  g_scrolled = true;
  if (g_screen == Screen::Reader) {
    saveSoon();
    g_userScrollMs = millis();
  }
}

// Keys from the M5Stack Tab5 Keyboard. In Seek they type; elsewhere the arrows
// and page keys scroll, Esc goes back, and in the reader Left/Right change the
// chapter, Enter is Listen and / opens Seek.
void handleKeys() {
  if (!features::on(features::KEYBOARD)) return;
  for (int k; (k = tab5kb::read()) != tab5kb::NONE;) {
    g_lastTouchMs = millis();  // a key counts as a touch for dimming
    if (g_dimmed) {
      g_dimmed = false;
      applyBrightness();
      continue;  // the waking key does nothing else
    }
    int view = (g_screen == Screen::Seek ? seekResultsBottom() - seekResultsTop()
                : g_screen == Screen::Reader ? H - 2 * BAR_H
                                             : H - BAR_H);
    int line = g_screen == Screen::Reader ? g_reader.lineHeight() * 2 : 120;
    switch (k) {
      case tab5kb::UP: keyScroll(-line); continue;
      case tab5kb::DOWN: keyScroll(line); continue;
      case tab5kb::PAGE_UP: keyScroll(-(view * 9 / 10)); continue;
      case tab5kb::PAGE_DOWN: keyScroll(view * 9 / 10); continue;
      case tab5kb::HOME: keyScroll(-(int)g_scroll.pos); continue;
      case tab5kb::END: keyScroll(g_scroll.max()); continue;
      default: break;
    }
    if (g_screen == Screen::Seek) {
      if (k == tab5kb::ESC) onButton(BTN_BACK);
      else if (k == tab5kb::ENTER) seekChar('\n');
      else if (k == tab5kb::BACKSPACE || k == tab5kb::DEL) seekChar(8);
      else if (k >= 32 && k < 127) seekChar(k);
      continue;
    }
    if (g_screen == Screen::Reader) {
      if (k == tab5kb::LEFT) stepChapter(-1);
      else if (k == tab5kb::RIGHT) stepChapter(+1);
      else if (k == ' ') keyScroll(H - 2 * BAR_H - g_reader.lineHeight());
      else if (k == tab5kb::ENTER && features::on(features::SHEMA)) listen();
      else if (k == '/' && features::on(features::SEEK)) openSeek();
      else if (k == tab5kb::ESC) openBooks();
      continue;
    }
    if (g_screen == Screen::Message) continue;
    if (k == tab5kb::ESC || k == tab5kb::BACKSPACE) {
      if (g_screen == Screen::Books) backToReader();
      else onButton(BTN_BACK);
    }
  }
}

void onButton(int id) {
  switch (id) {
    case BTN_BOOKS: openBooks(); break;
    case BTN_TITLE: openChapters(g_book); break;
    case BTN_PREV: stepChapter(-1); break;
    case BTN_NEXT: stepChapter(+1); break;
    case BTN_SMALLER: changeSize(-1); break;
    case BTN_LARGER: changeSize(+1); break;
    case BTN_NIGHT:
      g_night = !g_night;
      applyLampColor();
      g_dirty = true;
      saveSoon();
      break;
    case BTN_SETTINGS: openSettings(); break;
    case BTN_SEEK: openSeek(); break;
    case BTN_BOOKMARKS: openBookmarks(); break;
    case BTN_LISTEN: listen(); break;
    case BTN_BACK:
      if (g_screen == Screen::Chapters) {
        openBooks();
      } else if (g_screen == Screen::Settings) {
        openBooks();
      } else if (g_screen == Screen::About) {
        openSettings();
      } else if (g_screen == Screen::Word) {
        backToReader();
      } else if (g_screen == Screen::Seek || g_screen == Screen::Bookmarks) {
        openBooks();
      } else {
        backToReader();
      }
      break;
  }
}

void handleInput() {
  Tap tap;
  int top = BAR_H;
  int bottom = g_screen == Screen::Reader ? H - BAR_H : H;
  if (g_screen == Screen::Seek) {  // only the results scroll
    top = seekResultsTop();
    bottom = seekResultsBottom();
  }
  if (g_scroll.update(tap, top, bottom)) {
    g_scrolled = true;
    if (g_screen == Screen::Reader) {
      saveSoon();
      g_userScrollMs = millis();
    }
  }
  if (!tap.happened) return;
  if (g_screen == Screen::Message) {
    if (g_tapToContinue) {
      g_tapToContinue = false;
      openChapter(g_book, g_chapter, (int)g_scroll.pos);
    }
    return;
  }
  for (auto& b : g_buttons) {
    if (b.contains(tap.x, tap.y)) {
      onButton(b.id);
      return;
    }
  }
  if (g_screen == Screen::Seek) {
    seekTap(tap.x, tap.y);
    return;
  }
  if (g_screen == Screen::Bookmarks) {
    bookmarksTap(tap.x, tap.y);
    return;
  }
  if (tap.y < top || tap.y >= bottom) return;
  if (g_screen == Screen::Reader) {
    // Daily Bread: the card above the chapter.
    int docY = tap.y - BAR_H + (int)g_scroll.pos;
    if (g_cardShown && docY < g_card.height()) {
      switch (g_card.hit(tap.x, docY)) {
        case dailybread::Card::CLOSE: closeCard(); return;
        case dailybread::Card::OPEN: openCardVerse(); return;
        case dailybread::Card::NONE: break;
      }
    }
    int verse, word;
    // Bookmarks: press and hold a verse to keep it (or let it go).
    if (tap.held && features::on(features::BOOKMARKS) &&
        g_reader.wordAt(tap.x, tap.y - BAR_H + (int)g_scroll.pos, verse, word)) {
      toggleBookmark(verse);
      return;
    }
    // Wellspring: tap a word to see the Greek or Hebrew behind it.
    if (features::on(features::WELLSPRING) &&
        g_reader.wordAt(tap.x, tap.y - BAR_H + (int)g_scroll.pos, verse, word))
      openWord(verse, word);
    return;
  }
  if (g_screen == Screen::Settings) {
    settingsTap(tap.x, tap.y);
    return;
  }
  if (g_screen == Screen::Books) {
    int id = g_grid.hit(tap.x, tap.y, top, (int)g_scroll.pos);
    if (id >= 0) openChapters(id);
  } else if (g_screen == Screen::Chapters) {
    int id = g_grid.hit(tap.x, tap.y, top, (int)g_scroll.pos);
    if (id >= 1) {
      int restore = (g_pickBook == g_book && id == g_chapter) ? (int)g_scroll.pos : 0;
      openChapter(g_pickBook, id, g_pickBook == g_book && id == g_chapter ? restore : 0);
    }
  }
}

}  // namespace

void setup() {
  board::begin();
  // The screen's orientation must be known before anything is drawn.
  features::load();
  {
    Preferences p;
    p.begin("rootword", true);
    g_orient = p.getUChar("orient", 0);
    p.end();
    if (g_orient >= ORIENT_COUNT) g_orient = 0;
  }
  // A finger on the screen while Root Word starts means portrait, and sets the
  // setting back to Portrait (a way out if landscape is ever hard to use).
  if (g_orient != 0) {
    bool held = false;
    for (int i = 0; i < 6 && !held; i++) {
      M5.update();
      held = M5.Touch.getCount() > 0;
      delay(30);
    }
    if (held) {
      g_orient = 0;
      Preferences p;
      p.begin("rootword", false);
      p.putUChar("orient", 0);
      p.end();
    }
  }
  tab5kb::begin();  // looks for the keyboard; cheap when it is not there
  if (g_orient == ORIENT_AUTO && features::on(features::KEYBOARD)) tab5kb::waitFor(800);
  g_landscape = wantLandscape();
  board::setLandscape(g_landscape);
  bool quickBoot = g_quickBoot == QUICK_BOOT;
  g_quickBoot = 0;
  bool synced = vsync::begin();
  bool fastCopy = screen::begin();
  W = M5.Display.width();
  H = M5.Display.height();

  g_canvas.setColorDepth(16);
  g_canvas.setPsram(true);
  g_text.setColorDepth(16);
  g_text.setPsram(true);
  if (!g_canvas.createSprite(W, H) || !g_text.createSprite(W, H - 2 * BAR_H)) {
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setTextColor(TFT_WHITE);
    M5.Display.drawString("Root Word: not enough memory for the screen buffer", 20, 20);
    while (true) delay(1000);
  }

  // Simple boot screen with the built-in font, until the SD card is open.
  g_canvas.fillScreen(0x02070Eu);
  g_canvas.setFont(&lgfx::fonts::DejaVu40);
  g_canvas.setTextColor(0xC9A36Bu);
  g_canvas.setTextDatum(textdatum_t::middle_center);
  g_canvas.drawString("Root Word", W / 2, H / 2 - 30);
  g_canvas.setFont(&lgfx::fonts::DejaVu18);
  g_canvas.setTextColor(0x8A8070u);
  g_canvas.drawString("Opening the SD card...", W / 2, H / 2 + 30);
  g_canvas.setTextDatum(textdatum_t::top_left);
  g_canvas.pushSprite(0, 0);

  loadSettings();

  fs::FS* sd = board::mountSD();
  applyBrightness();
  if (!sd) {
    showMessage("No SD card found. Insert a FAT32 microSD card that has the rootword folder on it, then restart.");
    return;
  }
  // Boot animation (rootword/boot on the SD card). A tap skips it.
  bool haveBoot = !quickBoot && features::on(features::BOOT_ANIMATION) && bootscreen::begin(*sd, "/rootword");
  if (haveBoot) bootscreen::playAnimation(g_canvas);

  if (!g_pack.open(*sd)) {
    showMessage(g_pack.error() + " Copy the rootword folder to the root of the SD card, then restart.");
    return;
  }
  int saved = (int)g_scroll.pos;
  if (g_chapter < 1 || g_chapter > g_pack.book(g_book).chapters) g_chapter = 1;

  if (!rwfont::begin(*sd, g_pack.root())) {
    // Keep going with the built-in font, but say what is missing.
    Serial.printf("Root Word: %s\n", rwfont::error().c_str());
    showMessage("The smooth fonts were not found (" + rwfont::error() +
                "). Copy the fonts folder into the rootword folder on the SD card, then restart. "
                "Tap anywhere to read with the basic font for now.");
    g_tapToContinue = true;
    return;
  }
  if (features::on(features::WELLSPRING) && !rwfont::loadWellspring(*sd, g_pack.root()))
    rwlog::log("Root Word: Wellspring fonts not loaded: %s", rwfont::error().c_str());
  rwlog::log("Root Word %s: fonts loaded, SD mode %s, refresh sync %s, fast copy %s (rotation %d, %s)",
               ROOTWORD_VERSION, board::sdMode(), synced ? "on" : "off", fastCopy ? "on" : "off", screen::rotation(),
               screen::hardware() ? "picture processor" : "CPU");
  if (haveBoot) {
    // Hold the logo for a moment (a tap moves on straight away).
    bootscreen::showLogo(g_canvas, "Version " ROOTWORD_VERSION);
    uint32_t until = millis() + 1500;
    while (millis() < until) {
      M5.update();
      if (M5.Touch.getDetail().wasPressed()) break;
      delay(10);
    }
    // Let go of that touch so it doesn't count as a tap in the reader.
    while (M5.Touch.getDetail().isPressed()) {
      M5.update();
      delay(10);
    }
  }
  if (features::on(features::DAILY_BREAD)) {
    dailybread::Verse v;
    if (dailybread::draw(g_pack, features::on(features::DAILY_WHOLE), v)) {
      g_card.set(v);
      g_card.loadIcon(*g_pack.storage(), g_pack.root());  // the loaf picture, if it is on the card
      g_cardShown = true;
      g_cardBook = g_book;
      g_cardChapter = g_chapter;
      g_cardReturn = saved;
      saved = 0;  // open at the top so the card is seen
      rwlog::log("Root Word: Daily Bread %s", v.reference.c_str());
    } else {
      rwlog::log("Root Word: Daily Bread: %s", dailybread::error().c_str());
    }
  }
  openChapter(g_book, g_chapter, saved);
}

void loop() {
  M5.update();
  if (!updateDim()) handleInput();
  handleKeys();
  updateOrient();
  if (g_dirty) {
    render();
    g_lastFrameMs = millis();
  } else if (g_scrolled && (vsync::available() || millis() - g_lastFrameMs >= FRAME_MS)) {
    // With the refresh signal, renderScroll() waits for it, so frames follow the screen.
    g_lastFrameMs = millis();
    uint32_t t0 = micros();
    renderScroll();
    uint32_t total = micros() - t0;
    perfFrame(total - g_lastWaitUs, g_lastWaitUs);
  }
  perfReport();
  updateShema();
  updateSleep();
  updateBattery();
  if (g_saveAt && millis() > g_saveAt) saveNow();
  if (!g_cardShown && g_card.hasIcon()) g_card.freeIcon();  // the card was put away
  if (g_toastUntil && millis() > g_toastUntil) {  // the bookmark note has been shown long enough
    g_toastUntil = 0;
    g_dirty = true;
  }
  delay(g_scroll.moving() ? 1 : 10);
}
