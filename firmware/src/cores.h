// Root Word - sharing heavy drawing between the Tab5's two processor cores.
#pragma once

#ifdef ESP_PLATFORM
#include <functional>
namespace cores {
// Run work(0) here and work(1) on the other core, and return when both are done.
// Call it from the main loop only. The two must not write to the same rows.
void both(const std::function<void(int)>& work);
}  // namespace cores
#else  // on a computer (the map test): one after the other
namespace cores {
template <class F>
void both(const F& work) {
  work(0);
  work(1);
}
}  // namespace cores
#endif
