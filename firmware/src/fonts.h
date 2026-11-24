// Root Word - smooth (anti-aliased) fonts loaded from /rootword/fonts on the SD card.
#pragma once

#include <FS.h>
#include <M5GFX.h>

namespace rwfont {

constexpr int BODY_SIZES[] = {24, 28, 34, 40, 48, 58};
constexpr int BODY_COUNT = sizeof(BODY_SIZES) / sizeof(BODY_SIZES[0]);
constexpr int DEFAULT_BODY = 2;  // 34 px

enum Style { REGULAR, ITALIC, BOLD };

// Load every font file into PSRAM. Returns false if any file is missing;
// missing fonts fall back to the built-in font so the device still works.
bool begin(fs::FS& fs, const String& root);

// Body text in one of the BODY_SIZES steps.
const lgfx::IFont* body(int sizeIndex, Style style);
// Verse numbers to go with that body size (small bold).
const lgfx::IFont* verseNumber(int sizeIndex);
// Pixel size of the verse number font for a body size step.
int verseNumberSize(int sizeIndex);
// Fixed-size bold font for buttons and titles (pixel size 16..40).
const lgfx::IFont* bold(int px);

const String& error();

}  // namespace rwfont
