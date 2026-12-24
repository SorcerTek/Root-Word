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

#include "cores.h"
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
#include "study.h"
#include "ui.h"
#include "rwlog.h"
#include "tab5kb.h"
#include "verseref.h"
#include "waymarks.h"
#include "wellspring.h"

#ifndef ROOTWORD_VERSION
#define ROOTWORD_VERSION "dev"
#endif

namespace {

enum class Screen { Reader, Books, Chapters, Message, Settings, Word, About, Seek, Bookmarks, Verse, Note, Notes, Study, Guide, Practice, Branches, Map, PlaceVerses, Atlas };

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
  BTN_NOTES,
  BTN_STUDY,
  BTN_GUIDE_READ,
  BTN_GUIDE_NOTE,
  BTN_MAPS,
  BTN_CLOSER,
  BTN_FARTHER,
  BTN_PLACE,
  BTN_ATLAS,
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

int booksViewH();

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
  int view = booksViewH();
  g_scroll.setMax(g_grid.contentHeight() - view);
  // Start with the current book in view.
  g_scroll.pos = g_book >= 39 ? g_grid.contentHeight() - view : 0;
  g_scroll.setMax(g_grid.contentHeight() - view);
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
  if (g_pack.storage()->exists(g_pack.root() + "/branches.idx"))
    g_doc.para("Branches: the Treasury of Scripture Knowledge (public domain), and closeness in meaning worked out with the "
               "sentence model bge-base-en-v1.5 by BAAI (MIT licence).", small, Doc::BODY, 10);
  if (g_pack.storage()->exists(g_pack.root() + "/waymarks.map"))
    g_doc.para("Waymarks. Places: Bible Geocoding Data by OpenBible.info (CC BY 4.0), matched here to the words of the KJV. "
               "Coasts, rivers and lakes: Natural Earth (public domain). "
               "Hills of the Holy Land: produced using Copernicus WorldDEM\xE2\x84\xA2-90 \xC2\xA9" " DLR e.V. 2010-2014 and \xC2\xA9" " Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved. "
               "The organisations in charge of the Copernicus programme by law or by delegation do not incur any liability for any use of the Copernicus WorldDEM\xE2\x84\xA2-90. "
               "Old maps: Atlas of the Historical Geography of the Holy Land, George Adam Smith and J. G. Bartholomew, 1915, scanned by the Internet Archive.",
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

bool guideBar();
extern int g_mapPanel, g_plateShown;
extern bool g_guideHasRef;
extern verseref::Ref g_guideRef;
extern int g_guide;
extern std::vector<study::Guide> g_guides;
bool booksBar() {
  return features::on(features::SEEK) || features::on(features::BOOKMARKS) || features::on(features::NOTES) ||
         features::on(features::STUDY) || features::on(features::WAYMARKS);
}
int booksViewH() { return H - BAR_H - (booksBar() ? BAR_H : 0); }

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
    int16_t bh = (int16_t)(BAR_H - 2 * m);
    g_buttons.push_back({(int16_t)m, (int16_t)m, 170, bh, BTN_BACK, g_screen == Screen::Chapters ? "‹ Books" : "‹ Back"});
    if (g_screen == Screen::Books) {
      g_buttons.push_back({(int16_t)(W - m - 190), (int16_t)m, 190, bh, BTN_SETTINGS, "Settings"});
      // The bottom bar: Seek, Bookmarks, Notes, Study, Maps (those that are switched on).
      std::vector<std::pair<int, const char*>> tools;
      if (features::on(features::SEEK)) tools.push_back({BTN_SEEK, "Seek"});
      if (features::on(features::BOOKMARKS)) tools.push_back({BTN_BOOKMARKS, "Bookmarks"});
      if (features::on(features::NOTES)) tools.push_back({BTN_NOTES, "Notes"});
      if (features::on(features::STUDY)) tools.push_back({BTN_STUDY, "Study"});
      if (features::on(features::WAYMARKS)) tools.push_back({BTN_MAPS, "Maps"});
      int n = (int)tools.size(), x = m;
      for (int k = 0; k < n; k++) {
        int w = (W - (n + 1) * m) / n;
        if (k == n - 1) w = W - m - x;
        g_buttons.push_back({(int16_t)x, (int16_t)(H - BAR_H + m), (int16_t)w, bh, tools[k].first, tools[k].second});
        x += w + m;
      }
    }
  } else if (g_screen == Screen::Note) {
    g_buttons.push_back({(int16_t)m, (int16_t)m, 170, (int16_t)(BAR_H - 2 * m), BTN_BACK, "\xE2\x80\xB9 Done"});
  } else if (g_screen != Screen::Message) {
    g_buttons.push_back({(int16_t)m, (int16_t)m, 170, (int16_t)(BAR_H - 2 * m), BTN_BACK, "\xE2\x80\xB9 Back"});
    if (g_screen == Screen::Map) {
      int s = 88, by = H - g_mapPanel - 18 - s;
      g_buttons.push_back({(int16_t)(W - 18 - s), (int16_t)by, (int16_t)s, (int16_t)s, BTN_FARTHER, "\xE2\x88\x92"});
      g_buttons.push_back({(int16_t)(W - 18 - s), (int16_t)(by - s - 14), (int16_t)s, (int16_t)s, BTN_CLOSER, "+"});
      if (g_plateShown < 0) g_buttons.push_back({18, (int16_t)by, 220, (int16_t)s, BTN_ATLAS, "Old maps"});
      if (g_mapPanel) {
        int n = (int)waymarks::chosenPlace().verses.size();
        g_buttons.push_back({(int16_t)(W - 32 - 230), (int16_t)(H - g_mapPanel + 18), 230, 82, BTN_PLACE,
                             String(n) + (n == 1 ? " verse \xE2\x80\xBA" : " verses \xE2\x80\xBA")});
      }
    }
    if (guideBar()) {
      bool read = g_guideHasRef, note = features::on(features::NOTES) && !g_guides[g_guide].note.isEmpty();
      int16_t y = (int16_t)(H - BAR_H + m), bh = (int16_t)(BAR_H - 2 * m);
      static String readLabel;
      if (read) {
        const verseref::Ref& r = g_guideRef;
        readLabel = "Read " + g_pack.book(r.book).shortName + " " + String(r.chapter) + ":" + String(r.verse) +
                    (r.lastVerse > r.verse ? "-" + String(r.lastVerse) : String(""));
      }
      if (read && note) {
        int w = (W - 3 * m) / 2;
        g_buttons.push_back({(int16_t)m, y, (int16_t)w, bh, BTN_GUIDE_READ, readLabel});
        g_buttons.push_back({(int16_t)(2 * m + w), y, (int16_t)(W - 3 * m - w), bh, BTN_GUIDE_NOTE, "Start a note"});
      } else if (read) {
        g_buttons.push_back({(int16_t)m, y, (int16_t)(W - 2 * m), bh, BTN_GUIDE_READ, readLabel});
      } else if (note) {
        g_buttons.push_back({(int16_t)m, y, (int16_t)(W - 2 * m), bh, BTN_GUIDE_NOTE, "Start a note"});
      }
    }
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
  else if (g_screen == Screen::Map) {  // smoother with a core for each half
    int mid = (y0 + y1) / 2;
    cores::both([&](int half) { screen::present(half ? mid : y0, half ? y1 : mid, rowSource, nullptr); });
  } else screen::present(y0, y1, rowSource, nullptr);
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
void drawVerseMenu(const Theme& t);
void drawNote(const Theme& t);
void drawNotesList(const Theme& t);
void drawBranches(const Theme& t);
void drawMap(const Theme& t);
extern int g_mapPanel;
bool g_mapDrawn = false;  // the whole map screen is on the canvas
// While the map moves, only the map itself is drawn again.
bool mapOnly() { return g_screen == Screen::Map && g_mapDrawn && waymarks::moving(); }
void drawPlaceVerses(const Theme& t);
void drawAtlas(const Theme& t);
void drawStudy(const Theme& t);
void drawPractice(const Theme& t);
void drawButtonFit(const Button& b, const Theme& t);
void drawToast(const Theme& t);
void refreshMarks();
void drawBattery(const Theme& t, int x, int y, uint32_t bg);

void render() {
  const Theme& t = theme();
  layoutButtons();
  if (g_screen != Screen::Map) g_mapDrawn = false;
  bool moving = mapOnly();
  if (g_screen == Screen::Message) {
    drawMessage(t);
  } else if (g_screen == Screen::Seek) {
    drawSeek(t);
  } else if (g_screen == Screen::Bookmarks) {
    drawBookmarks(t);
  } else if (g_screen == Screen::Verse) {
    drawVerseMenu(t);
  } else if (g_screen == Screen::Note) {
    drawNote(t);
  } else if (g_screen == Screen::Notes) {
    drawNotesList(t);
  } else if (g_screen == Screen::Branches) {
    drawBranches(t);
  } else if (g_screen == Screen::Map) {
    drawMap(t);
  } else if (g_screen == Screen::PlaceVerses) {
    drawPlaceVerses(t);
  } else if (g_screen == Screen::Atlas) {
    drawAtlas(t);
  } else if (g_screen == Screen::Study) {
    drawStudy(t);
  } else if (g_screen == Screen::Practice) {
    drawPractice(t);
  } else if (g_screen == Screen::Settings || g_screen == Screen::Word || g_screen == Screen::About ||
             g_screen == Screen::Guide) {
    g_canvas.fillScreen(t.bg);
    if (g_screen == Screen::Settings) drawSettings(t, (int)g_scroll.pos);
    else g_doc.render(g_canvas, t, BAR_H, H - BAR_H - (guideBar() ? BAR_H : 0), (int)g_scroll.pos);
    if (guideBar()) drawBar(H - BAR_H, t);
    drawBar(0, t);
    String title = g_screen == Screen::Settings ? String("Settings") : g_docTitle;
    g_canvas.setFont(rwfont::bold(36));
    g_canvas.setTextColor(t.barText);
    g_canvas.setTextDatum(textdatum_t::middle_center);
    g_canvas.drawString(title.c_str(), (W + 184) / 2, BAR_H / 2);
    g_canvas.setTextDatum(textdatum_t::top_left);
    for (auto& b : g_buttons) drawButtonFit(b, t);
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
    bool bar = g_screen == Screen::Books && booksBar();
    g_grid.render(g_canvas, t, BAR_H, bar ? booksViewH() : H - BAR_H, (int)g_scroll.pos, selected);
    drawBar(0, t);
    if (bar) drawBar(H - BAR_H, t);
    String title = g_screen == Screen::Books ? String("Books") : g_pack.book(g_pickBook).name;
    g_canvas.setFont(rwfont::bold(36));
    g_canvas.setTextColor(t.barText);
    g_canvas.setTextDatum(textdatum_t::middle_center);
    g_canvas.drawString(title.c_str(), g_screen == Screen::Books ? (184 + W - 14 - 190) / 2 : (W + 200) / 2, BAR_H / 2);
    g_canvas.setTextDatum(textdatum_t::top_left);
    for (auto& b : g_buttons) drawButtonFit(b, t);
  }
  if (g_screen == Screen::Map) vsync::wait();
  if (moving) present(BAR_H, H - g_mapPanel);
  else present(0, H);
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
SeekGeom keyboardGeom(int rows) {
  SeekGeom g;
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
SeekGeom seekGeom() { return keyboardGeom(seekKeyRows()); }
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

// An on-screen keyboard. actionCh: the key drawn in the accent colour (Seek's
// Seek key); onCh: a key shown as switched on (Shift). -1: none.
void drawKeyboard(const SeekGeom& g, const std::vector<Key>& keys, const Theme& t, int actionCh, int onCh) {
  g_canvas.fillRect(g.kbX, g.kbTop, g.kbW, H - g.kbTop, t.bar);
  g_canvas.drawFastHLine(g.kbX, g.kbTop, g.kbW, t.line);
  if (g.kbX > 0) g_canvas.drawFastVLine(g.kbX, g.kbTop, H - g.kbTop, t.line);
  for (auto& k : keys) {
    bool action = k.ch == actionCh || k.ch == onCh;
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
  std::vector<Key> keys;
  seekKeys(keys);
  drawKeyboard(g, keys, t, '\n', -1);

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

// ---------------------------------------------------------------- References

// "John 3:16"
String verseRef(int book, int chapter, int verse) {
  return g_pack.book(book).name + " " + String(chapter) + ":" + String(verse);
}

// How to say it aloud: "John, chapter 3, verse 16".
String sayRef(int book, int chapter, int verse) {
  const Book& b = g_pack.book(book);
  if (b.chapters == 1) return b.name + ", verse " + String(verse);
  return b.name + ", chapter " + String(chapter) + ", verse " + String(verse);
}

// "John is book 43 of 66, in the New Testament: the four Gospels."
String bookPlace(int book) {
  return g_pack.book(book).name + " is book " + String(book + 1) + " of 66, in the " +
         (book < 39 ? "Old" : "New") + " Testament: " + study::bookGroup(book) + ".";
}

std::vector<verseref::BookNames> bookNames() {
  std::vector<verseref::BookNames> names;
  for (int i = 0; i < g_pack.bookCount(); i++) {
    const Book& b = g_pack.book(i);
    names.push_back({b.name.c_str(), b.shortName.c_str(), b.osis.c_str(), b.chapters});
  }
  return names;
}

// A reference such as "John 3:16" or "Proverbs 3:5-6", checked against the Bible.
bool readRef(const String& text, verseref::Ref& r) {
  if (!verseref::parse(text.c_str(), bookNames(), r)) return false;
  if (r.chapter < 1 || r.chapter > g_pack.book(r.book).chapters) return false;
  int n = g_pack.versesInChapter(g_pack.chapterIndex(r.book, r.chapter));
  if (r.verse < 1) r.verse = 1;
  if (r.verse > n) return false;
  if (r.lastVerse < r.verse || r.lastVerse > n) r.lastVerse = r.verse;
  return true;
}

std::string verseText(int book, int chapter, int verse) {
  std::string t;
  g_pack.readLine("kjv", g_pack.chapterFirstVerse(g_pack.chapterIndex(book, chapter)) + verse - 1, t);
  return t;
}

bool refBefore(int b1, int c1, int v1, int b2, int c2, int v2) {
  if (b1 != b2) return b1 < b2;
  if (c1 != c2) return c1 < c2;
  return v1 < v2;
}

// Open the reader at a verse.
void openVerse(int book, int chapter, int verse) {
  openChapter(book, chapter, 0);
  if (g_screen != Screen::Reader) return;
  if (verse > 1) g_scroll.pos = g_reader.verseY(verse - 1);
  g_scroll.setMax(g_reader.contentHeight() - (H - 2 * BAR_H));
  g_dirty = true;
}

// A button whose label is made smaller if it does not fit.
void drawButtonFit(const Button& b, const Theme& t) {
  g_canvas.setFont(rwfont::bold(30));
  const lgfx::IFont* f = g_canvas.textWidth(b.label.c_str()) > b.w - 16 ? rwfont::bold(24) : rwfont::bold(30);
  drawButton(g_canvas, b, t, f);
}

// A button drawn in the accent colour (the main choice on a page).
void drawButtonStrong(const Button& b, const Theme& t) {
  Theme s = t;
  s.button = t.verseNum;
  s.buttonText = t.bg;
  s.line = t.verseNum;
  drawButtonFit(b, s);
}

// The header bar with a title, its buttons and the battery.
void drawHeader(const Theme& t, const String& title) {
  drawBar(0, t);
  g_canvas.setFont(rwfont::bold(36));
  if (g_canvas.textWidth(title.c_str()) > W - 2 * 200) g_canvas.setFont(rwfont::bold(28));
  g_canvas.setTextColor(t.barText);
  g_canvas.setTextDatum(textdatum_t::middle_center);
  g_canvas.drawString(title.c_str(), (W + 184) / 2, BAR_H / 2);
  g_canvas.setTextDatum(textdatum_t::top_left);
  drawBattery(t, W - 20, BAR_H / 2, t.bar);
}

// Text column for pages: at most 900 pixels wide, centred.
int colX() { return std::max(28, (W - 900) / 2); }
int colW() { return W - 2 * colX(); }

// ---------------------------------------------------------------- Notes and highlights (data)

// Kept on the SD card as rootword/notes.txt: each note starts with a line
// "== John 3:16" and runs to the next such line. The file can be read and
// edited on a computer. Notes whose reference cannot be read are kept as they are.
struct Note {
  int book, chapter, verse;  // book -1: the reference could not be read (rawRef)
  std::string text;
  std::string rawRef;
};
std::vector<Note> g_notes;
bool g_notesLoaded = false;

// rootword/highlights.txt: "John 3:16 yellow", one verse per line.
struct Highlight {
  int book, chapter, verse;
  uint8_t color;  // index into HL_COLORS
};
std::vector<Highlight> g_hls;
bool g_hlsLoaded = false;

// "John 3:16" (as written by markRef) into book, chapter and verse.
bool parseRefLine(String line, int& book, int& chapter, int& verse) {
  line.trim();
  int sp = line.lastIndexOf(' '), colon = line.lastIndexOf(':');
  if (sp <= 0 || colon < sp) return false;
  String name = line.substring(0, sp);
  int c = line.substring(sp + 1, colon).toInt(), v = line.substring(colon + 1).toInt();
  for (int b = 0; b < g_pack.bookCount(); b++) {
    const Book& bk = g_pack.book(b);
    if (bk.name.equalsIgnoreCase(name) || bk.shortName.equalsIgnoreCase(name) || bk.osis.equalsIgnoreCase(name)) {
      if (c < 1 || c > bk.chapters || v < 1) return false;
      book = b;
      chapter = c;
      verse = v;
      return true;
    }
  }
  return false;
}

std::string trimNote(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == '\n' || s[a] == '\r')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\n' || s[b - 1] == '\r' || s[b - 1] == '\t')) b--;
  return s.substr(a, b - a);
}

void sortNotes() {
  std::stable_sort(g_notes.begin(), g_notes.end(), [](const Note& a, const Note& b) {
    if (a.book < 0 || b.book < 0) return a.book >= 0 && b.book < 0;  // unreadable ones last
    return refBefore(a.book, a.chapter, a.verse, b.book, b.chapter, b.verse);
  });
}

void loadNotes() {
  if (g_notesLoaded) return;
  g_notesLoaded = true;
  g_notes.clear();
  File f = g_pack.storage()->open(g_pack.root() + "/notes.txt", FILE_READ);
  if (!f) return;
  bool inNote = false;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    if (line.endsWith("\r")) line.remove(line.length() - 1);
    if (line.startsWith("== ")) {
      Note n{-1, 0, 0, "", ""};
      if (!parseRefLine(line.substring(3), n.book, n.chapter, n.verse)) {
        n.book = -1;
        n.rawRef = line.substring(3).c_str();
      }
      g_notes.push_back(n);
      inNote = true;
      continue;
    }
    if (!inNote) continue;  // the explanation at the top of the file
    std::string& t = g_notes.back().text;
    if (!t.empty()) t += '\n';
    t += line.c_str();
  }
  f.close();
  for (auto& n : g_notes) n.text = trimNote(n.text);
  sortNotes();
}

bool saveNotes() {
  File f = g_pack.storage()->open(g_pack.root() + "/notes.txt", FILE_WRITE);
  if (!f) return false;
  f.print("# Root Word notes. Each note starts with a line \"== Book chapter:verse\"\n"
          "# (== John 3:16) and runs to the next such line. You can read and edit\n"
          "# this file on a computer.\n");
  for (auto& n : g_notes) {
    f.print("\n== ");
    f.print(n.book >= 0 ? verseRef(n.book, n.chapter, n.verse) : String(n.rawRef.c_str()));
    f.print("\n");
    f.print(n.text.c_str());
    f.print("\n");
  }
  f.close();
  return true;
}

int findNote(int book, int chapter, int verse) {
  loadNotes();
  for (size_t i = 0; i < g_notes.size(); i++)
    if (g_notes[i].book == book && g_notes[i].chapter == chapter && g_notes[i].verse == verse) return (int)i;
  return -1;
}

void loadHighlights() {
  if (g_hlsLoaded) return;
  g_hlsLoaded = true;
  g_hls.clear();
  File f = g_pack.storage()->open(g_pack.root() + "/highlights.txt", FILE_READ);
  if (!f) return;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.isEmpty() || line.startsWith("#")) continue;
    int sp = line.lastIndexOf(' ');
    if (sp <= 0) continue;
    String name = line.substring(sp + 1);
    int color = 0;
    for (int i = 1; i < HL_COUNT; i++)
      if (name.equalsIgnoreCase(HL_COLORS[i].name)) color = i;
    Highlight h{0, 0, 0, (uint8_t)color};
    if (color && parseRefLine(line.substring(0, sp), h.book, h.chapter, h.verse)) g_hls.push_back(h);
  }
  f.close();
}

bool saveHighlights() {
  std::sort(g_hls.begin(), g_hls.end(), [](const Highlight& a, const Highlight& b) {
    return refBefore(a.book, a.chapter, a.verse, b.book, b.chapter, b.verse);
  });
  File f = g_pack.storage()->open(g_pack.root() + "/highlights.txt", FILE_WRITE);
  if (!f) return false;
  f.print("# Root Word highlights: one verse per line, then its colour (yellow, green, blue or pink).\n");
  for (auto& h : g_hls) f.print(verseRef(h.book, h.chapter, h.verse) + " " + HL_COLORS[h.color].name + "\n");
  f.close();
  return true;
}

int highlightOf(int book, int chapter, int verse) {
  loadHighlights();
  for (auto& h : g_hls)
    if (h.book == book && h.chapter == chapter && h.verse == verse) return h.color;
  return 0;
}

// ---------------------------------------------------------------- Verse menu

// Press and hold a verse: its reference in large type (to read out to someone),
// how to say it, and what can be done with it: bookmark, note, highlight.
enum VerseMenuId { VM_BOOKMARK = 100, VM_NOTE, VM_DELNOTE, VM_CLOSE, VM_BRANCHES, VM_PLACE0 = 110, VM_HL0 = 120 };
int g_vmVerse = 0;         // index in the chapter open in the reader
bool g_vmConfirm = false;  // "Delete note" was tapped once
std::vector<waymarks::Mention> g_vmPlaces;  // places to offer on the map
std::vector<Button> g_vmButtons;
std::vector<std::string> g_vmLines;
int g_vmTextY = 0;

bool verseMenuOn() {
  return features::on(features::BOOKMARKS) || features::on(features::NOTES) || features::on(features::HIGHLIGHTS) ||
         features::on(features::BRANCHES) || features::on(features::WAYMARKS);
}

int vmNumber() { return g_reader.verse(g_vmVerse).number; }

bool isBookmarked(int book, int chapter, int verse) {
  loadBookmarks();
  for (auto& b : g_marks)
    if (b.book == book && b.chapter == chapter && b.verse == verse) return true;
  return false;
}

void layoutVerseMenu() {
  g_vmButtons.clear();
  bool land = W > H;
  int x = colX(), w = colW(), vn = vmNumber();
  int y = BAR_H + 24 + 56 + 48;  // the reference and how to say it
  g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
  g_vmLines = seekLines(g_reader.verse(g_vmVerse).text, w, land ? 1 : 4);
  g_vmTextY = y;
  y += (int)g_vmLines.size() * 38 + 24;
  int bh = land ? 80 : 104, gap = land ? 12 : 18;
  if (features::on(features::BOOKMARKS)) {
    bool marked = isBookmarked(g_book, g_chapter, vn);
    g_vmButtons.push_back({(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)bh, VM_BOOKMARK,
                           marked ? "Remove bookmark" : "Bookmark"});
    y += bh + gap;
  }
  int sh = bh - (land ? 0 : 12);
  if (features::on(features::NOTES)) {
    if (findNote(g_book, g_chapter, vn) >= 0) {
      int dw = w / 3;
      g_vmButtons.push_back({(int16_t)x, (int16_t)y, (int16_t)(w - dw - 14), (int16_t)sh, VM_NOTE, "Read or edit note"});
      g_vmButtons.push_back({(int16_t)(x + w - dw), (int16_t)y, (int16_t)dw, (int16_t)sh, VM_DELNOTE,
                             g_vmConfirm ? "Tap again" : "Delete note"});
    } else {
      g_vmButtons.push_back({(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)sh, VM_NOTE, "Write a note"});
    }
    y += sh + gap;
  }
  // Waymarks: the place under the finger, or the first few the verse names. In
  // landscape they share a row with Branches.
  int places = (int)std::min<size_t>(g_vmPlaces.size(), 3);
  bool branches = features::on(features::BRANCHES), share = land && branches && places;
  int half = (w - 14) / 2, px = share ? x + w - half : x, pw = share ? half : w;
  if (branches) {
    g_vmButtons.push_back({(int16_t)x, (int16_t)y, (int16_t)(share ? half : w), (int16_t)sh, VM_BRANCHES,
                           share ? "Branches" : "Branches: the same story or meaning"});
    if (!share) y += sh + gap;
  }
  for (int i = 0; i < places; i++) {
    int g = 12, bw = (pw - (places - 1) * g) / places;
    String name = g_vmPlaces[i].name.c_str();
    g_vmButtons.push_back({(int16_t)(px + i * (bw + g)), (int16_t)y, (int16_t)bw, (int16_t)sh, VM_PLACE0 + i,
                           places == 1 ? name + " on the map" : "Map: " + name});
  }
  if (places) y += sh + gap;
  if (features::on(features::HIGHLIGHTS)) {
    int n = HL_COUNT, g = 12, sw = (w - (n - 1) * g) / n;
    for (int i = 0; i < n; i++)
      g_vmButtons.push_back({(int16_t)(x + i * (sw + g)), (int16_t)y, (int16_t)sw, (int16_t)sh, VM_HL0 + i,
                             HL_COLORS[i].name});
    y += sh + gap;
  }
  if (y + sh <= H - 20)
    g_vmButtons.push_back({(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)sh, VM_CLOSE, "Close"});
}

// word: the word under the finger, so that a place name there is the one offered.
void openVerseMenu(int verse, int word) {
  leaveReader();
  g_vmPlaces.clear();
  if (features::on(features::WAYMARKS)) {
    for (auto& m : waymarks::inVerse(g_pack, g_reader.verse(verse).verse)) {
      if (word >= m.first && word <= m.last) {
        g_vmPlaces.assign(1, m);
        break;
      }
      bool had = false;
      for (auto& o : g_vmPlaces) had |= o.place == m.place;
      if (!had) g_vmPlaces.push_back(m);
    }
  }
  g_vmVerse = verse;
  g_vmConfirm = false;
  g_screen = Screen::Verse;
  layoutVerseMenu();
  g_scroll.stop();
  g_dirty = true;
}

void drawVerseMenu(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  int vn = vmNumber();
  drawCentered(verseRef(g_book, g_chapter, vn), BAR_H + 24 + 28, rwfont::bold(40), t.verseNum);
  drawCentered("Say it: " + sayRef(g_book, g_chapter, vn), BAR_H + 24 + 56 + 22, rwfont::body(0, rwfont::REGULAR),
               t.heading);
  g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
  g_canvas.setTextColor(t.text);
  int y = g_vmTextY;
  for (auto& l : g_vmLines) {
    g_canvas.drawString(l.c_str(), colX(), y);
    y += 38;
  }
  int hl = features::on(features::HIGHLIGHTS) ? highlightOf(g_book, g_chapter, vn) : 0;
  for (auto& b : g_vmButtons) {
    if (b.id == VM_BOOKMARK) {
      drawButtonStrong(b, t);
    } else if (b.id >= VM_HL0) {
      int i = b.id - VM_HL0;
      Theme s = t;
      if (i > 0) s.button = hlColor(i, g_night);
      s.buttonText = i > 0 && g_night ? HL_NIGHT_TEXT : t.text;
      drawButton(g_canvas, b, s, rwfont::bold(i == hl ? 26 : 22));
      if (i == hl)  // the colour the verse has now
        for (int k = 0; k < 3; k++) g_canvas.drawRoundRect(b.x - k, b.y - k, b.w + 2 * k, b.h + 2 * k, 14 + k, t.verseNum);
    } else if (b.id == VM_DELNOTE && g_vmConfirm) {
      Theme s = t;
      s.button = t.red;
      s.buttonText = t.bg;
      drawButtonFit(b, s);
    } else {
      drawButtonFit(b, t);
    }
  }
  drawHeader(t, "Verse");
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
}

void openNote(int book, int chapter, int verse, const std::string& tmpl, Screen back);
void openNotesList();
void openBranches(uint32_t verse, bool remember);
void openMap(int place, Screen back);

void verseMenuTap(int x, int y) {
  int vn = vmNumber();
  for (auto& b : g_vmButtons) {
    if (!b.contains(x, y)) continue;
    if (b.id == VM_BOOKMARK) {
      backToReader();
      toggleBookmark(g_vmVerse);
    } else if (b.id == VM_NOTE) {
      openNote(g_book, g_chapter, vn, "", Screen::Reader);
    } else if (b.id == VM_BRANCHES) {
      openBranches(g_reader.verse(g_vmVerse).verse, false);
    } else if (b.id >= VM_PLACE0 && b.id < VM_HL0) {
      openMap(g_vmPlaces[b.id - VM_PLACE0].place, Screen::Reader);
      return;
    } else if (b.id == VM_DELNOTE) {
      if (!g_vmConfirm) {
        g_vmConfirm = true;
        layoutVerseMenu();
        g_dirty = true;
        return;
      }
      int i = findNote(g_book, g_chapter, vn);
      if (i >= 0) g_notes.erase(g_notes.begin() + i);
      bool ok = saveNotes();
      backToReader();
      showToast(ok ? "Note deleted: " + verseRef(g_book, g_chapter, vn) : String("Could not save notes.txt"));
    } else if (b.id >= VM_HL0) {
      int color = b.id - VM_HL0;
      loadHighlights();
      int had = 0;
      for (size_t i = 0; i < g_hls.size(); i++)
        if (g_hls[i].book == g_book && g_hls[i].chapter == g_chapter && g_hls[i].verse == vn) {
          had = g_hls[i].color;
          g_hls.erase(g_hls.begin() + i);
          break;
        }
      if (color) g_hls.push_back({g_book, g_chapter, vn, (uint8_t)color});
      bool ok = saveHighlights();
      backToReader();
      String ref = verseRef(g_book, g_chapter, vn);
      if (!ok) showToast("Could not save highlights.txt");
      else if (color) showToast(String("Highlighted ") + HL_COLORS[color].name + ": " + ref);
      else if (had) showToast("Highlight removed: " + ref);
    } else {
      backToReader();
    }
    return;
  }
}

// ---------------------------------------------------------------- Branches

// From a verse, the passages that tell the same story or say the same thing
// (rootword/related.txt), then links from its single words: those of the
// Treasury of Scripture Knowledge in rootword/branches.txt, grouped by the
// words of the verse they connect to. Tap a verse to read it, or Branch to
// follow on from it; Back retraces the steps.
struct BrRow {
  uint8_t kind;   // BR_*
  std::string a;  // the heading, the reference, or the text
  std::vector<std::string> lines;
  uint32_t first = 0, last = 0;  // a passage (global verses)
  int group = 0;
  int y = 0, h = 0;
};
enum { BR_TEXT, BR_HEAD, BR_MARGIN, BR_VERSE, BR_MORE };
constexpr int BR_WHOLE = 8;      // passages for the verse as a whole
constexpr int BR_SHOWN = 3;      // passages shown for a word before "Show all"
constexpr int BR_FOLLOW_W = 150; // the Branch area at the right of each passage
uint32_t g_brVerse = 0;
std::vector<uint32_t> g_brHist;  // the verses before this one, to go back to
std::vector<BrRow> g_brRows;
std::vector<bool> g_brAll;       // groups shown in full
int g_brHeight = 0;

// Global verse -> book, chapter, verse.
void locateVerse(uint32_t v, int& book, int& chapter, int& verse) {
  book = 0;
  for (int b = 0; b < g_pack.bookCount(); b++)
    if (g_pack.chapterFirstVerse(g_pack.book(b).firstChapter) <= v) book = b;
  const Book& bk = g_pack.book(book);
  chapter = 1;
  for (int c = 1; c <= bk.chapters; c++)
    if (g_pack.chapterFirstVerse(bk.firstChapter + c - 1) <= v) chapter = c;
  verse = (int)(v - g_pack.chapterFirstVerse(bk.firstChapter + chapter - 1)) + 1;
}

void layoutBranches() {
  g_brRows.clear();
  int b, c, v;
  locateVerse(g_brVerse, b, c, v);
  std::string line, text;
  g_pack.readLine("kjv", g_brVerse, text);
  bool have = g_pack.readLine("branches", g_brVerse, line);
  // The passages that go with the verse as a whole come first: a group with no words.
  std::string whole;
  if (g_pack.readLine("related", g_brVerse, whole) && !whole.empty()) {
    line = "||" + whole + (have && !line.empty() ? "\t" + line : "");
    have = true;
  }
  int tw = W - 64 - BR_FOLLOW_W;
  auto add = [&](BrRow r, const lgfx::IFont* font, int width, int maxLines, int lineH, int pad) {
    g_canvas.setFont(font);
    r.lines = seekLines(r.a, width, maxLines);
    r.h = (int)r.lines.size() * lineH + pad;
    g_brRows.push_back(r);
  };
  BrRow top;
  top.kind = BR_TEXT;
  top.a = text;
  add(top, rwfont::body(0, rwfont::REGULAR), W - 64, 8, 38, 14);
  BrRow hint;
  hint.kind = BR_MARGIN;
  hint.a = !have ? "Branches needs branches and related (.txt and .idx) in the rootword folder on the SD card."
           : line.empty() ? "No related verses were found for this one."
                          : "Tap a passage to read it, or Branch to follow on from it.";
  add(hint, rwfont::body(0, rwfont::REGULAR), W - 64, 3, 36, 10);
  int gi = 0;
  size_t at = 0;
  while (have && at < line.size()) {
    size_t end = line.find('\t', at);
    if (end == std::string::npos) end = line.size();
    std::string g = line.substr(at, end - at);
    at = end + 1;
    size_t p1 = g.find('|'), p2 = p1 == std::string::npos ? p1 : g.find('|', p1 + 1);
    if (p2 == std::string::npos) continue;
    if ((int)g_brAll.size() <= gi) g_brAll.push_back(false);
    std::vector<std::pair<uint32_t, uint32_t>> refs;
    std::string list = g.substr(p2 + 1);
    size_t q = 0;
    while (q < list.size()) {
      size_t e = list.find(',', q);
      if (e == std::string::npos) e = list.size();
      std::string part = list.substr(q, e - q);
      q = e + 1;
      size_t dash = part.find('-');
      uint32_t a = strtoul(part.c_str(), nullptr, 10);
      uint32_t z = dash == std::string::npos ? a : strtoul(part.c_str() + dash + 1, nullptr, 10);
      if (z < a) z = a;
      refs.push_back({a, z});
    }
    BrRow h;
    h.kind = BR_HEAD;
    h.a = p1 == 0 ? std::string("The same story or meaning")
                  : "\xE2\x80\x9C" + g.substr(0, p1) + "\xE2\x80\x9D  (" + std::to_string(refs.size()) + ")";
    add(h, rwfont::bold(30), W - 64, 2, 40, 16);
    if (p2 > p1 + 1) {
      BrRow m;
      m.kind = BR_MARGIN;
      m.a = "In the margin: " + g.substr(p1 + 1, p2 - p1 - 1);
      add(m, rwfont::body(0, rwfont::REGULAR), W - 64, 2, 36, 8);
    }
    size_t shown = g_brAll[gi] ? refs.size() : std::min<size_t>(refs.size(), p1 == 0 ? BR_WHOLE : BR_SHOWN);
    for (size_t k = 0; k < shown; k++) {
      BrRow r;
      r.kind = BR_VERSE;
      r.first = refs[k].first;
      r.last = refs[k].second;
      int rb, rc, rv;
      locateVerse(r.first, rb, rc, rv);
      int lb, lc, lv;
      locateVerse(r.last, lb, lc, lv);
      if (lb != rb || lc != rc) r.last = r.first;  // a passage stays in its chapter
      r.a = std::string(verseRef(rb, rc, rv).c_str());
      if (r.last > r.first) r.a += "-" + std::to_string(rv + (int)(r.last - r.first));
      std::string t, one;
      for (uint32_t x = r.first; x <= r.last && x < r.first + 3; x++) {
        g_pack.readLine("kjv", x, one);
        t += (t.empty() ? "" : " ") + one;
      }
      g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
      r.lines = seekLines(t, tw, 2);
      r.h = 46 + (int)r.lines.size() * 38 + 22;
      r.group = gi;
      g_brRows.push_back(r);
    }
    if (shown < refs.size()) {
      BrRow m;
      m.kind = BR_MORE;
      m.a = "Show all " + std::to_string(refs.size());
      m.group = gi;
      m.h = 64;
      g_brRows.push_back(m);
    }
    gi++;
  }
  int y = 12;
  for (auto& r : g_brRows) {
    r.y = y;
    y += r.h;
  }
  g_brHeight = y + 20;
  g_scroll.setMax(g_brHeight - (H - BAR_H));
}

void openBranches(uint32_t verse, bool remember) {
  leaveReader();
  if (remember) g_brHist.push_back(g_brVerse);
  else if (g_screen != Screen::Branches) g_brHist.clear();
  g_brVerse = verse;
  g_brAll.clear();
  g_screen = Screen::Branches;
  g_scroll.stop();
  g_scroll.pos = 0;
  layoutBranches();
  g_dirty = true;
}

// Back: the verse before, or the reader.
void branchesBack() {
  if (g_brHist.empty()) {
    backToReader();
    return;
  }
  uint32_t v = g_brHist.back();
  g_brHist.pop_back();
  openBranches(v, false);
}

void branchesTap(int x, int y) {
  int docY = y - BAR_H + (int)g_scroll.pos;
  for (auto& r : g_brRows) {
    if (docY < r.y || docY >= r.y + r.h) continue;
    if (r.kind == BR_MORE) {
      g_brAll[r.group] = true;
      float keep = g_scroll.pos;
      layoutBranches();
      g_scroll.pos = std::min<float>(keep, (float)g_scroll.max());
      g_dirty = true;
    } else if (r.kind == BR_VERSE) {
      if (x >= W - BR_FOLLOW_W) {
        openBranches(r.first, true);
        return;
      }
      int b, c, v;
      locateVerse(r.first, b, c, v);
      g_brHist.clear();
      openVerse(b, c, v);
    }
    return;
  }
}

void drawBranches(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  int top = BAR_H, scroll = (int)g_scroll.pos;
  for (auto& r : g_brRows) {
    int y = top + r.y - scroll;
    if (y > H || y + r.h < top) continue;
    if (r.kind == BR_TEXT || r.kind == BR_MARGIN || r.kind == BR_HEAD) {
      bool head = r.kind == BR_HEAD;
      g_canvas.setFont(head ? rwfont::bold(30) : rwfont::body(0, rwfont::REGULAR));
      g_canvas.setTextColor(r.kind == BR_MARGIN ? t.heading : t.text);
      int ly = y + (head ? 12 : 0);
      for (auto& l : r.lines) {
        g_canvas.drawString(l.c_str(), 32, ly);
        ly += r.kind == BR_TEXT ? 38 : head ? 40 : 36;
      }
      if (head) g_canvas.drawFastHLine(32, y + r.h - 2, W - 64, t.line);
    } else if (r.kind == BR_VERSE) {
      g_canvas.setFont(rwfont::bold(30));
      g_canvas.setTextColor(t.verseNum);
      g_canvas.drawString(r.a.c_str(), 32, y + 8);
      g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
      g_canvas.setTextColor(t.text);
      int ly = y + 50;
      for (auto& l : r.lines) {
        g_canvas.drawString(l.c_str(), 32, ly);
        ly += 38;
      }
      g_canvas.setFont(rwfont::bold(26));
      g_canvas.setTextColor(t.heading);
      g_canvas.setTextDatum(textdatum_t::middle_center);
      g_canvas.drawString("Branch \xE2\x80\xBA", W - BR_FOLLOW_W / 2 - 16, y + r.h / 2 - 6);
      g_canvas.setTextDatum(textdatum_t::top_left);
      g_canvas.drawFastHLine(32, y + r.h - 10, W - 64, t.line);
    } else if (r.kind == BR_MORE) {
      g_canvas.setFont(rwfont::bold(28));
      g_canvas.setTextColor(t.verseNum);
      g_canvas.drawString(r.a.c_str(), 32, y + 14);
    }
  }
  int b, c, v;
  locateVerse(g_brVerse, b, c, v);
  drawHeader(t, "Branches: " + verseRef(b, c, v));
  for (auto& bt : g_buttons) drawButton(g_canvas, bt, t, rwfont::bold(30));
}

// ---------------------------------------------------------------- Waymarks

// The map (see waymarks.h), with a panel at the bottom about the place chosen on
// it; from there, the list of the verses that name the place.
Screen g_mapBack = Screen::Reader;  // where Back goes
int g_mapPlace = -1;                // the place that was chosen when the old maps were opened
std::vector<std::string> g_mapAbout;
int g_mapPanel = 0;                 // height of the panel (0: nothing chosen)
int g_plateShown = -1;              // the old map on the screen (-1: the Bible lands)
std::vector<waymarks::Plate> g_plates;
int g_atlasScroll = 0;
constexpr int ATLAS_ROW_H = 118;
struct PlaceRow {
  std::string ref;
  std::vector<std::string> lines;
};
std::vector<std::pair<int, PlaceRow>> g_placeRows;  // rows read so far, newest last
constexpr int PLACE_ROW_H = 146;

void layoutMap() {
  g_mapPanel = 0;
  if (waymarks::chosen() >= 0) {
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_mapAbout = seekLines(waymarks::chosenPlace().about, W - 64, W > H ? 2 : 4);
    g_mapPanel = 18 + 82 + 10 + (int)g_mapAbout.size() * 36 + 20;
  }
  waymarks::setCovered(g_mapPanel);
}

void chooseOnMap(int place, bool goThere) {
  g_mapDrawn = false;
  waymarks::choose(place, false);  // for the words of the panel, and so its height
  layoutMap();
  if (place >= 0) waymarks::choose(place, goThere);
  g_dirty = true;
}

void openMap(int place, Screen back) {
  leaveReader();
  if (!waymarks::open(g_pack)) {
    g_doc.clear();
    g_doc.para(("The map could not be opened: " + waymarks::error() + ".").c_str(), rwfont::body(1, rwfont::REGULAR),
               Doc::BODY, 20);
    g_doc.para("Waymarks needs waymarks.map, places and placewords (.txt and .idx) in the rootword folder on the SD "
               "card.",
               rwfont::body(1, rwfont::REGULAR), Doc::MUTED, 20);
    showDoc(Screen::Word, "Waymarks");
    return;
  }
  g_mapBack = back;
  g_plateShown = -1;
  g_screen = Screen::Map;
  g_scroll.stop();
  waymarks::setArea(W, BAR_H, H - BAR_H);
  waymarks::setNight(g_night);
  waymarks::home();
  chooseOnMap(place, true);
}

void drawMap(const Theme& t) {
  waymarks::draw(g_canvas);
  if (mapOnly()) {  // the header and the panel are still there from the last frame
    for (auto& b : g_buttons)
      if (b.y >= BAR_H && b.y < H - g_mapPanel) drawButtonFit(b, t);
    return;
  }
  g_mapDrawn = true;
  drawHeader(t, g_plateShown >= 0 ? String(g_plates[g_plateShown].title.c_str()) : String("Waymarks"));
  if (g_mapPanel) {
    int y = H - g_mapPanel;
    g_canvas.fillRect(0, y, W, g_mapPanel, t.bg);
    g_canvas.drawFastHLine(0, y, W, t.line);
    std::string name = waymarks::chosenPlace().name;
    g_canvas.setFont(rwfont::bold(36));
    if (g_canvas.textWidth(name.c_str()) > W - 330) g_canvas.setFont(rwfont::bold(28));
    g_canvas.setTextColor(t.verseNum);
    g_canvas.setTextDatum(textdatum_t::middle_left);
    g_canvas.drawString(name.c_str(), 32, y + 18 + 41);
    g_canvas.setTextDatum(textdatum_t::top_left);
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_canvas.setTextColor(t.text);
    int ly = y + 18 + 82 + 10;
    for (auto& l : g_mapAbout) {
      g_canvas.drawString(l.c_str(), 32, ly);
      ly += 36;
    }
  }
  for (auto& b : g_buttons) drawButtonFit(b, t);
}

void mapTap(int x, int y) {
  if (y < BAR_H || y >= H - g_mapPanel || g_plateShown >= 0) return;
  chooseOnMap(waymarks::hit(x, y), false);
}

// The old maps: a list, and each on the map screen.
void openAtlas(int scroll) {
  g_plates = waymarks::plates(g_pack);
  g_plateShown = -1;
  if (g_plates.empty()) {
    g_doc.clear();
    g_doc.para("The old maps need atlas.map and atlas.txt in the rootword folder on the SD card.",
               rwfont::body(1, rwfont::REGULAR), Doc::MUTED, 20);
    showDoc(Screen::Word, "Old maps");
    return;
  }
  g_screen = Screen::Atlas;
  g_scroll.stop();
  g_scroll.pos = scroll;
  g_scroll.setMax((int)g_plates.size() * ATLAS_ROW_H + 100 - (H - BAR_H));
  g_dirty = true;
}

void drawAtlas(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  int y = BAR_H + 8 - (int)g_scroll.pos;
  for (auto& p : g_plates) {
    if (y > -ATLAS_ROW_H && y < H) {
      g_canvas.setFont(rwfont::bold(30));
      g_canvas.setTextColor(t.verseNum);
      g_canvas.drawString(p.title.c_str(), 32, y + 14);
      g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
      g_canvas.setTextColor(t.heading);
      g_canvas.drawString(p.years.c_str(), 32, y + 60);
      g_canvas.drawFastHLine(32, y + ATLAS_ROW_H - 6, W - 64, t.line);
    }
    y += ATLAS_ROW_H;
  }
  g_canvas.setFont(rwfont::body(0, rwfont::ITALIC));
  g_canvas.setTextColor(t.heading);
  g_canvas.drawString("From George Adam Smith\xE2\x80\x99s atlas of 1915.", 32, y + 14);
  drawHeader(t, "Old maps");
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
}

void atlasTap(int y) {
  int i = (y - BAR_H - 8 + (int)g_scroll.pos) / ATLAS_ROW_H;
  if (y < BAR_H + 8 || i < 0 || i >= (int)g_plates.size()) return;
  g_atlasScroll = (int)g_scroll.pos;
  waymarks::setArea(W, BAR_H, H - BAR_H);
  waymarks::setNight(g_night);
  g_mapPanel = 0;
  if (!waymarks::openPlate(g_pack, i, g_plates[i])) {
    g_doc.clear();
    g_doc.para(("The map could not be opened: " + waymarks::error() + ".").c_str(), rwfont::body(1, rwfont::REGULAR),
               Doc::BODY, 20);
    showDoc(Screen::Word, "Old maps");
    return;
  }
  g_plateShown = i;
  g_mapDrawn = false;
  g_screen = Screen::Map;
  g_scroll.stop();
  g_dirty = true;
}

void openPlaceVerses() {
  g_placeRows.clear();
  g_screen = Screen::PlaceVerses;
  g_scroll.stop();
  g_scroll.pos = 0;
  g_scroll.setMax((int)waymarks::chosenPlace().verses.size() * PLACE_ROW_H + 30 - (H - BAR_H));
  g_dirty = true;
}

// A verse of the list. They are read as they come into view: Jerusalem has hundreds.
const PlaceRow& placeRow(int i) {
  for (auto& r : g_placeRows)
    if (r.first == i) return r.second;
  uint32_t verse = waymarks::chosenPlace().verses[i];
  int b, c, v;
  locateVerse(verse, b, c, v);
  PlaceRow r;
  r.ref = verseRef(b, c, v).c_str();
  std::string text;
  g_pack.readLine("kjv", verse, text);
  g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
  r.lines = seekLines(text, W - 64, 2);
  if (g_placeRows.size() >= 40) g_placeRows.erase(g_placeRows.begin());
  g_placeRows.push_back({i, r});
  return g_placeRows.back().second;
}

void drawPlaceVerses(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  int n = (int)waymarks::chosenPlace().verses.size(), scroll = (int)g_scroll.pos;
  for (int i = scroll / PLACE_ROW_H; i < n; i++) {
    int y = BAR_H + 8 + i * PLACE_ROW_H - scroll;
    if (y >= H) break;
    const PlaceRow& r = placeRow(i);
    g_canvas.setFont(rwfont::bold(30));
    g_canvas.setTextColor(t.verseNum);
    g_canvas.drawString(r.ref.c_str(), 32, y + 8);
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_canvas.setTextColor(t.text);
    int ly = y + 50;
    for (auto& l : r.lines) {
      g_canvas.drawString(l.c_str(), 32, ly);
      ly += 38;
    }
    g_canvas.drawFastHLine(32, y + PLACE_ROW_H - 8, W - 64, t.line);
  }
  drawHeader(t, waymarks::chosenPlace().name.c_str());
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
}

void placeVersesTap(int y) {
  int i = (y - BAR_H - 8 + (int)g_scroll.pos) / PLACE_ROW_H;
  if (y < BAR_H + 8 || i < 0 || i >= (int)waymarks::chosenPlace().verses.size()) return;
  int b, c, v;
  locateVerse(waymarks::chosenPlace().verses[i], b, c, v);
  openVerse(b, c, v);
}

// ---------------------------------------------------------------- Note editor

int g_nBook = 0, g_nChapter = 1, g_nVerse = 1;
std::string g_nText;     // the note being written
size_t g_nCursor = 0;    // byte position in g_nText
bool g_nShift = false;   // the next letter from the on-screen keyboard is a capital
int g_nFirst = 0;        // first line shown in the text box
Screen g_nBack = Screen::Reader;
std::string g_nVerseText;

constexpr int NOTE_KEY_ROWS = 5;
struct NLine {
  size_t start, len;
};

int noteTextTop() {
  return BAR_H + 16 + 2 * 34 + 14;  // under two lines of the verse
}
// The text box: x, y, w, h.
void noteBox(int& x, int& y, int& w, int& h) {
  SeekGeom g = keyboardGeom(NOTE_KEY_ROWS);
  x = g.resX + 20;
  w = g.resW - 40;
  y = noteTextTop();
  h = g.resBottom - 14 - y;
}
const lgfx::IFont* noteFont() { return rwfont::body(1, rwfont::REGULAR); }
constexpr int NOTE_LH = 42, NOTE_PAD = 16;

// Should the next letter be a capital (start of the note, a line or a sentence)?
bool noteAutoCap() {
  size_t p = g_nCursor;
  while (p > 0 && g_nText[p - 1] == ' ') p--;
  if (p == 0) return true;
  char c = g_nText[p - 1];
  if (c == '\n') return true;
  return (c == '.' || c == '?' || c == '!') && p < g_nCursor;
}

// Break the note into lines that fit the box.
std::vector<NLine> noteLines(int width) {
  std::vector<NLine> out;
  const std::string& s = g_nText;
  g_canvas.setFont(noteFont());
  auto wOf = [&](size_t a, size_t b) { return g_canvas.textWidth(s.substr(a, b - a).c_str()); };
  size_t ps = 0;
  while (true) {
    size_t pe = s.find('\n', ps);
    if (pe == std::string::npos) pe = s.size();
    if (ps == pe) out.push_back({ps, 0});
    size_t ls = ps;
    while (ls < pe) {
      size_t le = ls;
      while (le < pe) {
        size_t we = le;
        while (we < pe && s[we] == ' ') we++;
        while (we < pe && s[we] != ' ') we++;
        if (wOf(ls, we) > width) break;
        le = we;
      }
      if (le == ls) {  // one word longer than the line: cut it
        le = ls + 1;
        while (le < pe && ((s[le] & 0xC0) == 0x80 || wOf(ls, le + 1) <= width)) le++;
      }
      while (le < pe && s[le] == ' ') le++;
      out.push_back({ls, le - ls});
      ls = le;
    }
    if (pe >= s.size()) break;
    ps = pe + 1;
  }
  return out;
}

int noteCursorLine(const std::vector<NLine>& lines) {
  int li = 0;
  for (size_t i = 0; i < lines.size(); i++)
    if (lines[i].start <= g_nCursor) li = (int)i;
  return li;
}

// The byte position in a line nearest to x pixels from its start.
size_t notePosAt(const NLine& l, int x) {
  g_canvas.setFont(noteFont());
  size_t best = l.start;
  int bestD = 1 << 30;
  size_t end = l.start + l.len;
  // A wrapped line's trailing spaces belong to it, but the cursor goes before the next line.
  for (size_t p = l.start; p <= end; p++) {
    if (p < g_nText.size() && (g_nText[p] & 0xC0) == 0x80) continue;
    int d = std::abs(g_canvas.textWidth(g_nText.substr(l.start, p - l.start).c_str()) - x);
    if (d < bestD) {
      bestD = d;
      best = p;
    }
  }
  return best;
}

void openNote(int book, int chapter, int verse, const std::string& tmpl, Screen back) {
  leaveReader();
  g_nBook = book;
  g_nChapter = chapter;
  g_nVerse = verse;
  g_nBack = back;
  int i = findNote(book, chapter, verse);
  g_nText = i >= 0 ? g_notes[i].text : "";
  g_nCursor = g_nText.size();
  if (!tmpl.empty()) {
    if (!g_nText.empty()) g_nText += "\n\n";
    size_t base = g_nText.size();
    g_nText += tmpl;
    size_t nl = tmpl.find('\n');
    g_nCursor = base + (nl == std::string::npos ? tmpl.size() : nl);
  }
  g_nShift = noteAutoCap();
  g_nFirst = 0;
  g_nVerseText = verseText(book, chapter, verse);
  g_screen = Screen::Note;
  g_scroll.stop();
  g_dirty = true;
}

// Done: save the note (an empty note is deleted) and go back.
void noteDone() {
  std::string s = trimNote(g_nText);
  int i = findNote(g_nBook, g_nChapter, g_nVerse);
  String ref = verseRef(g_nBook, g_nChapter, g_nVerse);
  String toast;
  if (s.empty()) {
    if (i >= 0) {
      g_notes.erase(g_notes.begin() + i);
      toast = "Note deleted: " + ref;
    }
  } else if (i >= 0) {
    if (g_notes[i].text != s) {
      g_notes[i].text = s;
      toast = "Note saved: " + ref;
    }
  } else {
    g_notes.push_back({g_nBook, g_nChapter, g_nVerse, s, ""});
    sortNotes();
    toast = "Note saved: " + ref;
  }
  if (!toast.isEmpty() && !saveNotes()) toast = "Could not save notes.txt to the SD card";
  if (g_nBack == Screen::Notes) {
    openNotesList();
    return;
  }
  backToReader();
  if (!toast.isEmpty()) showToast(toast);
}

void noteMoveLine(int delta) {
  int x, y, w, h;
  noteBox(x, y, w, h);
  auto lines = noteLines(w - 2 * NOTE_PAD);
  int li = noteCursorLine(lines);
  int to = li + delta;
  if (to < 0 || to >= (int)lines.size()) return;
  g_canvas.setFont(noteFont());
  int cx = g_canvas.textWidth(g_nText.substr(lines[li].start, g_nCursor - lines[li].start).c_str());
  g_nCursor = notePosAt(lines[to], cx);
}

// A key from the on-screen keyboard (screen: true) or the Tab5 keyboard.
void noteChar(int ch, bool screen) {
  if (ch == 2) {  // Shift
    g_nShift = !g_nShift;
  } else if (ch == 8) {  // backspace: the whole character before the cursor
    if (g_nCursor > 0) {
      size_t p = g_nCursor - 1;
      while (p > 0 && (g_nText[p] & 0xC0) == 0x80) p--;
      g_nText.erase(p, g_nCursor - p);
      g_nCursor = p;
    }
    g_nShift = noteAutoCap();
  } else if (ch == tab5kb::DEL) {
    if (g_nCursor < g_nText.size()) {
      size_t p = g_nCursor + 1;
      while (p < g_nText.size() && (g_nText[p] & 0xC0) == 0x80) p++;
      g_nText.erase(g_nCursor, p - g_nCursor);
    }
  } else if (ch == tab5kb::LEFT) {
    if (g_nCursor > 0) {
      g_nCursor--;
      while (g_nCursor > 0 && (g_nText[g_nCursor] & 0xC0) == 0x80) g_nCursor--;
    }
  } else if (ch == tab5kb::RIGHT) {
    if (g_nCursor < g_nText.size()) {
      g_nCursor++;
      while (g_nCursor < g_nText.size() && (g_nText[g_nCursor] & 0xC0) == 0x80) g_nCursor++;
    }
  } else if (ch == tab5kb::UP || ch == tab5kb::DOWN) {
    noteMoveLine(ch == tab5kb::UP ? -1 : 1);
  } else if (ch == tab5kb::HOME || ch == tab5kb::END) {
    g_nCursor = ch == tab5kb::HOME ? 0 : g_nText.size();
  } else if ((ch == '\n' || ch == '\r' || (ch >= 32 && ch < 127)) && g_nText.size() < 4000) {
    char c = ch == '\r' ? '\n' : (char)ch;
    if (screen && g_nShift && c >= 'a' && c <= 'z') c = c - 'a' + 'A';
    g_nText.insert(g_nCursor, 1, c);
    g_nCursor++;
    g_nShift = noteAutoCap();
  }
  g_dirty = true;
}

void noteKeys(std::vector<Key>& keys) {
  keys.clear();
  SeekGeom g = keyboardGeom(NOTE_KEY_ROWS);
  int top = g.kbTop + KEY_GAP, kh = g.keyH, L = g.kbX, R = g.kbX + g.kbW;
  int kw = (g.kbW - 11 * KEY_GAP) / 10;
  // Top row: digits, or with Shift some punctuation.
  const char* first = g_nShift ? "!()-;\"/&*+" : "1234567890";
  int x = L + KEY_GAP;
  for (const char* d = first; *d; d++, x += kw + KEY_GAP) keys.push_back({x, top, kw, kh, *d, nullptr});
  top += kh + KEY_GAP;
  for (int r = 0; r < 2; r++) {
    const char* row = KEY_ROWS[r];
    int n = strlen(row);
    x = L + (g.kbW - (n * kw + (n - 1) * KEY_GAP)) / 2;
    for (int i = 0; i < n; i++, x += kw + KEY_GAP)
      keys.push_back({x, top, kw, kh, g_nShift ? toupper(row[i]) : row[i], nullptr});
    top += kh + KEY_GAP;
  }
  // Shift, z..m, backspace.
  int shiftW = kw + kw / 2;
  keys.push_back({L + KEY_GAP, top, shiftW, kh, 2, "Shift"});
  x = L + 2 * KEY_GAP + shiftW;
  for (const char* c = KEY_ROWS[2]; *c; c++, x += kw + KEY_GAP)
    keys.push_back({x, top, kw, kh, g_nShift ? toupper(*c) : *c, nullptr});
  keys.push_back({x, top, R - KEY_GAP - x, kh, 8, nullptr});
  top += kh + KEY_GAP;
  // , . ? ' : space Return
  x = L + KEY_GAP;
  for (const char* c = ",.?':"; *c; c++, x += kw + KEY_GAP) keys.push_back({x, top, kw, kh, *c, nullptr});
  int retW = kw * 2;
  keys.push_back({R - KEY_GAP - retW, top, retW, kh, '\n', "Return"});
  keys.push_back({x, top, R - KEY_GAP - retW - KEY_GAP - x, kh, ' ', "space"});
}

void noteTap(int x, int y) {
  std::vector<Key> keys;
  noteKeys(keys);
  for (auto& k : keys) {
    int g = KEY_GAP / 2 + 1;
    if (x >= k.x - g && x < k.x + k.w + g && y >= k.y - g && y < k.y + k.h + g) {
      noteChar(k.ch, true);
      return;
    }
  }
  // In the text box: put the cursor there.
  int bx, by, bw, bh;
  noteBox(bx, by, bw, bh);
  if (x < bx || x >= bx + bw || y < by || y >= by + bh) return;
  auto lines = noteLines(bw - 2 * NOTE_PAD);
  int li = g_nFirst + (y - by - NOTE_PAD) / NOTE_LH;
  li = constrain(li, 0, (int)lines.size() - 1);
  g_nCursor = notePosAt(lines[li], x - bx - NOTE_PAD);
  g_nShift = noteAutoCap();
  g_dirty = true;
}

void drawNote(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  SeekGeom g = keyboardGeom(NOTE_KEY_ROWS);
  // The verse, small, above the note.
  g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
  g_canvas.setTextColor(t.heading);
  int y = BAR_H + 16;
  std::string v = std::to_string(g_nVerse) + " " + g_nVerseText;
  for (auto& l : seekLines(v, g.resW - 48, 2)) {
    g_canvas.drawString(l.c_str(), g.resX + 24, y);
    y += 34;
  }
  int bx, by, bw, bh;
  noteBox(bx, by, bw, bh);
  g_canvas.fillRoundRect(bx, by, bw, bh, 16, t.button);
  g_canvas.drawRoundRect(bx, by, bw, bh, 16, t.line);
  auto lines = noteLines(bw - 2 * NOTE_PAD);
  int vis = std::max(1, (bh - 2 * NOTE_PAD) / NOTE_LH);
  int li = noteCursorLine(lines);
  if (li < g_nFirst) g_nFirst = li;
  if (li >= g_nFirst + vis) g_nFirst = li - vis + 1;
  if (g_nFirst > (int)lines.size() - vis) g_nFirst = std::max(0, (int)lines.size() - vis);
  g_canvas.setFont(noteFont());
  g_canvas.setClipRect(bx, by, bw, bh);
  if (g_nText.empty()) {
    g_canvas.setTextColor(t.heading);
    g_canvas.drawString("What do you see in this verse?", bx + NOTE_PAD + 6, by + NOTE_PAD);
  }
  g_canvas.setTextColor(t.text);
  for (int i = g_nFirst; i < (int)lines.size() && i < g_nFirst + vis; i++) {
    int ly = by + NOTE_PAD + (i - g_nFirst) * NOTE_LH;
    g_canvas.drawString(g_nText.substr(lines[i].start, lines[i].len).c_str(), bx + NOTE_PAD, ly);
    if (i == li) {
      int cx = bx + NOTE_PAD + g_canvas.textWidth(g_nText.substr(lines[i].start, g_nCursor - lines[i].start).c_str());
      g_canvas.fillRect(cx, ly + 2, 3, NOTE_LH - 6, t.verseNum);
    }
  }
  g_canvas.clearClipRect();
  std::vector<Key> keys;
  noteKeys(keys);
  drawKeyboard(g, keys, t, -1, g_nShift ? 2 : -1);
  drawHeader(t, verseRef(g_nBook, g_nChapter, g_nVerse));
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
}

// ---------------------------------------------------------------- Notes list

constexpr int NOTE_EDIT_W = 120;  // the Edit area at the right of each row
std::vector<std::string> g_notesShown;  // first lines of each note, for the list

void layoutNotesList() {
  g_notesShown.clear();
  for (auto& n : g_notes) {
    std::string s = n.text;
    for (auto& c : s)
      if (c == '\n') c = ' ';
    g_notesShown.push_back(s);
  }
  g_scroll.stop();
  g_scroll.pos = 0;
  g_scroll.setMax(8 + (int)g_notes.size() * MARK_ROW_H - (H - BAR_H));
}

void openNotesList() {
  leaveReader();
  loadNotes();
  layoutNotesList();
  g_screen = Screen::Notes;
  g_dirty = true;
}

void notesTap(int x, int y) {
  int docY = y - BAR_H + (int)g_scroll.pos - 8;
  if (docY < 0) return;
  size_t i = docY / MARK_ROW_H;
  if (i >= g_notes.size() || g_notes[i].book < 0) return;
  Note n = g_notes[i];
  if (x >= W - NOTE_EDIT_W) {
    openNote(n.book, n.chapter, n.verse, "", Screen::Notes);
    return;
  }
  openVerse(n.book, n.chapter, n.verse);
}

void drawNotesList(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  int top = BAR_H, scroll = (int)g_scroll.pos;
  if (g_notes.empty()) {
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_canvas.setTextColor(t.heading);
    int y = top + 40;
    for (auto& l : seekLines("No notes yet. In the reader, press and hold a verse and tap Write a note. A blue ribbon "
                             "marks a verse with a note; tap it to read the note. Notes are kept in "
                             "rootword/notes.txt on the SD card, which you can also read on a computer.",
                             W - 80, 10)) {
      g_canvas.drawString(l.c_str(), 40, y);
      y += 40;
    }
  }
  for (size_t i = 0; i < g_notes.size(); i++) {
    int y = top + 8 + (int)i * MARK_ROW_H - scroll;
    if (y > H || y + MARK_ROW_H < top) continue;
    const Note& n = g_notes[i];
    g_canvas.fillRect(18, y + 4, 8, 34, noteRibbon(g_night));  // the note ribbon
    g_canvas.setFont(rwfont::bold(30));
    g_canvas.setTextColor(t.verseNum);
    g_canvas.drawString(n.book >= 0 ? verseRef(n.book, n.chapter, n.verse).c_str() : n.rawRef.c_str(), 40, y);
    g_canvas.setFont(rwfont::body(0, rwfont::REGULAR));
    g_canvas.setTextColor(t.text);
    int ly = y + 46;
    for (auto& l : seekLines(g_notesShown[i], W - 72 - NOTE_EDIT_W, 2)) {
      g_canvas.drawString(l.c_str(), 40, ly);
      ly += 38;
    }
    if (n.book >= 0) {
      g_canvas.setFont(rwfont::bold(26));
      g_canvas.setTextColor(t.heading);
      g_canvas.setTextDatum(textdatum_t::middle_center);
      g_canvas.drawString("Edit", W - NOTE_EDIT_W / 2 - 10, y + MARK_ROW_H / 2 - 10);
      g_canvas.setTextDatum(textdatum_t::top_left);
    }
    g_canvas.drawFastHLine(32, y + MARK_ROW_H - 12, W - 64, t.line);
  }
  drawHeader(t, "Notes");
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
}

// ---------------------------------------------------------------- Study

// The Study page: the two practices, then the guides from rootword/study.
std::vector<study::Guide> g_guides;
struct StudyRow {
  int kind;  // 0: Chapter and Verse, 1: Books in order, 2: a guide
  int guide;
  int y, h;
};
std::vector<StudyRow> g_studyRows;
int g_studyH = 0, g_studyGuidesY = 0;
int g_guide = 0;  // the guide being read

void layoutStudy() {
  g_studyRows.clear();
  int x = colX(), w = colW(), textW = w - 40 - 40;
  const lgfx::IFont* small = rwfont::body(0, rwfont::REGULAR);
  int y = 20 + 50;  // "Practice" heading
  const char* about[2] = {"A verse is shown: find its book, chapter and verse. Learn to tell anyone where to read it.",
                          "Learn the order of the 66 books, so any book is quick to find."};
  for (int k = 0; k < 2; k++) {
    int h = 70 + 34 * (int)wrap(about[k], small, textW).size();
    g_studyRows.push_back({k, -1, y, h});
    y += h + 14;
  }
  y += 50;  // "Ways to study" heading
  g_studyGuidesY = y;
  for (size_t i = 0; i < g_guides.size(); i++) {
    int h = 70 + 34 * (int)wrap(g_guides[i].about, small, textW).size();
    g_studyRows.push_back({2, (int)i, y, h});
    y += h + 14;
  }
  if (g_guides.empty()) y += 4 * 40;
  g_studyH = y + 30;
  (void)x;
}

void openStudy() {
  leaveReader();
  g_guides = study::guides(*g_pack.storage(), g_pack.root());
  layoutStudy();
  g_scroll.stop();
  g_scroll.pos = 0;
  g_scroll.setMax(g_studyH - (H - BAR_H));
  g_screen = Screen::Study;
  g_dirty = true;
}

void drawStudy(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  int top = BAR_H, y0 = top - (int)g_scroll.pos, x = colX(), w = colW();
  g_canvas.setClipRect(0, top, W, H - top);
  const lgfx::IFont* small = rwfont::body(0, rwfont::REGULAR);
  g_canvas.setFont(rwfont::bold(26));
  g_canvas.setTextColor(t.heading);
  g_canvas.drawString("Practice", x + 10, y0 + 26);
  g_canvas.drawString("Ways to study", x + 10, y0 + g_studyGuidesY - 44);
  if (g_guides.empty()) {
    g_canvas.setFont(small);
    int ly = y0 + g_studyGuidesY + 10;
    for (auto& l : wrap("No guides on the SD card yet. Copy the study folder into the rootword folder on the card.",
                        small, w - 40)) {
      g_canvas.drawString(l.c_str(), x + 10, ly);
      ly += 40;
    }
  }
  for (auto& r : g_studyRows) {
    int ry = y0 + r.y;
    if (ry > H || ry + r.h < top) continue;
    g_canvas.fillRoundRect(x, ry, w, r.h, 16, t.button);
    g_canvas.drawRoundRect(x, ry, w, r.h, 16, t.line);
    String title = r.kind == 0 ? String("Chapter and Verse") : r.kind == 1 ? String("Books in Order")
                                                                            : g_guides[r.guide].title;
    String about = r.kind == 0 ? String("A verse is shown: find its book, chapter and verse. Learn to tell anyone "
                                        "where to read it.")
                   : r.kind == 1 ? String("Learn the order of the 66 books, so any book is quick to find.")
                                 : g_guides[r.guide].about;
    g_canvas.setFont(rwfont::bold(30));
    g_canvas.setTextColor(t.buttonText);
    g_canvas.drawString(title.c_str(), x + 20, ry + 18);
    g_canvas.setFont(small);
    g_canvas.setTextColor(t.heading);
    int ly = ry + 62;
    for (auto& l : wrap(about, small, w - 80)) {
      g_canvas.drawString(l.c_str(), x + 20, ly);
      ly += 34;
    }
    g_canvas.setFont(rwfont::bold(36));
    g_canvas.setTextColor(t.buttonText);
    g_canvas.setTextDatum(textdatum_t::middle_right);
    g_canvas.drawString("\xE2\x80\xBA", x + w - 24, ry + r.h / 2);  // ›
    g_canvas.setTextDatum(textdatum_t::top_left);
  }
  g_canvas.clearClipRect();
  drawHeader(t, "Study");
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
}

void openGuide(int i);
void openPractice(int mode);

void studyTap(int x, int y) {
  if (y < BAR_H) return;
  int docY = y - BAR_H + (int)g_scroll.pos;
  for (auto& r : g_studyRows) {
    if (docY < r.y || docY >= r.y + r.h || x < colX() || x >= colX() + colW()) continue;
    if (r.kind == 2) openGuide(r.guide);
    else openPractice(r.kind);
    return;
  }
}

// A guide: its text, with "Try it" buttons at the bottom.
verseref::Ref g_guideRef;
bool g_guideHasRef = false;

void openGuide(int i) {
  g_guide = i;
  const study::Guide& gd = g_guides[i];
  g_doc.clear();
  const lgfx::IFont* body = rwfont::body(1, rwfont::REGULAR);
  g_doc.para(gd.title.c_str(), rwfont::bold(40), Doc::ACCENT, 10);
  if (!gd.about.isEmpty()) g_doc.para(gd.about.c_str(), rwfont::body(0, rwfont::ITALIC), Doc::MUTED, 8);
  std::string para;
  auto flush = [&]() {
    if (!para.empty()) g_doc.para(para, body, Doc::BODY, 18);
    para.clear();
  };
  for (auto& raw : gd.body) {
    String line = raw;
    line.trim();
    if (line.isEmpty()) {
      flush();
    } else if (line.startsWith("## ")) {
      flush();
      g_doc.para(line.substring(3).c_str(), rwfont::bold(30), Doc::ACCENT, 30);
    } else if (line.startsWith("- ")) {
      flush();
      g_doc.para(std::string("\xE2\x80\xA2  ") + line.substring(2).c_str(), body, Doc::BODY, 10);
    } else {
      if (!para.empty()) para += ' ';
      para += line.c_str();
    }
  }
  flush();
  g_guideHasRef = !gd.read.isEmpty() && readRef(gd.read, g_guideRef);
  showDoc(Screen::Guide, "Study");
  if (g_guideHasRef || !gd.note.isEmpty()) g_scroll.setMax(g_doc.contentHeight() - (H - 2 * BAR_H));
}

bool guideBar() {
  return g_screen == Screen::Guide &&
         (g_guideHasRef || (features::on(features::NOTES) && !g_guides.empty() && !g_guides[g_guide].note.isEmpty()));
}

void guideRead() {
  if (!g_guideHasRef) return;
  openVerse(g_guideRef.book, g_guideRef.chapter, g_guideRef.verse);
}

// Start a note with the guide's headings, on the guide's passage (or the
// verse at the top of the reader if the guide has none).
void guideNote() {
  const study::Guide& gd = g_guides[g_guide];
  std::string tmpl;
  int start = 0;
  String n = gd.note;
  while (start <= (int)n.length()) {
    int bar = n.indexOf('|', start);
    if (bar < 0) bar = n.length();
    String h = n.substring(start, bar);
    h.trim();
    if (!h.isEmpty()) {
      if (!tmpl.empty()) tmpl += "\n\n";
      tmpl += h.c_str();
      tmpl += " ";
    }
    start = bar + 1;
  }
  if (g_guideHasRef) {
    openVerse(g_guideRef.book, g_guideRef.chapter, g_guideRef.verse);
    if (g_screen != Screen::Reader) return;
    openNote(g_guideRef.book, g_guideRef.chapter, g_guideRef.verse, tmpl, Screen::Reader);
  } else {
    backToReader();
    int v = g_reader.verseAt((int)g_scroll.pos);
    openNote(g_book, g_chapter, g_reader.verse(v).number, tmpl, Screen::Reader);
  }
}

// ---------------------------------------------------------------- Chapter and Verse practice

// Chapter and Verse: a verse is shown; pick its book, then its chapter, then
// its verse, from four choices each. Books in Order: which book comes next?
struct PracticeRef {
  int book, chapter, first, last;
};
std::vector<PracticeRef> g_pPool;
int g_pMode = 0;        // 0: Chapter and Verse, 1: Books in Order
int g_pStep = 0;        // Chapter and Verse: 0 book, 1 chapter, 2 verse, 3 found. Books: 0 asking, 1 found
PracticeRef g_pQ{0, 1, 1, 1};
int g_pLastPick = -1;
std::string g_pText;
int g_pChoice[4];
int g_pCount = 0;
uint8_t g_pWrong = 0;   // choices already tried
int g_pMisses = 0;      // wrong picks for this question
int g_pAsked = 0, g_pFirstTry = 0;
String g_pMsg;
bool g_pMsgGood = true;
std::vector<Button> g_pButtons;

const char* FAMOUS[] = {"Genesis 1:1",  "Joshua 1:9",     "Psalm 23:1",     "Psalm 119:105", "Proverbs 3:5-6",
                        "Isaiah 40:31", "Jeremiah 29:11", "Micah 6:8",      "Matthew 6:33",  "Matthew 28:19",
                        "John 1:1",     "John 3:16",      "John 14:6",      "Romans 3:23",   "Romans 8:28",
                        "1 Corinthians 13:4", "Galatians 5:22", "Ephesians 2:8-9", "Philippians 4:13",
                        "Hebrews 11:1", "James 1:5",      "1 John 1:9",     "Revelation 21:4"};

void buildPracticePool() {
  g_pPool.clear();
  auto add = [&](int b, int c, int f, int l) {
    for (auto& p : g_pPool)
      if (p.book == b && p.chapter == c && p.first == f) return;
    g_pPool.push_back({b, c, f, l});
  };
  // Your own verses first: bookmarks, notes and highlights.
  loadBookmarks();
  for (auto& m : g_marks) add(m.book, m.chapter, m.verse, m.verse);
  loadNotes();
  for (auto& n : g_notes)
    if (n.book >= 0) add(n.book, n.chapter, n.verse, n.verse);
  loadHighlights();
  for (auto& h : g_hls) add(h.book, h.chapter, h.verse, h.verse);
  // Then the Daily Bread verses, or a few well-known ones without that file.
  File f = g_pack.storage()->open(g_pack.root() + "/dailybread.txt", FILE_READ);
  verseref::Ref r;
  if (f) {
    while (f.available()) {
      String line = f.readStringUntil('\n');
      line.trim();
      if (line.isEmpty() || line.startsWith("#")) continue;
      if (readRef(line, r)) add(r.book, r.chapter, r.verse, r.lastVerse);
    }
    f.close();
  }
  if (g_pPool.size() < 10)
    for (const char* s : FAMOUS)
      if (readRef(s, r)) add(r.book, r.chapter, r.verse, r.lastVerse);
}

// Four choices: the answer and up to three others in [lo, hi], mostly near it.
void pickChoices(int answer, int lo, int hi, int spread) {
  std::vector<int> c{answer};
  if (hi - lo + 1 <= 4) {
    c.clear();
    for (int i = lo; i <= hi; i++) c.push_back(i);
  } else {
    for (int tries = 0; c.size() < 4 && tries < 200; tries++) {
      int a = tries < 40 ? std::max(lo, answer - spread) : lo, b = tries < 40 ? std::min(hi, answer + spread) : hi;
      int v = a + (int)(esp_random() % (uint32_t)(b - a + 1));
      if (std::find(c.begin(), c.end(), v) == c.end()) c.push_back(v);
    }
  }
  std::sort(c.begin(), c.end());
  g_pCount = (int)c.size();
  for (int i = 0; i < g_pCount; i++) g_pChoice[i] = c[i];
  g_pWrong = 0;
}

void layoutPractice();

void nextQuestion() {
  g_pButtons.clear();
  g_pCount = 0;
  g_pMisses = 0;
  g_pMsg = "";
  g_pStep = 0;
  if (g_pMode == 1) {
    int t;
    do t = 1 + (int)(esp_random() % 65); while (t == g_pLastPick);
    g_pLastPick = t;
    g_pQ = {t, 1, 1, 1};
    pickChoices(t, 0, 65, 6);
  } else {
    if (g_pPool.empty()) return;
    int i;
    do i = (int)(esp_random() % g_pPool.size()); while (i == g_pLastPick && g_pPool.size() > 1);
    g_pLastPick = i;
    g_pQ = g_pPool[i];
    g_pText.clear();
    for (int v = g_pQ.first; v <= g_pQ.last && v < g_pQ.first + 3; v++) {
      if (!g_pText.empty()) g_pText += ' ';
      g_pText += verseText(g_pQ.book, g_pQ.chapter, v);
    }
    pickChoices(g_pQ.book, 0, 65, 8);
  }
  layoutPractice();
  g_dirty = true;
}

void openPractice(int mode) {
  g_pMode = mode;
  g_pLastPick = -1;
  g_pAsked = g_pFirstTry = 0;
  if (mode == 0) buildPracticePool();
  g_screen = Screen::Practice;
  g_scroll.stop();
  nextQuestion();
}

String choiceLabel(int v) {
  if (g_pMode == 1 || g_pStep == 0) return g_pack.book(v).name;
  return g_pStep == 1 ? "Chapter " + String(v) : "Verse " + String(v);
}

// The reference found so far: "John 3:__".
String practiceSoFar() {
  const PracticeRef& q = g_pQ;
  String book = g_pStep >= 1 ? g_pack.book(q.book).name : String("____");
  String ch = g_pStep >= 2 ? String(q.chapter) : String("__");
  String v = g_pStep >= 3 ? String(q.first) + (q.last > q.first ? "-" + String(q.last) : String("")) : String("__");
  return book + " " + ch + ":" + v;
}

// Choice buttons (or Open it / Next when found), at the bottom of the screen.
void layoutPractice() {
  g_pButtons.clear();
  bool land = W > H;
  int x = colX(), w = colW(), bh = land ? 84 : 112, gap = 16;
  bool found = (g_pMode == 0 && g_pStep == 3) || (g_pMode == 1 && g_pStep == 1);
  int rows = found ? 1 : (g_pCount + 1) / 2;
  int y = H - 24 - rows * bh - (rows - 1) * gap;
  if (found) {
    if (g_pMode == 0) {
      int hw = (w - gap) / 2;
      g_pButtons.push_back({(int16_t)x, (int16_t)y, (int16_t)hw, (int16_t)bh, 200, "Open it"});
      g_pButtons.push_back({(int16_t)(x + hw + gap), (int16_t)y, (int16_t)hw, (int16_t)bh, 201, "Next verse"});
    } else {
      g_pButtons.push_back({(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)bh, 201, "Next book"});
    }
    return;
  }
  int hw = (w - gap) / 2;
  for (int i = 0; i < g_pCount; i++) {
    int bx = x + (i % 2) * (hw + gap), by = y + (i / 2) * (bh + gap);
    g_pButtons.push_back({(int16_t)bx, (int16_t)by, (int16_t)hw, (int16_t)bh, 300 + i, choiceLabel(g_pChoice[i])});
  }
}

void practicePick(int i) {
  if (i < 0 || i >= g_pCount || (g_pWrong & (1 << i))) return;
  int v = g_pChoice[i];
  const PracticeRef& q = g_pQ;
  if (g_pMode == 1) {
    if (v == q.book) {
      g_pStep = 1;
      g_pAsked++;
      if (!g_pMisses) g_pFirstTry++;
      g_pMsg = "Yes. " + bookPlace(v);
      g_pMsgGood = true;
    } else {
      g_pWrong |= 1 << i;
      g_pMisses++;
      g_pMsg = "Not quite. " + g_pack.book(v).name + " is book " + String(v + 1) + ", so look " +
               (v < q.book ? "further on." : "further back.");
      g_pMsgGood = false;
    }
    layoutPractice();
    g_dirty = true;
    return;
  }
  int answer = g_pStep == 0 ? q.book : g_pStep == 1 ? q.chapter : q.first;
  if (v != answer) {
    g_pWrong |= 1 << i;
    g_pMisses++;
    g_pMsgGood = false;
    if (g_pStep == 0)
      g_pMsg = (v < 39) != (q.book < 39) ? String("Not quite. A hint: it is in the ") + (q.book < 39 ? "Old" : "New") +
                                               " Testament."
                                         : String("Not quite. A hint: it is in ") + study::bookGroup(q.book) + ".";
    else
      g_pMsg = String("Not quite: it is a ") + (answer > v ? "later " : "earlier ") +
               (g_pStep == 1 ? "chapter." : "verse.");
    layoutPractice();
    g_dirty = true;
    return;
  }
  g_pMsgGood = true;
  const Book& b = g_pack.book(q.book);
  if (g_pStep == 0) {
    g_pMsg = "Yes, " + b.name + ". " + bookPlace(q.book);
    if (b.chapters == 1) {
      g_pMsg += " It has only one chapter, so people just say the verse.";
      g_pStep = 2;
      int n = g_pack.versesInChapter(g_pack.chapterIndex(q.book, 1));
      pickChoices(q.first, 1, n, 5);
    } else {
      g_pStep = 1;
      pickChoices(q.chapter, 1, b.chapters, 6);
    }
  } else if (g_pStep == 1) {
    g_pMsg = "Yes, chapter " + String(q.chapter) + " of " + String(b.chapters) + ".";
    g_pStep = 2;
    pickChoices(q.first, 1, g_pack.versesInChapter(g_pack.chapterIndex(q.book, q.chapter)), 5);
  } else {
    g_pStep = 3;
    g_pAsked++;
    if (!g_pMisses) g_pFirstTry++;
    g_pMsg = "Say it: " + sayRef(q.book, q.chapter, q.first) +
             (q.last > q.first ? String(" to ") + String(q.last) : String("")) + ".";
  }
  layoutPractice();
  g_dirty = true;
}

void practiceTap(int x, int y) {
  for (auto& b : g_pButtons) {
    if (!b.contains(x, y)) continue;
    if (b.id == 200) openVerse(g_pQ.book, g_pQ.chapter, g_pQ.first);
    else if (b.id == 201) nextQuestion();
    else practicePick(b.id - 300);
    return;
  }
}

void drawPractice(const Theme& t) {
  g_canvas.fillScreen(t.bg);
  int x = colX(), w = colW();
  int y = BAR_H + 30;
  int bottom = g_pButtons.empty() ? H : g_pButtons.front().y - 20;
  const lgfx::IFont* small = rwfont::body(0, rwfont::REGULAR);
  if (g_pMode == 0 && g_pPool.empty()) {
    g_canvas.setFont(small);
    g_canvas.setTextColor(t.heading);
    for (auto& l : wrap("No verses to practise with. Copy dailybread.txt into the rootword folder on the card.", small, w)) {
      g_canvas.drawString(l.c_str(), x, y);
      y += 40;
    }
  } else if (g_pMode == 0) {
    drawCentered(practiceSoFar(), y + 24, rwfont::bold(40), t.verseNum);
    y += 70;
    const char* ask[] = {"Which book is it in?", "Which chapter?", "Which verse?", "Found it!"};
    drawCentered(ask[g_pStep], y + 18, rwfont::bold(30), t.heading);
    y += 56;
    // The verse, as much as fits above the message.
    const lgfx::IFont* f = rwfont::body(W > H ? 0 : 1, rwfont::REGULAR);
    int lh = W > H ? 38 : 44;
    int msgLines = g_pMsg.isEmpty() ? 0 : (int)wrap(g_pMsg, small, w).size();
    g_canvas.setFont(f);
    int room = (bottom - y - msgLines * 38 - 30 - (g_pAsked ? 40 : 0)) / lh;
    g_canvas.setTextColor(t.text);
    for (auto& l : seekLines("\xE2\x80\x9C" + g_pText + "\xE2\x80\x9D", w, std::max(1, room))) {
      g_canvas.drawString(l.c_str(), x, y);
      y += lh;
    }
    y += 20;
  } else {
    // Books in Order: the books before it.
    int tb = g_pQ.book;
    String before;
    for (int b = std::max(0, tb - 3); b < tb; b++) before += g_pack.book(b).name + ",  ";
    drawCentered(g_pStep == 1 ? before + g_pack.book(tb).name : before + "...", y + 24,
                 rwfont::bold(W > H ? 30 : 28), t.verseNum);
    y += 70;
    drawCentered(g_pStep == 1 ? "Found it!" : "Which book comes next?", y + 18, rwfont::bold(30), t.heading);
    y += 70;
  }
  if (!g_pMsg.isEmpty()) {
    int stop = bottom - (g_pAsked ? 40 : 0);
    auto lines = wrap(g_pMsg, small, w);
    g_canvas.setFont(small);
    g_canvas.setTextColor(g_pMsgGood ? t.verseNum : t.red);
    for (auto& l : lines) {
      if (y > stop - 38) break;
      g_canvas.drawString(l.c_str(), x, y);
      y += 38;
    }
  }
  if (g_pAsked) {  // the score, just above the buttons
    g_canvas.setFont(rwfont::bold(22));
    g_canvas.setTextColor(t.heading);
    g_canvas.setTextDatum(textdatum_t::bottom_center);
    String sc = "Found on the first try: " + String(g_pFirstTry) + " of " + String(g_pAsked);
    g_canvas.drawString(sc.c_str(), W / 2, bottom + 6);
    g_canvas.setTextDatum(textdatum_t::top_left);
  }
  for (int i = 0; i < (int)g_pButtons.size(); i++) {
    const Button& b = g_pButtons[i];
    if (b.id >= 300 && (g_pWrong & (1 << (b.id - 300)))) {
      Theme s = t;
      s.button = t.bg;
      s.buttonText = t.line;
      drawButtonFit(b, s);
    } else if (b.id == 201 || b.id == 200) {
      if (b.id == 201) drawButtonStrong(b, t);
      else drawButtonFit(b, t);
    } else {
      drawButtonFit(b, t);
    }
  }
  drawHeader(t, g_pMode == 0 ? "Chapter and Verse" : "Books in Order");
  for (auto& b : g_buttons) drawButton(g_canvas, b, t, rwfont::bold(30));
}

// Tell the reader which verses of the open chapter have a bookmark, a note or a highlight.
void refreshMarks() {
  int n = g_pack.versesInChapter(g_pack.chapterIndex(g_book, g_chapter));
  std::vector<uint8_t> m;
  std::vector<uint32_t> h;
  bool marks = features::on(features::BOOKMARKS), notes = features::on(features::NOTES);
  if (marks || notes) m.assign(n, 0);
  if (marks) {
    loadBookmarks();
    for (auto& b : g_marks)
      if (b.book == g_book && b.chapter == g_chapter && b.verse >= 1 && b.verse <= n) m[b.verse - 1] |= Reader::MARK_BOOKMARK;
  }
  if (notes) {
    loadNotes();
    for (auto& x : g_notes)
      if (x.book == g_book && x.chapter == g_chapter && x.verse >= 1 && x.verse <= n) m[x.verse - 1] |= Reader::MARK_NOTE;
  }
  if (features::on(features::HIGHLIGHTS)) {
    loadHighlights();
    h.assign(n, 0);
    for (auto& x : g_hls)
      if (x.book == g_book && x.chapter == g_chapter && x.verse >= 1 && x.verse <= n) h[x.verse - 1] = hlColor(x.color, g_night);
  }
  g_reader.setMarked(m);
  g_reader.setHighlights(h);
  if (g_night) g_reader.setHighlightInk(HL_NIGHT_TEXT, HL_NIGHT_ITALIC, HL_NIGHT_RED);
  else g_reader.setHighlightInk(0, 0, 0);
  g_reader.setNoteColor(noteRibbon(g_night));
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
  if (shema::failed()) {
    g_reader.setHighlight(-1, -1);
    showToast(shema::error());
    g_dirty = true;
    return;
  }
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
    if (g_screen == Screen::Note) {
      if (k == tab5kb::ESC) onButton(BTN_BACK);
      else if (k == tab5kb::ENTER) noteChar('\n', false);
      else noteChar(k, false);
      continue;
    }
    if (g_screen == Screen::Practice && k >= '1' && k <= '4') {
      practicePick(k - '1');
      continue;
    }
    if (g_screen == Screen::Practice && k == tab5kb::ENTER) {
      for (auto& b : g_pButtons)
        if (b.id == 201) nextQuestion();
      continue;
    }
    if (g_screen == Screen::Map) {
      int step = 160;
      if (k == tab5kb::UP) waymarks::nudge(0, step);
      else if (k == tab5kb::DOWN) waymarks::nudge(0, -step);
      else if (k == tab5kb::LEFT) waymarks::nudge(step, 0);
      else if (k == tab5kb::RIGHT) waymarks::nudge(-step, 0);
      else if (k == '+' || k == '=') waymarks::zoomBy(1);
      else if (k == '-') waymarks::zoomBy(-1);
      else if (k == tab5kb::ENTER && waymarks::chosen() >= 0) openPlaceVerses();
      else if (k == tab5kb::ESC || k == tab5kb::BACKSPACE) onButton(BTN_BACK);
      g_dirty = true;
      continue;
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
    case BTN_NOTES: openNotesList(); break;
    case BTN_STUDY: openStudy(); break;
    case BTN_GUIDE_READ: guideRead(); break;
    case BTN_GUIDE_NOTE: guideNote(); break;
    case BTN_LISTEN: listen(); break;
    case BTN_MAPS: openMap(-1, Screen::Books); break;
    case BTN_CLOSER: waymarks::zoomBy(1); break;
    case BTN_FARTHER: waymarks::zoomBy(-1); break;
    case BTN_PLACE: openPlaceVerses(); break;
    case BTN_ATLAS:
      g_mapPlace = waymarks::chosen();
      openAtlas(0);
      break;
    case BTN_BACK:
      if (g_screen == Screen::Note) {
        noteDone();
      } else if (g_screen == Screen::Branches) {
        branchesBack();
      } else if (g_screen == Screen::PlaceVerses) {
        g_screen = Screen::Map;
        g_scroll.stop();
        g_dirty = true;
      } else if (g_screen == Screen::Map && g_plateShown >= 0) {
        openAtlas(g_atlasScroll);
      } else if (g_screen == Screen::Atlas) {
        openMap(g_mapPlace, g_mapBack);
      } else if (g_screen == Screen::Map && g_mapBack == Screen::Books) {
        openBooks();
      } else if (g_screen == Screen::Notes || g_screen == Screen::Study) {
        openBooks();
      } else if (g_screen == Screen::Guide || g_screen == Screen::Practice) {
        openStudy();
      } else if (g_screen == Screen::Chapters) {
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
  } else if (g_screen == Screen::Verse || g_screen == Screen::Note || g_screen == Screen::Practice) {
    top = bottom = 0;  // nothing scrolls
  } else if ((g_screen == Screen::Books && booksBar()) || guideBar()) {
    bottom = H - BAR_H;
  }
  if (g_screen == Screen::Map) {
    if (waymarks::touch(tap)) g_dirty = true;
  } else if (g_scroll.update(tap, top, bottom)) {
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
  if (g_screen == Screen::Verse) {
    verseMenuTap(tap.x, tap.y);
    return;
  }
  if (g_screen == Screen::Note) {
    noteTap(tap.x, tap.y);
    return;
  }
  if (g_screen == Screen::Notes) {
    notesTap(tap.x, tap.y);
    return;
  }
  if (g_screen == Screen::Branches) {
    branchesTap(tap.x, tap.y);
    return;
  }
  if (g_screen == Screen::Map) {
    mapTap(tap.x, tap.y);
    return;
  }
  if (g_screen == Screen::PlaceVerses) {
    placeVersesTap(tap.y);
    return;
  }
  if (g_screen == Screen::Atlas) {
    atlasTap(tap.y);
    return;
  }
  if (g_screen == Screen::Study) {
    studyTap(tap.x, tap.y);
    return;
  }
  if (g_screen == Screen::Practice) {
    practiceTap(tap.x, tap.y);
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
    // Press and hold a verse: the verse menu (bookmark, note, highlight).
    if (tap.held && verseMenuOn() && g_reader.wordAt(tap.x, docY, verse, word)) {
      openVerseMenu(verse, word);
      return;
    }
    // Notes: tap the blue ribbon (or the verse number beside it) to read the note.
    if (!tap.held && features::on(features::NOTES) && tap.x < g_reader.marginRight()) {
      for (int vi : g_reader.numbersOnLine(docY)) {
        int vn = g_reader.verse(vi).number;
        if (findNote(g_book, g_chapter, vn) >= 0) {
          openNote(g_book, g_chapter, vn, "", Screen::Reader);
          return;
        }
      }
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
  if (g_screen == Screen::Map) {
    if (waymarks::work()) g_dirty = true;
  } else if (g_screen != Screen::PlaceVerses) {
    waymarks::close();  // the map was left: give its memory back
  }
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
  delay(g_scroll.moving() || (g_screen == Screen::Map && waymarks::moving()) ? 1 : 10);
}
