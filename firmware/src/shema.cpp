#include "shema.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <vector>

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "minimp3.h"
#include "rwlog.h"

namespace shema {
namespace {

constexpr int CHANNEL = 0;             // M5.Speaker virtual channel used for reading
constexpr size_t READ_BUF = 16 * 1024; // compressed data read from the card at a time
constexpr int PCM_BUFS = 3;            // one playing, one queued, one being decoded
constexpr int FRAMES_PER_BUF = 2;      // MP3 frames per PCM buffer (about 100 ms)
constexpr int PCM_LEN = MINIMP3_MAX_SAMPLES_PER_FRAME * FRAMES_PER_BUF;
// The MP3 decoder keeps about 16 KB of working data on the stack, so the task
// needs a big one (8 KB overflowed and restarted the Tab5).
constexpr uint32_t TASK_STACK = 32 * 1024;
constexpr int DEFAULT_LEVEL = 8;
int g_level = DEFAULT_LEVEL;  // volume, 1..MAX_LEVEL

// Volume levels: the speaker's volume goes up in tenths of full (its loudness
// goes with the square of that number, so the steps sound even). Full is louder
// than M5Unified's own default because the speaker's gain is raised to 12 (from 4)
// in play(), the same as Uniden Connect uses on the Tab5; the jack gets the same.
constexpr uint8_t SPK_GAIN = 12;
void applyLevel() { M5.Speaker.setVolume((uint8_t)(255 * g_level / 10)); }

// Headphones. On the Tab5 the ES8388 feeds both the headphone jack and the
// speaker amplifier (M5Unified turns on all four of its outputs), so sound is
// always at the jack; the amplifier has its own switch, SPK_EN, on the IO
// expander at 0x43 (bit 1). The jack's detect line, HP_DET, is bit 7 of the
// same expander (an input). With headphones in, the amplifier is switched off.
constexpr uint8_t IOE1 = 0x43;
constexpr uint8_t IOE_IN = 0x0F;   // input status
constexpr uint8_t IOE_OUT = 0x05;  // output state
constexpr uint8_t SPK_EN = 1 << 1;
constexpr uint8_t HP_DET = 1 << 7;
constexpr bool HP_DET_HIGH_WHEN_IN = true;  // as Uniden Connect has it
fs::FS* g_fs = nullptr;
String g_root;
int g_hp = -1;  // -1 unknown, 0 out, 1 in
uint32_t g_hpCheckMs = 0;

void setAmp(bool on) {
  if (on) M5.In_I2C.bitOn(IOE1, IOE_OUT, SPK_EN, 400000);
  else M5.In_I2C.bitOff(IOE1, IOE_OUT, SPK_EN, 400000);
}

// One line per play and per plug/unplug, in rootword/shema-log.txt, so the
// detect line's sense can be checked from the card.
void logHeadphones(const char* why, uint8_t raw) {
  rwlog::log("Shema: %s: HP_DET raw=%d -> headphones %s", why, (raw & HP_DET) ? 1 : 0, g_hp ? "in" : "out");
  if (!g_fs) return;
  File f = g_fs->open(g_root + "/shema-log.txt", FILE_APPEND);
  if (!f) return;
  f.printf("%lu ms  %s: HP_DET raw=%d -> headphones %s\n", (unsigned long)millis(), why, (raw & HP_DET) ? 1 : 0,
           g_hp ? "in" : "out");
  f.close();
}

void checkHeadphones(const char* why) {
  uint8_t raw = M5.In_I2C.readRegister8(IOE1, IOE_IN, 400000);
  int hp = ((raw & HP_DET) != 0) == HP_DET_HIGH_WHEN_IN ? 1 : 0;
  if (hp == g_hp && why == nullptr) return;
  g_hp = hp;
  setAmp(!hp);
  logHeadphones(why ? why : (hp ? "plugged in" : "unplugged"), raw);
}

struct Timing {
  uint16_t verse;
  uint16_t word;
  uint32_t ms;
};

// Everything below is only allocated while a chapter is being read.
struct State {
  File file;
  mp3dec_t dec;
  uint8_t* in = nullptr;
  size_t inLen = 0;
  int16_t* pcm[PCM_BUFS] = {};
  std::vector<Timing> timings;
  uint32_t rate = 0;
  uint64_t submitted = 0;    // samples handed to the speaker since startMs
  uint32_t startMs = 0;      // position in the chapter where playback started
  uint32_t lastLen[PCM_BUFS] = {};
  int nextBuf = 0;
};

State* g_s = nullptr;
TaskHandle_t g_task = nullptr;
SemaphoreHandle_t g_lock = nullptr;
volatile bool g_stopReq = false;
volatile bool g_paused = false;
volatile bool g_finished = false;
volatile bool g_failed = false;  // a chapter "ended" without any sound: do not go on
volatile bool g_running = false;
const char* g_error = "";
String g_voice;

String readLine(File& f) {
  String s = f.readStringUntil('\n');
  s.trim();
  return s;
}

// The chosen voice if it is on the card, else the first one there ("" if none).
String voiceFolder(fs::FS& fs, const String& root) {
  if (!g_voice.isEmpty() && fs.exists(root + "/shema/" + g_voice)) return g_voice;
  auto all = voices(fs, root);
  return all.empty() ? String() : all[0].folder;
}

String pathFor(fs::FS& fs, const String& root, int book, int chapter, const char* ext) {
  char buf[48];
  snprintf(buf, sizeof(buf), "/%02d/%03d.%s", book + 1, chapter, ext);
  return root + "/shema/" + voiceFolder(fs, root) + buf;
}

void* psram(size_t n) {
  void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : malloc(n);
}

void freeState() {
  if (!g_s) return;
  if (g_s->file) g_s->file.close();
  free(g_s->in);
  for (auto& b : g_s->pcm) free(b);
  delete g_s;
  g_s = nullptr;
}

bool loadTimings(fs::FS& fs, const String& path, std::vector<Timing>& out) {
  out.clear();
  File f = fs.open(path, "r");
  if (!f) return false;
  char magic[4];
  uint32_t count = 0;
  if (f.read((uint8_t*)magic, 4) != 4 || memcmp(magic, "SHT1", 4) != 0 ||
      f.read((uint8_t*)&count, 4) != 4 || count > 20000) {
    f.close();
    return false;
  }
  out.resize(count);
  size_t want = count * sizeof(Timing);
  bool ok = f.read((uint8_t*)out.data(), want) == want;
  f.close();
  if (!ok) out.clear();
  return ok;
}

// Fill the input buffer with more of the file. Returns false at the end of the file.
bool refill(State& s) {
  if (s.inLen == READ_BUF) return true;
  int n = s.file.read(s.in + s.inLen, READ_BUF - s.inLen);
  if (n > 0) s.inLen += n;
  return n > 0;
}

// Decode about FRAMES_PER_BUF frames into pcm. Returns samples written (0 at the end).
size_t decode(State& s, int16_t* pcm) {
  size_t total = 0;
  mp3dec_frame_info_t info;
  for (int f = 0; f < FRAMES_PER_BUF;) {
    if (s.inLen < 2048) refill(s);
    if (s.inLen == 0) break;
    int n = mp3dec_decode_frame(&s.dec, s.in, (int)s.inLen, pcm + total, &info);
    if (info.frame_bytes == 0) {  // no frame found in what is left
      if (!refill(s)) break;
      if (s.inLen == READ_BUF) s.inLen = 0;  // a whole buffer of junk: skip it
      continue;
    }
    memmove(s.in, s.in + info.frame_bytes, s.inLen - info.frame_bytes);
    s.inLen -= info.frame_bytes;
    if (n > 0) {
      if (info.channels == 2) {  // fold stereo down to mono
        for (int i = 0; i < n; i++)
          pcm[total + i] = (int16_t)((pcm[total + 2 * i] + pcm[total + 2 * i + 1]) / 2);
      }
      s.rate = info.hz;
      total += n;
      f++;
    }
  }
  return total;
}

// Start at a verse: the files use a constant bit rate, so a time maps straight
// to a place in the file; the decoder then finds the next frame.
void seekToStart(State& s) {
  if (s.startMs == 0) return;
  s.inLen = s.file.read(s.in, READ_BUF);
  mp3dec_frame_info_t info;
  mp3dec_decode_frame(&s.dec, s.in, (int)s.inLen, s.pcm[0], &info);  // learn the bit rate
  mp3dec_init(&s.dec);
  s.inLen = 0;
  if (info.bitrate_kbps > 0) {
    s.file.seek((size_t)((uint64_t)s.startMs * info.bitrate_kbps / 8));
  } else {
    s.file.seek(0);
    xSemaphoreTake(g_lock, portMAX_DELAY);
    s.startMs = 0;
    xSemaphoreGive(g_lock);
  }
}

void task(void*) {
  State& s = *g_s;
  seekToStart(s);
  while (!g_stopReq) {
    if (g_paused) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    // Wait until the speaker has room for another buffer.
    if (M5.Speaker.isPlaying(CHANNEL) >= 2) {
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    int16_t* buf = s.pcm[s.nextBuf];
    size_t n = decode(s, buf);
    if (n == 0) {
      // A chapter that gives no sound at all is broken (or could not be read):
      // stop, rather than racing on through the chapters.
      if (s.submitted == 0) {
        if (!g_stopReq) {
          g_error = "Shema could not read this chapter.";
          g_failed = true;
        }
        break;
      }
      // End of the chapter: let the last buffers finish.
      while (!g_stopReq && M5.Speaker.isPlaying(CHANNEL)) vTaskDelay(pdMS_TO_TICKS(10));
      if (!g_stopReq) g_finished = true;
      break;
    }
    M5.Speaker.playRaw(buf, n, s.rate, false, 1, CHANNEL);
    xSemaphoreTake(g_lock, portMAX_DELAY);
    s.lastLen[s.nextBuf] = n;
    s.submitted += n;
    xSemaphoreGive(g_lock);
    s.nextBuf = (s.nextBuf + 1) % PCM_BUFS;
  }
  M5.Speaker.stop(CHANNEL);
  g_running = false;
  g_task = nullptr;
  vTaskDelete(nullptr);
}

}  // namespace

std::vector<Voice> voices(fs::FS& fs, const String& root) {
  std::vector<Voice> out;
  File dir = fs.open(root + "/shema");
  if (!dir || !dir.isDirectory()) return out;
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
    String folder = e.name();
    int slash = folder.lastIndexOf('/');
    if (slash >= 0) folder = folder.substring(slash + 1);
    bool isDir = e.isDirectory();
    e.close();
    if (!isDir || folder.startsWith(".")) continue;
    Voice v;
    v.folder = folder;
    v.name = folder;
    File info = fs.open(root + "/shema/" + folder + "/voice.txt", "r");
    if (info) {
      String n = readLine(info);
      if (!n.isEmpty()) v.name = n;
      v.about = readLine(info);
      v.credit = readLine(info);
      info.close();
    }
    out.push_back(v);
  }
  dir.close();
  std::sort(out.begin(), out.end(), [](const Voice& a, const Voice& b) { return a.name < b.name; });
  return out;
}

void setVoice(const String& folder) { g_voice = folder; }
const String& voice() { return g_voice; }

bool available(fs::FS& fs, const String& root, int book, int chapter) {
  return fs.exists(pathFor(fs, root, book, chapter, "mp3"));
}

bool play(fs::FS& fs, const String& root, int book, int chapter, int startVerse) {
  stop();
  g_error = "";
  if (!g_lock) g_lock = xSemaphoreCreateMutex();
  // isEnabled() only says the board has a speaker; begin() is what starts it.
  if (M5.Speaker.config().magnification != SPK_GAIN) {
    auto c = M5.Speaker.config();
    c.magnification = SPK_GAIN;
    if (M5.Speaker.isRunning()) M5.Speaker.end();
    M5.Speaker.config(c);
  }
  if (!M5.Speaker.begin()) {
    g_error = "The speaker could not be started.";
    return false;
  }
  for (int i = 0; i < 50 && !M5.Speaker.isRunning(); i++) delay(2);
  if (!M5.Speaker.isRunning()) {
    g_error = "The speaker could not be started.";
    return false;
  }
  applyLevel();
  M5.Speaker.setChannelVolume(CHANNEL, 255);
  g_fs = &fs;
  g_root = root;
  checkHeadphones("play");

  g_s = new State();
  State& s = *g_s;
  s.in = (uint8_t*)psram(READ_BUF);
  for (auto& b : s.pcm) b = (int16_t*)psram(PCM_LEN * sizeof(int16_t) * 2);  // room for stereo
  if (!s.in || !s.pcm[PCM_BUFS - 1]) {
    g_error = "Not enough memory to read aloud.";
    freeState();
    return false;
  }
  s.file = fs.open(pathFor(fs, root, book, chapter, "mp3"), "r");
  if (!s.file) {
    g_error = voiceFolder(fs, root).isEmpty() ? "There are no Shema voices on the SD card."
                                              : "This voice has no reading for this chapter on the SD card.";
    freeState();
    return false;
  }
  loadTimings(fs, pathFor(fs, root, book, chapter, "tim"), s.timings);  // optional
  mp3dec_init(&s.dec);

  // Start at a verse: find when it starts and jump there. The files use a
  // constant bit rate, so a time maps straight to a place in the file; the
  // decoder then finds the next frame.
  if (startVerse > 0) {
    for (auto& t : s.timings) {
      if (t.verse >= startVerse) {
        s.startMs = t.ms;
        break;
      }
    }
    // The jump itself happens on the reading task (seekToStart): decoding a
    // frame needs about 16 KB of stack, more than the loop task's 8 KB.
  }

  g_stopReq = false;
  g_paused = false;
  g_finished = false;
  g_failed = false;
  g_running = true;
  if (xTaskCreatePinnedToCore(task, "shema", TASK_STACK, nullptr, 5, &g_task, 0) != pdPASS) {
    g_running = false;
    g_error = "Could not start reading.";
    freeState();
    return false;
  }
  return true;
}

void pause() {
  if (!g_running) return;
  g_paused = true;
  M5.Speaker.stop(CHANNEL);
  // What was queued is dropped, so count it as not played. Resuming restarts
  // a moment earlier than where it stopped, which is fine for listening.
  xSemaphoreTake(g_lock, portMAX_DELAY);
  if (g_s) g_s->submitted = g_s->submitted > (uint64_t)PCM_LEN ? g_s->submitted - PCM_LEN : 0;
  xSemaphoreGive(g_lock);
}

void resume() { g_paused = false; }

void stop() {
  if (g_running) {
    g_stopReq = true;
    while (g_running) vTaskDelay(pdMS_TO_TICKS(5));
  }
  freeState();
  g_paused = false;
  if (g_hp == 1) setAmp(true);  // leave the speaker as M5Unified expects it
  g_hp = -1;
}

bool active() { return g_running; }
bool paused() { return g_running && g_paused; }

bool failed() {
  if (!g_failed) return false;
  g_failed = false;
  stop();
  return true;
}

bool finishedChapter() {
  if (!g_finished) return false;
  g_finished = false;
  stop();
  return true;
}

bool current(int& verse, int& word) {
  if (!g_running || !g_s || g_s->timings.empty() || g_s->rate == 0) return false;
  xSemaphoreTake(g_lock, portMAX_DELAY);
  // Samples handed over, minus what is still waiting in the speaker queue.
  uint64_t played = g_s->submitted;
  size_t queued = M5.Speaker.isPlaying(CHANNEL);
  // (The newest buffer waits while the one before it plays; count the playing
  // one as half done.)
  uint32_t newest = g_s->lastLen[(g_s->nextBuf + PCM_BUFS - 1) % PCM_BUFS];
  uint32_t before = g_s->lastLen[(g_s->nextBuf + PCM_BUFS - 2) % PCM_BUFS];
  uint64_t waiting = queued >= 2 ? newest + before / 2 : queued == 1 ? newest / 2 : 0;
  played = played > waiting ? played - waiting : 0;
  uint32_t ms = g_s->startMs + (uint32_t)(played * 1000 / g_s->rate);
  xSemaphoreGive(g_lock);

  const auto& t = g_s->timings;
  size_t lo = 0, hi = t.size();
  while (hi - lo > 1) {  // last word that started at or before ms
    size_t mid = (lo + hi) / 2;
    if (t[mid].ms <= ms) lo = mid; else hi = mid;
  }
  if (t[lo].ms > ms) return false;
  verse = t[lo].verse;
  word = t[lo].word;
  return true;
}

void poll() {
  if (!g_running || millis() - g_hpCheckMs < 300) return;
  g_hpCheckMs = millis();
  checkHeadphones(nullptr);
}

bool headphones() { return g_hp == 1; }

void setLevel(int level) {
  g_level = level < 1 ? 1 : level > MAX_LEVEL ? MAX_LEVEL : level;
  applyLevel();  // takes effect straight away, also while reading
}
int level() { return g_level; }

const char* error() { return g_error; }

}  // namespace shema
