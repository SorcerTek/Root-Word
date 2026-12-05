// Root Word - fast copy of finished frames to the Tab5's screen.
//
// M5GFX's pushSprite() converts every pixel one at a time (the canvas stores
// colours byte-swapped, the screen's frame buffer does not), which takes about
// 60 ms for the text area. Here whole rows are copied with a word-at-a-time
// byte swap straight into the frame buffer, then flushed from the CPU cache so
// the display hardware sees them.
#pragma once

#include <M5Unified.h>

namespace screen {

// Find the frame buffer. Returns false if direct copying is not possible
// (then present() falls back to M5GFX).
bool begin();
bool direct();
// True in landscape: rows are turned by 90 degrees on the way to the frame buffer.
bool turned();
// Panel rotation as the frame buffer sees it (for the log).
int rotation();

// Where to take screen row y (0..H-1) from: a full-width row of 16-bit pixels
// in M5GFX canvas format.
typedef const uint16_t* (*RowSource)(int y, void* ctx);

// Copy screen rows [y0, y1) to the screen.
void present(int y0, int y1, RowSource src, void* ctx);

// Copy `rows` full-width rows starting at row srcRow of a canvas buffer (srcH
// rows tall) to screen rows starting at dstRow. Uses the P4's picture processor
// (PPA) when it is available, otherwise the CPU.
void copyRows(const uint16_t* src, int srcH, int srcRow, int rows, int dstRow);
// True if copyRows() uses the picture processor.
bool hardware();

}  // namespace screen
