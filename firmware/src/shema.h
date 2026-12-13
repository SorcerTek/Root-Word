// Root Word - Shema: the chapter read aloud.
//
// Each voice is a folder on the SD card. In it, each chapter's reading is an
// MP3 file with a small timing file that says when each word starts (used by
// Lamplight to light the word being read):
//
//     rootword/shema/<voice>/voice.txt                            name, one-line description, credit
//     rootword/shema/<voice>/<book 01-66>/<chapter 001-150>.mp3   constant bit rate, mono
//     rootword/shema/<voice>/<book 01-66>/<chapter 001-150>.tim   word timings (see below)
//
// Only the voices someone copies to the card show up, so each person picks
// the voices they like and leaves the rest off.
//
// .tim file, little endian:
//     "SHT1"  uint32 count  then count records of
//     uint16 verse (0-based within the chapter)  uint16 word (0-based, words split
//     on spaces exactly as kjv.txt prints them)  uint32 start in milliseconds
//     Records are in reading order.
//
// Playback runs on its own task, so the reader keeps scrolling while it reads.
// Shema takes no memory until a chapter is played, and stop() frees it again.
#pragma once

#include <FS.h>

#include <vector>

namespace shema {

struct Voice {
  String folder;  // folder name under rootword/shema
  String name;    // first line of voice.txt (the folder name if there is none)
  String about;   // second line
  String credit;  // third line
};

// The voices on the card, sorted by name. Read each time it is called.
std::vector<Voice> voices(fs::FS& fs, const String& root);
// The voice to read with (folder name). Empty: the first voice on the card.
void setVoice(const String& folder);
const String& voice();

// Is there a reading for this chapter on the card? (book: 0-based, chapter: 1-based)
bool available(fs::FS& fs, const String& root, int book, int chapter);

// Start reading a chapter at a verse (0-based within the chapter).
bool play(fs::FS& fs, const String& root, int book, int chapter, int startVerse = 0);
void pause();
void resume();
void stop();

bool active();   // playing or paused
bool paused();
// True once, after the chapter has been read to the end (to go on to the next one).
bool finishedChapter();
// True once, if a chapter stopped without giving any sound (error() says why).
bool failed();

// The word being read now. False if nothing is playing or no timings were found.
bool current(int& verse, int& word);

// Volume level, 1..MAX_LEVEL (default 8). Takes effect straight away.
constexpr int MAX_LEVEL = 10;
void setLevel(int level);
int level();

// Call often from the loop: while reading, it checks the headphone jack now and
// then and switches the speaker off while headphones are plugged in.
void poll();
// Headphones plugged in (as of the last check while reading).
bool headphones();

// Why the last play() failed.
const char* error();

}  // namespace shema
