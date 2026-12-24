// Root Word - Waymarks: the places the Bible names, on a map.
//
// "Set thee up waymarks" (Jeremiah 31:21). Everything comes from the SD card:
// placewords (which words of a verse name a place), places (where each one is) and
// waymarks.map (the pictures of the land). See tools/FORMAT.md. Nothing is kept in
// memory while no map is open.
#pragma once

#include <M5Unified.h>

#include <string>
#include <vector>

#include "mapview.h"
#include "pack.h"
#include "ui.h"

namespace waymarks {

// A place named in a verse: words first to last are its name.
struct Mention {
  int first, last, place;
  std::string name;
};
// The places a verse names, in order, each once. Needs no map to be open.
std::vector<Mention> inVerse(Pack& pack, uint32_t verse);

struct Place {
  std::string name;
  std::string about;             // where it is, and how sure that is
  std::vector<uint32_t> verses;  // global verse numbers
};

// One of the old maps (atlas.map and atlas.txt), from an atlas of 1915.
struct Plate {
  std::string title, years;
  int width, height;
};
std::vector<Plate> plates(Pack& pack);  // empty if they are not on the card
// Show one of them instead of the Bible lands. False if it is missing (see error()).
bool openPlate(Pack& pack, int number, const Plate& plate);

// Load what the map needs. False if a file is missing (see error()).
bool open(Pack& pack);
void close();  // gives the memory back
bool isOpen();
const String& error();

// The part of the canvas the map is drawn in.
void setArea(int width, int top, int height);
void setNight(bool night);
// Start at the Holy Land, or at a place.
void home();
void choose(int place, bool goThere);  // -1: none
int chosen();
const Place& chosenPlace();
// Rows at the bottom of the area covered by something else.
void setCovered(int rows);

// Fingers: one moves the map, two bring it closer. Returns true if the map has to
// be drawn again; a touch that did not move is reported as a tap.
bool touch(Tap& tap);
bool moving();
void nudge(int dx, int dy);  // keyboard
void zoomBy(int steps);      // buttons: a whole step closer or farther
// The place drawn at (x, y), or -1.
int hit(int x, int y);

// Read pictures that are still missing, for a short while. True if there are new ones.
bool work();
void draw(M5Canvas& c);

}  // namespace waymarks
