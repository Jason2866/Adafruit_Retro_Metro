// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Standalone ESP-IDF self-test. It compiles and exercises the same USB host
// HAL and report decoder as the Retro_Metro firmware; this is not an Arduino
// sketch.

#include "hal/rm_hal_gamepad.h"
#include "input/usb_gamepad_decode.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static uint32_t s_last_buttons[HAL_GAMEPAD_MAX];
static uint32_t s_last_reports[HAL_GAMEPAD_MAX];
static bool s_last_connected[HAL_GAMEPAD_MAX];

static uint64_t uptime_ms() { return (uint64_t)esp_timer_get_time() / 1000ULL; }

static void log_line(const char *line) {
  printf("[usb %" PRIu64 " ms] %s\n", uptime_ms(), line);
}

static void print_buttons(uint32_t buttons) {
  if (!buttons) {
    printf("(none)");
    return;
  }
  for (unsigned i = 0; i < USB_PAD_BUTTON_COUNT; i++) {
    if (buttons & (1u << i)) printf("%s ", usb_pad_button_name(i));
  }
}

static void print_report_sample(const hal_gamepad_state_t *s) {
  uint16_t len = s->report_len;
  if (len > sizeof(s->report)) len = sizeof(s->report);
  uint16_t shown = len < 16 ? len : 16;
  printf(" %u bytes:", len);
  for (uint16_t i = 0; i < shown; i++) printf(" %02X", s->report[i]);
  if (len > shown) printf(" ...");

  if (s->kind && !strcmp(s->kind, "DualShock 4") && len >= 10) {
    printf(" | LX %3u LY %3u RX %3u RY %3u L2 %3u R2 %3u", s->report[1], s->report[2],
           s->report[3], s->report[4], s->report[8], s->report[9]);
  } else if (s->kind && !strcmp(s->kind, "DualSense") && len >= 7) {
    printf(" | LX %3u LY %3u RX %3u RY %3u L2 %3u R2 %3u", s->report[1], s->report[2],
           s->report[3], s->report[4], s->report[5], s->report[6]);
  } else if (s->kind && !strcmp(s->kind, "XInput") && len >= 14) {
    int16_t lx = (int16_t)(s->report[6] | (s->report[7] << 8));
    int16_t ly = (int16_t)(s->report[8] | (s->report[9] << 8));
    int16_t rx = (int16_t)(s->report[10] | (s->report[11] << 8));
    int16_t ry = (int16_t)(s->report[12] | (s->report[13] << 8));
    printf(" | LX %6d LY %6d RX %6d RY %6d LT %3u RT %3u", lx, ly, rx, ry,
           s->report[4], s->report[5]);
  }
}

extern "C" void app_main(void) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  printf("\nRetro_Metro USB gamepad self-test (ESP-IDF, ESP32-P4)\n");
  printf("Connect a controller to the board's USB-OTG host port.\n");
  printf("Supported layouts include DualSense / DualSense Edge, DualShock 4, wired XInput and generic HID.\n\n");

  if (!hal_gamepad_init(log_line)) {
    printf("FAILED: gamepad init: %s\n", hal_gamepad_last_error());
    return;
  }

  printf("USB host started; waiting for controllers.\n");
  uint64_t last_report_ms = uptime_ms();
  for (;;) {
    uint64_t now_ms = uptime_ms();
    bool report_now = now_ms - last_report_ms >= 1000;
    uint64_t interval_ms = now_ms - last_report_ms;
    if (report_now) last_report_ms = now_ms;

    for (int i = 0; i < HAL_GAMEPAD_MAX; i++) {
      hal_gamepad_state_t s = {};
      bool connected = hal_gamepad_get(i, &s);
      if (connected != s_last_connected[i]) {
        s_last_connected[i] = connected;
        s_last_buttons[i] = 0;
        s_last_reports[i] = s.report_count;
        if (connected) {
          bool pending = s.kind && !strcmp(s.kind, "reading descriptor");
          printf("[usb %" PRIu64 " ms] P%d connected: %04X:%04X \"%s\"; %s\n", uptime_ms(),
                 i + 1, s.vid, s.pid, s.name,
                 pending ? "reading descriptor (classification pending)"
                         : (s.supported ? "supported" : "unsupported"));
        } else {
          printf("[usb %" PRIu64 " ms] P%d disconnected\n", uptime_ms(), i + 1);
        }
      }
      if (!connected) continue;

      if (s.buttons != s_last_buttons[i]) {
        printf("[usb %" PRIu64 " ms] P%d buttons: ", uptime_ms(), i + 1);
        print_buttons(s.buttons);
        printf("\n");
        s_last_buttons[i] = s.buttons;
      }

      if (report_now) {
        uint32_t reports = s.report_count - s_last_reports[i];
        s_last_reports[i] = s.report_count;
        uint32_t rate = interval_ms ? (uint32_t)((uint64_t)reports * 1000 / interval_ms) : 0;
        printf("[usb %" PRIu64 " ms] P%d [%s, %s] %" PRIu32 " reports/s", uptime_ms(), i + 1,
               s.kind ? s.kind : "?", s.supported ? "supported" : "unsupported", rate);
        if (reports) print_report_sample(&s);
        else printf(" - no input reports in this interval");
        printf("\n");
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
