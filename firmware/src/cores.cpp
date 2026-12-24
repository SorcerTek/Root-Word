#include "cores.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace cores {
namespace {

SemaphoreHandle_t g_go = nullptr, g_done = nullptr;
const std::function<void(int)>* g_work = nullptr;
bool g_tried = false, g_ready = false;

void helper(void*) {
  for (;;) {
    xSemaphoreTake(g_go, portMAX_DELAY);
    (*g_work)(1);
    xSemaphoreGive(g_done);
  }
}

}  // namespace

void both(const std::function<void(int)>& work) {
  if (!g_tried) {
    g_tried = true;
    g_go = xSemaphoreCreateBinary();
    g_done = xSemaphoreCreateBinary();
    // Core 0, just below Shema's sound (5), so reading aloud never stutters.
    g_ready = g_go && g_done && xTaskCreatePinnedToCore(helper, "draw2", 6144, nullptr, 4, nullptr, 0) == pdPASS;
  }
  if (!g_ready) {
    work(0);
    work(1);
    return;
  }
  g_work = &work;
  xSemaphoreGive(g_go);
  work(0);
  xSemaphoreTake(g_done, portMAX_DELAY);
}

}  // namespace cores
