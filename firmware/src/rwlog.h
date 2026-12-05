// Root Word - log lines on the serial port (the Tab5's USB-C port, through the
// chip's own USB serial channel).
#pragma once

namespace rwlog {
void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
}  // namespace rwlog
