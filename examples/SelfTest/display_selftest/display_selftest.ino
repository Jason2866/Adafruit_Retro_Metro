// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro display self-test: Raspberry Pi Touch Display 2 on the
// Metro ESP32-P4's DSI connector.
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and
// JTAG", PSRAM Enabled. Open Serial Monitor at 115200.
//
// Stages, each announced on serial so a blank screen still tells you where
// it stopped:
//   1. I2C scan of the shared bus (display MCU 0x45, touch 0x5D expected)
//   2. Display bring-up (see hal_display_init() for the steps)
//   3. Built-in DSI color bars  -> the link works, independent of PSRAM
//   4. Solid red, green, blue, white -> the color order is right
//   5. Orientation chart: colored corners, border, gradient
//   6. Frame-rate check: full-screen redraw + cache flush timing
//   7. Touch: draws where you touch; BOOT button clears

#include <Retro_Metro.h>
#include <Wire.h>

#ifdef RM_BOARD_METRO_P4
#include "boards/metro_p4/pi_display2/pi_display2.h"
#endif

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

static const uint16_t BLACK = 0x0000;
static const uint16_t WHITE = 0xFFFF;
static const uint16_t RED = RGB565(255, 0, 0);
static const uint16_t GREEN = RGB565(0, 255, 0);
static const uint16_t BLUE = RGB565(0, 0, 255);
static const uint16_t YELLOW = RGB565(255, 255, 0);
static const uint16_t CYAN = RGB565(0, 255, 255);
static const uint16_t MAGENTA = RGB565(255, 0, 255);

static uint16_t *fb;
static int W, H;
static bool touch_ok = false;

static void fill_rect(int x, int y, int w, int h, uint16_t c) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  if (w <= 0 || h <= 0) return;
  for (int j = 0; j < h; j++) {
    uint16_t *row = fb + (size_t)(y + j) * W + x;
    for (int i = 0; i < w; i++) row[i] = c;
  }
}

static void fill_screen(uint16_t c) {
  // Two pixels per 32-bit store; the framebuffer is 4-byte aligned.
  uint32_t c2 = ((uint32_t)c << 16) | c;
  uint32_t *p = (uint32_t *)fb;
  size_t n = (size_t)W * H / 2;
  for (size_t i = 0; i < n; i++) p[i] = c2;
}

static void halt(const char *why) {
#if RM_LED >= 0
  pinMode(RM_LED, OUTPUT);
#endif
  for (;;) {
    Serial.printf("FAILED: %s\n", why);
    for (int i = 0; i < 20; i++) {  // fast blink = display failure
#if RM_LED >= 0
      digitalWrite(RM_LED, i & 1);
#endif
      delay(100);
    }
  }
}

static void i2c_scan() {
  Serial.printf("\n[1] I2C scan (SDA %d / SCL %d):\n", RM_I2C_SDA, RM_I2C_SCL);
  Wire.begin(RM_I2C_SDA, RM_I2C_SCL, 100000);
  int found = 0;
  for (uint8_t a = 0x08; a < 0x78; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      const char *what = "";
      if (a == 0x45) what = "  <- Pi Touch Display 2 MCU";
      else if (a == 0x5D || a == 0x14) what = "  <- GT911 touch (powered by the MCU, may appear only after init)";
      else if (a == 0x48 || a == 0x49 || a == 0x4A) what = "  <- LT8912B DSI-to-HDMI?";
      Serial.printf("    0x%02X%s\n", a, what);
      found++;
    }
  }
  if (!found) Serial.println("    nothing -- check the DSI ribbon and anything on STEMMA QT");
}

static void stage(const char *msg) {
  Serial.println(msg);
}

static void solid(uint16_t c, const char *name) {
  fill_screen(c);
  hal_display_flush();
  Serial.printf("    screen should be %s\n", name);
  delay(1000);
}

