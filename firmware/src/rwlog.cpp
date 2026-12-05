#include "rwlog.h"

#include <Arduino.h>
#include <stdarg.h>

namespace rwlog {

void log(const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n < 0) return;
  Serial.println(buf);
}

}  // namespace rwlog
