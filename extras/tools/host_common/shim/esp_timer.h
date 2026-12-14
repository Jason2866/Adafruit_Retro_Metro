// extras/tools/host_common/shim/esp_timer.h
#ifndef RM_HOST_ESP_TIMER_H
#define RM_HOST_ESP_TIMER_H

#include <stdint.h>
#include <time.h>

// Host stand-in for ESP-IDF esp_timer_get_time(): microseconds from the monotonic clock.
static inline int64_t esp_timer_get_time(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (int64_t)ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

#endif
