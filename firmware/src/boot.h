// Root Word - startup animation and logo (files in /rootword/boot on the SD card).
#pragma once

#include <FS.h>
#include <M5Unified.h>

namespace bootscreen {

// Read /rootword/boot/boot.txt. Returns false if there is no boot animation.
bool begin(fs::FS& fs, const String& root);

// Play the animation once. A tap on the screen skips it.
void playAnimation(M5Canvas& c);

// Show the logo (stays on screen until the next draw).
void showLogo(M5Canvas& c, const char* status = nullptr);

}  // namespace bootscreen
