// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro HDMI self-test: the LT8912B DSI-to-DVI adapter (#6539) on the
// Metro ESP32-P4's DSI connector, through Adafruit's LT8912B library
// (Library Manager: "Adafruit LT8912B", with its dependencies).
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, PSRAM Enabled. Serial
// Monitor at 115200. Hardware: a 22-pin 0.5 mm A-B flex cable (#6035) from
// the Metro's DSI connector to the adapter (it's powered from that cable),
// and an HDMI monitor. The adapter's DDC switch: OFF unless you want the
// monitor's EDID read (some monitors' scalers clash with the bridge on I2C).
//
// It reports, then shows color bars:
//   1. the reset line: the bridge's I2C addresses with GPIO20 (PIN_DSI_RESET)
//      held low, then released. Held low, the bridge should not answer.
//   2. HPD_N (GPIO19, low when a monitor is plugged in).
//   3. the monitor's EDID mode, if the DDC switch is on.
//   4. 1280 x 720 at 60 Hz (CEA-861 VIC 4), which two DSI lanes carry at
//      24 bits a pixel (74.25 MHz x 24 = 1782 Mb/s, under 2 x 960). The
//      monitor's preferred mode is usually 1080p, which needs four lanes.

#include <Adafruit_LT8912B_GFX565.h>
#include <Wire.h>

#if !defined(CONFIG_IDF_TARGET_ESP32P4)
#error "This self-test needs an ESP32-P4 board with PSRAM."
#endif

const int RESET_PIN = 20;  // PIN_DSI_RESET on the Metro's DSI connector
const int HPD_PIN = 19;    // HPD_N on the adapter: an input, never driven
const uint32_t LANE_MBPS = 960;

Adafruit_LT8912B bridge;
Adafruit_LT8912B_GFX565 display;

static void scan(const char *when) {
  Serial.printf("  %s:", when);
  for (uint8_t a = 0x48; a <= 0x4B; a++) {
    Wire.beginTransmission(a);
    bool ack = Wire.endTransmission() == 0;
    Serial.printf("  0x%02X %s", a, ack ? "answers" : "-");
  }
  Serial.println();
}

static void halt(const char *msg) {
  Serial.println(msg);
  for (;;) delay(100);
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.println("\nRetro_Metro HDMI self-test (LT8912B)");

  Wire.begin();
  pinMode(HPD_PIN, INPUT);

  Serial.println("[1] reset line (GPIO20):");
  pinMode(RESET_PIN, OUTPUT);
  digitalWrite(RESET_PIN, LOW);
  delay(50);
  scan("held low ");
  digitalWrite(RESET_PIN, HIGH);
  delay(50);
  scan("released ");

  Serial.printf("[2] HPD_N (GPIO19): %s\n", digitalRead(HPD_PIN) ? "high (no monitor seen)" : "low (monitor connected)");

  LT8912B_Timing edid;
  if (Adafruit_LT8912B::readEDIDTiming(edid))
    Serial.printf("[3] monitor's preferred mode: %u x %u at %.2f MHz\n", edid.width, edid.height, edid.pixelClockMHz);
  else
    Serial.println("[3] no EDID (DDC switch off, or not readable)");

  // 1280 x 720 at 60 Hz, CEA-861.
  LT8912B_Timing t720;
  t720.width = 1280;
  t720.height = 720;
  t720.hFrontPorch = 110;
  t720.hSync = 40;
  t720.hBackPorch = 220;
  t720.vFrontPorch = 5;
  t720.vSync = 5;
  t720.vBackPorch = 20;
  t720.pixelClockMHz = 74.25f;
  t720.hSyncPositive = true;
  t720.vSyncPositive = true;
  t720.vic = 4;
  t720.aspectRatio = 2;  // 16:9

  Serial.println("[4] bridge and panel at 1280 x 720 @ 60:");
  if (!bridge.begin(RESET_PIN)) halt("    LT8912B not found on I2C (0x48-0x4A).");
  Serial.println("    bridge found");
  if (!display.begin(bridge, t720, 1, LANE_MBPS)) halt("    display start failed (PSRAM? DSI?)");
  Serial.printf("    panel up: %d x %d\n", display.width(), display.height());

  const uint16_t bars[8] = {0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0000};
  for (int b = 0; b < 8; b++) {
    int16_t l = b * display.width() / 8, r = (b + 1) * display.width() / 8;
    display.fillRect(l, 0, r - l, display.height(), bars[b]);
  }
  if (!display.show()) halt("    couldn't show the framebuffer");
  Serial.println("    color bars shown: white yellow cyan green magenta red blue black");
}

void loop() {
  static int last = -1;
  int hpd = digitalRead(HPD_PIN);
  if (hpd != last) {
    Serial.printf("HPD_N: %s\n", hpd ? "high (unplugged)" : "low (plugged in)");
    last = hpd;
  }
  delay(200);
}