static void orientation_chart() {
  fill_screen(BLACK);
  // 8 vertical color bars down the middle third.
  const uint16_t bars[8] = {WHITE, YELLOW, CYAN, GREEN, MAGENTA, RED, BLUE, BLACK};
  for (int i = 0; i < 8; i++) fill_rect(i * W / 8, H / 3, W / 8 + 1, H / 3, bars[i]);
  // Grayscale ramp under them.
  for (int x = 0; x < W; x++) {
    uint8_t v = (uint8_t)(x * 255 / (W - 1));
    fill_rect(x, 2 * H / 3 + 20, 1, 80, RGB565(v, v, v));
  }
  // 4 px white border: every edge pixel visible means the timings are right.
  fill_rect(0, 0, W, 4, WHITE);
  fill_rect(0, H - 4, W, 4, WHITE);
  fill_rect(0, 0, 4, H, WHITE);
  fill_rect(W - 4, 0, 4, H, WHITE);
  // Corner markers, in NATIVE (portrait) coordinates.
  const int s = 80;
  fill_rect(8, 8, s, s, RED);               // native top-left
  fill_rect(W - 8 - s, 8, s, s, GREEN);     // native top-right
  fill_rect(8, H - 8 - s, s, s, BLUE);      // native bottom-left
  fill_rect(W - 8 - s, H - 8 - s, s, s, YELLOW);  // native bottom-right
  hal_display_flush();
  Serial.println("    white border on all four edges, 8 color bars, gray ramp dark->light");
  Serial.println("    corners (native portrait): RED top-left, GREEN top-right,");
  Serial.println("    BLUE bottom-left, YELLOW bottom-right.");
  Serial.println("    PLEASE NOTE which corner is top-left when the display sits the way");
  Serial.println("    you want it (landscape) -- that sets the PPA rotation later.");
}

static void frame_rate_check() {
  const int frames = 60;
  uint32_t t0 = micros();
  for (int f = 0; f < frames; f++) {
    fill_screen(RGB565(f * 4, 0, 255 - f * 4));
    hal_display_flush();
  }
  uint32_t us = micros() - t0;
  Serial.printf("    %d full-screen fills+flushes: %.2f ms each (%.1f per second)\n",
                frames, us / 1000.0f / frames, frames * 1e6f / us);
  Serial.println("    (CPU fill speed, not panel refresh. Emulators draw a small frame");
  Serial.println("     and let the PPA scale it, so this is the worst case.)");
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.printf("\nRetro_Metro display self-test, library %s\n", RETRO_METRO_VERSION);
  Serial.printf("PSRAM: %u bytes free\n", (unsigned)ESP.getFreePsram());

  i2c_scan();

  stage("\n[2] Display bring-up...");
  uint32_t t_init = millis();
  if (!hal_display_init()) halt(hal_display_last_error());
  fb = hal_display_framebuffer();
  W = hal_display_width();
  H = hal_display_height();
  Serial.printf("    %s, %dx%d native, up in %lu ms\n", hal_display_name(), W, H,
                (unsigned long)(millis() - t_init));

  stage("\n[3] DSI built-in color bars (3 s)");
  Serial.println("    bars = DSI link + panel init are good. Black = check the LDO channel");
  Serial.println("    in board_config_metro_p4.h. Backlight dark = MCU didn't take REG_PWM.");
  hal_display_test_pattern(true);
  delay(3000);
  hal_display_test_pattern(false);

  stage("\n[4] Solid colors from the framebuffer");
  solid(RED, "RED");
  solid(GREEN, "GREEN");
  solid(BLUE, "BLUE");
  solid(WHITE, "WHITE");

  stage("\n[5] Orientation chart");
  orientation_chart();
  delay(4000);

  stage("\n[6] Frame-rate check");
  frame_rate_check();

  stage("\n[7] Touch");
#ifdef RM_BOARD_METRO_P4
  touch_ok = pd2_touch_begin();
  Serial.println(touch_ok ? "    GT911 found -- touch the screen to draw; BOOT button clears"
                          : "    GT911 did not answer at 0x5D; skipping touch");
#endif
  orientation_chart();
  pinMode(RM_BOOT_BTN, INPUT_PULLUP);
  Serial.println("\nAll display stages done.");
}

void loop() {
  if (digitalRead(RM_BOOT_BTN) == LOW) {
    orientation_chart();
    delay(300);
  }
#ifdef RM_BOARD_METRO_P4
  if (!touch_ok) return;
  uint16_t xs[5], ys[5];
  int n = pd2_touch_read(xs, ys, 5);
  if (n <= 0) {
    delay(10);
    return;
  }
  static const uint16_t colors[5] = {WHITE, RED, GREEN, CYAN, MAGENTA};
  for (int i = 0; i < n; i++) {
    fill_rect(xs[i] - 6, ys[i] - 6, 12, 12, colors[i]);
    hal_display_flush_rows(ys[i] >= 6 ? ys[i] - 6 : 0, ys[i] + 6);
    Serial.printf("touch %d: x=%u y=%u\n", i, xs[i], ys[i]);
  }
#else
  delay(10);
#endif
}
