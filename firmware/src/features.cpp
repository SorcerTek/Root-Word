#include "features.h"

#include <Preferences.h>

namespace features {
namespace {

const Info INFO[COUNT] = {
    {WELLSPRING, "f_well", "Wellspring", "Tap a word to see the Greek or Hebrew behind it.", true, -1},
    {HEBREW_POINTS, "f_hpts", "Hebrew vowel points", "Show the vowel marks under and over Hebrew letters.", true,
     WELLSPRING},
    {VERSE_PER_LINE, "f_vpl", "One verse per line", "Start each verse on a new line, numbers in the margin.", true,
     -1},
    {RED_LETTERS, "f_red", "Red letters", "Show the words of Jesus in red.", true, -1},
    {BOOT_ANIMATION, "f_boot", "Startup animation", "Play the animation and show the logo when Root Word starts.", true, -1},
};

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
