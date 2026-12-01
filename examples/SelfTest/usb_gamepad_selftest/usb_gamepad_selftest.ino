// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro USB gamepad self-test: gamepads on the Metro ESP32-P4's USB-A
// port, plugged in directly or through a hub.
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and
// JTAG", PSRAM Enabled. Open Serial Monitor at 115200.
//
// Prints:
//   * every USB device as it enumerates (VID:PID, speed, names), hubs too
//   * which player slot each gamepad gets and how its reports are decoded
//   * every button press/release, by standard position (SOUTH = bottom face
//     button: Cross on PlayStation, A on Xbox, B on Nintendo)
//   * once a second per pad: report rate and the raw report bytes, so the
//     sticks and any unknown controller can be read off directly

#include <Retro_Metro.h>
#include "hal/rm_hal_gamepad.h"
#include "input/usb_gamepad_decode.h"

static uint32_t last_buttons[HAL_GAMEPAD_MAX];
static bool last_connected[HAL_GAMEPAD_MAX];
static uint32_t last_count[HAL_GAMEPAD_MAX];

static void log_line(const char *line) { Serial.println(line); }

static void print_buttons(uint32_t b) {
  if (!b) {
    Serial.print("(none)");
    return;
  }
  for (unsigned i = 0; i < USB_PAD_BUTTON_COUNT; i++) {
    if (b & (1u << i)) Serial.printf("%s ", usb_pad_button_name(i));
  }
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  // Never block on an unread serial port: drop output instead (DEVNOTES #12).
  Serial.setTxTimeoutMs(0);
  Serial.printf("\nRetro_Metro USB gamepad self-test, library %s\n", RETRO_METRO_VERSION);
  Serial.println("USB host on the USB-A port (high-speed OTG), hubs supported.");

  if (!hal_gamepad_init(log_line)) {
    Serial.printf("FAILED: %s\n", hal_gamepad_last_error());
    return;
  }
  Serial.println("Waiting for devices -- plug a gamepad (or a hub) into USB-A.\n");
}

void loop() {
  static uint32_t last_report_ms = 0;
  bool report_now = millis() - last_report_ms >= 1000;
  if (report_now) last_report_ms = millis();

  for (int i = 0; i < HAL_GAMEPAD_MAX; i++) {
    hal_gamepad_state_t s;
    bool conn = hal_gamepad_get(i, &s);
    if (conn != last_connected[i]) {
      last_connected[i] = conn;
      last_buttons[i] = 0;
      last_count[i] = s.report_count;
      if (conn) {
        Serial.printf("P%d connected: %04X:%04X \"%s\"\n", i + 1, s.vid, s.pid, s.name);
      }
    }
    if (!conn) continue;

    if (s.buttons != last_buttons[i]) {
      Serial.printf("P%d buttons: ", i + 1);
      print_buttons(s.buttons);
      Serial.println();
      last_buttons[i] = s.buttons;
    }

    if (report_now) {
      uint32_t rate = s.report_count - last_count[i];
      last_count[i] = s.report_count;
      Serial.printf("P%d [%s] %lu reports/s, %u bytes:", i + 1, s.kind ? s.kind : "?",
                    (unsigned long)rate, s.report_len);
      uint16_t n = s.report_len < 12 ? s.report_len : 12;
      for (uint16_t k = 0; k < n; k++) Serial.printf(" %02X", s.report[k]);
      if (s.kind && !strcmp(s.kind, "DualShock 4") && s.report_len >= 10) {
        Serial.printf("  | L(%3u,%3u) R(%3u,%3u) L2 %3u R2 %3u", s.report[1], s.report[2],
                      s.report[3], s.report[4], s.report[8], s.report[9]);
      }
      Serial.println();
    }
  }
  delay(10);
}
