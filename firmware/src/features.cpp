#include "features.h"

#include <Preferences.h>

namespace features {
namespace {

constexpr Info INFO[COUNT] = {
    {WELLSPRING, "f_well", "Wellspring", "Tap a word to see the Greek or Hebrew behind it.", true, -1},
    {HEBREW_POINTS, "f_hpts", "Hebrew vowel points", "Show the vowel marks under and over Hebrew letters.", true,
     WELLSPRING},
    {DAILY_BREAD, "f_bread", "Daily Bread", "A verse drawn at random each time Root Word starts, on a card above the chapter.",
     true, -1},
    {DAILY_WHOLE, "f_bwhole", "Any verse in the Bible",
     "Draw from the whole Bible instead of the hand-picked verses in dailybread.txt.", false, DAILY_BREAD},
    {SHEMA, "f_shema", "Shema", "Hear the chapter read aloud. \u201CFaith cometh by hearing.\u201D", true, -1},
    {LAMPLIGHT, "f_lamp", "Lamplight", "Light each word as it is read.", true, SHEMA},
    {SEEK, "f_seek", "Seek", "Find a passage from what you remember of it, in your own words (Seek, on the Books page).",
     true, -1},
    {SEEK_GOTO, "f_goto", "Go to a verse",
     "Type a reference in Seek, such as John 3:16 or Ps 23, to go straight there.", true, SEEK},
    {VERSE_PER_LINE, "f_vpl", "One verse per line", "Start each verse on a new line, numbers in the margin.", true,
     -1},
    {RED_LETTERS, "f_red", "Red letters", "Show the words of Jesus in red.", true, -1},
    {BOOT_ANIMATION, "f_boot", "Startup animation", "Play the animation and show the logo when Root Word starts.", true, -1},
    {DIM_IDLE, "f_dim", "Dim when idle",
     "Dim the screen after 3 minutes without a touch (not while Shema reads). A touch wakes it.", true, -1},
    {BOOKMARKS, "f_bookmarks", "Bookmarks",
     "Press and hold a verse, then tap Bookmark (a red ribbon). Bookmarks is on the Books page.", true, -1},
    {NOTES, "f_notes", "Notes",
     "Press and hold a verse, then tap Note to write about it (a blue ribbon; tap it to read the note). Notes is on "
     "the Books page, and they are kept in rootword/notes.txt on the SD card.",
     true, -1},
    {HIGHLIGHTS, "f_hl", "Highlights", "Press and hold a verse to colour it, like a highlighter in a paper Bible.",
     true, -1},
    {STUDY, "f_study", "Study",
     "Ways to study the Bible, and practice finding a verse by book, chapter and verse (Study, on the Books page).",
     true, -1},
    {KEYBOARD, "f_kbd", "Tab5 keyboard",
     "Type in Seek and move around with the M5Stack Tab5 Keyboard: arrows and page keys scroll, Esc goes back.",
     true, -1},
    {BRANCHES, "f_branch", "Branches",
     "Press and hold a verse, then tap Branches to see where the Bible tells the same story or says the same "
     "thing.",
     true, -1},
    {WAYMARKS, "f_way", "Waymarks",
     "Press and hold a place name to see it on a map, or tap Maps on the Books page. \u201CSet thee up waymarks.\u201D",
     true, -1},
};

// The table must list the features in the same order as the Id enum (0.7.3 and
// 0.7.4 had Bookmarks and Dim when idle swapped, so each switch worked the other).
constexpr bool inOrder() {
  for (int i = 0; i < COUNT; i++)
    if (INFO[i].id != i) return false;
  return true;
}
static_assert(inOrder(), "features: INFO must be in the order of the Id enum");

bool g_on[COUNT];

}  // namespace

const Info& info(Id id) { return INFO[id]; }

void load() {
  Preferences p;
  p.begin("rootword", true);
  for (int i = 0; i < COUNT; i++) g_on[i] = p.getBool(INFO[i].key, INFO[i].defaultOn);
  p.end();
}

bool on(Id id) { return g_on[id]; }

void set(Id id, bool value) {
  g_on[id] = value;
  Preferences p;
  p.begin("rootword", false);
  p.putBool(INFO[id].key, value);
  p.end();
}

}  // namespace features
