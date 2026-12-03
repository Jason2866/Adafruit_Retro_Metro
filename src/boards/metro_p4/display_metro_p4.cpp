// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// hal_display_* for the Metro ESP32-P4: MIPI-DSI through ESP-IDF's esp_lcd,
// using only what arduino-esp32's prebuilt libraries already contain (no
// sdkconfig changes, no IDF components).
//
// Two things can be on the DSI connector:
//   * a Pi Touch Display 2 (5" or 7"), 720x1280 portrait, mounted turned:
//     the blits rotate everything (hal_display_rotated());
//   * the LT8912B DSI-to-DVI adapter (#6539) to an HDMI monitor, driven at
//     1280x720 60 Hz: already landscape. Its registers are programmed by
//     Adafruit's LT8912B library (the bridge class only).
//
// Bring-up order (each step fails with its own message):
//   1. Wire on the shared I2C bus; the Pi display's MCU (0x45), else the
//      LT8912B (0x48)
//   2. Power the MIPI D-PHY from the P4's on-chip LDO
//   3. DSI bus (2 lanes) [+ DBI command channel for the Pi display]
//   4. Pi display: panel init over DBI (reset pulse, ILI9881C tables,
//      sleep-out, on)
//   5. DPI video panel: framebuffer in PSRAM, video stream starts
//      [LT8912B: its timing and HDMI output programmed in between]
//   6. Backlight on (Pi display; HDMI has none)

#include "boards/board_config.h"
#ifdef RM_BOARD_METRO_P4

#include "hal/rm_hal_display.h"
#include "boards/metro_p4/pi_display2/pi_display2.h"

#include <Adafruit_LT8912B.h>
#include <Arduino.h>
#include <Wire.h>

#include "esp_cache.h"
#include "esp_idf_version.h"
#include "esp_ldo_regulator.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

// Pixel clock. The DPI clock is divided down from PLL_F240M, so the kernel's
// 83.33 MHz is not reachable exactly; 240/3 = 80 MHz gives ~57.6 Hz on the
// 7" timings and ~56.5 Hz on the 5".
#define DPI_CLOCK_MHZ 80.0f

// Per-lane bit rate: 1000 Mbps, as Adafruit's CircuitPython driver uses.
// 80 MHz x 16 bpp / 2 lanes = 640 Mbps per lane (5"); x 24 bpp = 960 (7").
#define DSI_LANE_MBPS 1000.0f

static esp_ldo_channel_handle_t s_phy_ldo = NULL;
static esp_lcd_dsi_bus_handle_t s_bus = NULL;
static esp_lcd_panel_io_handle_t s_io = NULL;
static esp_lcd_panel_handle_t s_panel = NULL;
static uint16_t *s_fb = NULL;    // on screen
static uint16_t *s_back = NULL;  // the other framebuffer
static SemaphoreHandle_t s_refreshed = NULL;  // given at the end of each frame scanned out

// The end of each frame the panel scans out (an ISR).
static bool IRAM_ATTR on_refresh_done(esp_lcd_panel_handle_t, esp_lcd_dpi_panel_event_data_t *, void *) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(s_refreshed, &woken);
  return woken == pdTRUE;
}
static uint16_t s_w = 0, s_h = 0;
static pd2_model_t s_model = PD2_NONE;
static bool s_hdmi = false;
static uint8_t s_bpp = 2;  // framebuffer bytes a pixel: 2 (RGB565), 3 on HDMI (RGB888)
static Adafruit_LT8912B *s_bridge = NULL;
static char s_err[128] = "not initialised";

// HDMI through the LT8912B: 1280x720 at 60 Hz (CEA-861, VIC 4). The bridge
// takes 24-bit pixels only; 74.25 MHz x 24 = 1782 Mb/s fits two lanes at
// 960 (the rate Adafruit's examples use; 1080p would need four lanes).
// Found on hardware (DEVNOTES #63):
//   * the framebuffers must be RGB888 too (2.8 MB each): RGB565 widened by
//     the DSI bridge on the way out showed a gray or blue screen;
//   * the link must stay in high-speed mode (disable_lp), with the DPI
//     clock from PLL_F160M, as Adafruit's driver has it: without them the
//     picture came out in repeating diagonal bands.
#define HDMI_LANE_MBPS 960.0f
static LT8912B_Timing hdmi_timing() {
  LT8912B_Timing t;
  t.width = 1280;
  t.height = 720;
  t.hFrontPorch = 110;
  t.hSync = 40;
  t.hBackPorch = 220;
  t.vFrontPorch = 5;
  t.vSync = 5;
  t.vBackPorch = 20;
  t.pixelClockMHz = 74.25f;
  t.hSyncPositive = true;
  t.vSyncPositive = true;
  t.vic = 4;
  t.aspectRatio = 2;  // 16:9
  return t;
}

static bool fail(const char *what, esp_err_t err) {
  if (err == ESP_OK) snprintf(s_err, sizeof(s_err), "%s", what);
  else snprintf(s_err, sizeof(s_err), "%s: %s", what, esp_err_to_name(err));
  return false;
}

bool hal_display_init(void) {
  if (s_panel) return true;

  // 1. Find the display on the shared bus.
  Wire.begin(METRO_P4_I2C_SDA, METRO_P4_I2C_SCL, 100000);
  uint8_t raw_id = 0;
  s_model = pd2_detect(&raw_id);
  if (s_model == PD2_UNSUPPORTED) {
    snprintf(s_err, sizeof(s_err), "display MCU ID 0x%02X: size not supported", raw_id);
    return false;
  }
  pd2_timing_t hdmi_t = {};
  const pd2_timing_t *t = &hdmi_t;
  if (s_model == PD2_NONE) {  // no Pi display: the HDMI adapter?
    Wire.beginTransmission(LT8912B_I2C_MAIN);
    if (Wire.endTransmission() != 0) {
      return fail("no display: neither a Pi Touch Display 2 (I2C 0x45) nor an LT8912B HDMI adapter (0x48) "
                  "answered (ribbon seated? both ends, contacts the right way?)",
                  ESP_OK);
    }
    s_bridge = new Adafruit_LT8912B();
    // GPIO20 is the adapter's reset pin, though on the Metro it doesn't
    // reach it (hdmi_selftest): the bridge works unreset.
    if (!s_bridge->begin(METRO_P4_DSI_RESET, &Wire)) return fail("LT8912B: not all of 0x48-0x4A answered", ESP_OK);
    s_hdmi = true;
    LT8912B_Timing ht = hdmi_timing();
    hdmi_t.h_active = ht.width;
    hdmi_t.v_active = ht.height;
    hdmi_t.h_front = ht.hFrontPorch;
    hdmi_t.h_sync = ht.hSync;
    hdmi_t.h_back = ht.hBackPorch;
    hdmi_t.v_front = ht.vFrontPorch;
    hdmi_t.v_sync = ht.vSync;
    hdmi_t.v_back = ht.vBackPorch;
  } else {
    t = pd2_timing(s_model);
    pd2_power_off();
    pd2_set_backlight(0);
  }

  // 2. D-PHY power.
  esp_ldo_channel_config_t ldo_cfg = {};
  ldo_cfg.chan_id = METRO_P4_DSI_PHY_LDO_CHAN;
  ldo_cfg.voltage_mv = METRO_P4_DSI_PHY_LDO_VOLTAGE_MV;
  esp_err_t err = esp_ldo_acquire_channel(&ldo_cfg, &s_phy_ldo);
  if (err != ESP_OK) return fail("D-PHY LDO", err);

  // 3. DSI bus + command channel. v1 (pre-3.0) silicon needs the legacy
  // PLL_F20M PHY reference; v3+ defaults to XTAL.
  esp_lcd_dsi_bus_config_t bus_cfg = {};
  bus_cfg.bus_id = 0;
  bus_cfg.num_data_lanes = METRO_P4_DSI_LANES;
#if CONFIG_ESP32P4_SELECTS_REV_LESS_V3
  bus_cfg.phy_clk_src = MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT_LEGACY;
#else
  bus_cfg.phy_clk_src = MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT;
#endif
  bus_cfg.lane_bit_rate_mbps = s_hdmi ? HDMI_LANE_MBPS : DSI_LANE_MBPS;
  err = esp_lcd_new_dsi_bus(&bus_cfg, &s_bus);
  if (err != ESP_OK) return fail("DSI bus", err);

  if (!s_hdmi) {
  esp_lcd_dbi_io_config_t dbi_cfg = {};
  dbi_cfg.virtual_channel = 0;
  dbi_cfg.lcd_cmd_bits = 8;
  dbi_cfg.lcd_param_bits = 8;
  err = esp_lcd_new_panel_io_dbi(s_bus, &dbi_cfg, &s_io);
  if (err != ESP_OK) return fail("DBI command channel", err);

  // 4. Panel registers, before any video is sent.
  if (!pd2_panel_init(s_model, s_io)) {
    return fail("ILI9881C init over DBI failed (panel did not ACK commands)", ESP_OK);
  }
  }  // Pi display

  // 5. Video. On a Pi display the framebuffer is RGB565 and so is the wire,
  // the 7" included (DEVNOTES #64; CircuitPython's 24-bit 7" used a 24-bit
  // framebuffer, which costs 1.9 MB here). The ILI9881C takes the format
  // from each DSI packet's data type, so no COLMOD command is needed.
  // HDMI is RGB888 throughout.
  esp_lcd_dpi_panel_config_t dpi_cfg = {};
  dpi_cfg.virtual_channel = 0;
  dpi_cfg.dpi_clk_src = s_hdmi ? MIPI_DSI_DPI_CLK_SRC_PLL_F160M : MIPI_DSI_DPI_CLK_SRC_DEFAULT;
  dpi_cfg.dpi_clock_freq_mhz = s_hdmi ? hdmi_timing().pixelClockMHz : DPI_CLOCK_MHZ;
  dpi_cfg.flags.disable_lp = s_hdmi;
  s_bpp = s_hdmi ? 3 : 2;
  dpi_cfg.in_color_format = s_hdmi ? LCD_COLOR_FMT_RGB888 : LCD_COLOR_FMT_RGB565;
  // An RGB565 framebuffer widened to RGB888 by the DSI bridge shows solid
  // blue on this chip (the 7" and the LT8912B alike, DEVNOTES #63-#64).
  dpi_cfg.out_color_format = s_hdmi ? LCD_COLOR_FMT_RGB888 : LCD_COLOR_FMT_RGB565;
  dpi_cfg.num_fbs = 2;  // double buffered: hal_display_back_buffer(), hal_display_swap()
  dpi_cfg.video_timing.h_size = t->h_active;
  dpi_cfg.video_timing.v_size = t->v_active;
  dpi_cfg.video_timing.hsync_pulse_width = t->h_sync;
  dpi_cfg.video_timing.hsync_back_porch = t->h_back;
  dpi_cfg.video_timing.hsync_front_porch = t->h_front;
  dpi_cfg.video_timing.vsync_pulse_width = t->v_sync;
  dpi_cfg.video_timing.vsync_back_porch = t->v_back;
  dpi_cfg.video_timing.vsync_front_porch = t->v_front;
#if ESP_IDF_VERSION_MAJOR < 6
  dpi_cfg.flags.use_dma2d = 1;
#endif
  err = esp_lcd_new_panel_dpi(s_bus, &dpi_cfg, &s_panel);
  if (err != ESP_OK) return fail("DPI panel", err);
#if ESP_IDF_VERSION_MAJOR >= 6  // the flag became a call
  err = esp_lcd_dpi_panel_enable_dma2d(s_panel);
  if (err != ESP_OK) return fail("DPI panel DMA2D", err);
#endif
  // The bridge learns the timing before the video starts (Adafruit's order).
  if (s_hdmi && !s_bridge->configure(hdmi_timing(), METRO_P4_DSI_LANES))
    return fail("LT8912B: timing and HDMI setup over I2C failed", ESP_OK);
  err = esp_lcd_panel_init(s_panel);
  if (err != ESP_OK) return fail("DPI panel start", err);

  void *fb0 = NULL, *fb1 = NULL;
  err = esp_lcd_dpi_panel_get_frame_buffer(s_panel, 2, &fb0, &fb1);
  if (err != ESP_OK || !fb0 || !fb1) return fail("framebuffers", err);
  s_fb = (uint16_t *)fb0;  // the driver scans out the first until told otherwise
  s_back = (uint16_t *)fb1;
  s_w = t->h_active;
  s_h = t->v_active;
  memset(s_back, 0, (size_t)s_w * s_h * s_bpp);
  esp_cache_msync(s_back, (size_t)s_w * s_h * s_bpp, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
  memset(s_fb, 0, (size_t)s_w * s_h * s_bpp);
  hal_display_flush();
  s_refreshed = xSemaphoreCreateBinary();
  if (!s_refreshed) return fail("semaphore", ESP_ERR_NO_MEM);
  esp_lcd_dpi_panel_event_callbacks_t cbs = {};
  cbs.on_refresh_done = on_refresh_done;
  err = esp_lcd_dpi_panel_register_event_callbacks(s_panel, &cbs, NULL);
  if (err != ESP_OK) return fail("refresh callback", err);

  // 6. Light (the Pi display's; an HDMI monitor has its own).
  if (!s_hdmi) pd2_set_backlight(31);
  snprintf(s_err, sizeof(s_err), "ok");
  return true;
}

const char *hal_display_last_error(void) { return s_err; }
const char *hal_display_name(void) { return s_hdmi ? "HDMI 1280x720 (LT8912B)" : pd2_model_name(s_model); }
bool hal_display_rotated(void) { return !s_hdmi; }
uint8_t hal_display_bytes_per_pixel(void) { return s_bpp; }
bool hal_display_hdmi_audio_enable(void) { return s_hdmi && s_bridge && s_bridge->enableAudio(true); }
uint16_t hal_display_width(void) { return s_w; }
uint16_t hal_display_height(void) { return s_h; }
uint16_t *hal_display_framebuffer(void) { return s_fb; }

void hal_display_flush_rows(uint16_t y0, uint16_t y1) {
  if (!s_fb || y0 >= y1) return;
  if (y1 > s_h) y1 = s_h;
  // Write the CPU cache back to PSRAM so the DPI DMA reads what we drew.
  // Rounded out to whole cache lines; UNALIGNED tells the driver that is
  // fine for a framebuffer that nobody else shares.
  esp_cache_msync((uint8_t *)s_fb + (size_t)y0 * s_w * s_bpp, (size_t)(y1 - y0) * s_w * s_bpp,
                  ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

void hal_display_flush(void) { hal_display_flush_rows(0, s_h); }

uint16_t *hal_display_back_buffer(void) { return s_back; }

void hal_display_flush_back_rows(uint16_t y0, uint16_t y1) {
  if (!s_back || y0 >= y1) return;
  if (y1 > s_h) y1 = s_h;
  esp_cache_msync((uint8_t *)s_back + (size_t)y0 * s_w * s_bpp, (size_t)(y1 - y0) * s_w * s_bpp,
                  ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

static bool s_switching = false;  // a switch asked for; the old front may still be scanned out

void hal_display_swap_begin(void) {
  if (!s_panel) return;
  hal_display_back_ready();  // one switch at a time
  // Handing the driver one of its own framebuffers switches the scan-out to
  // it at the next frame, without a copy. The end of the frame after the
  // request means the old one is out of use (hal_display_back_ready()).
  xSemaphoreTake(s_refreshed, 0);  // a stale end-of-frame from before the request
  esp_lcd_panel_draw_bitmap(s_panel, 0, 0, s_w, s_h, s_back);
  uint16_t *old = s_fb;
  s_fb = s_back;
  s_back = old;
  s_switching = true;
}

void hal_display_back_ready(void) {
  if (!s_switching) return;
  xSemaphoreTake(s_refreshed, pdMS_TO_TICKS(50));
  s_switching = false;
}

void hal_display_swap(void) {
  hal_display_swap_begin();
  hal_display_back_ready();
}

void hal_display_set_backlight(uint8_t percent) {
  if (percent > 100) percent = 100;
  if (s_hdmi) return;  // the monitor's own (and GPIO19 is HPD_N there: never drive it)
  pd2_set_backlight((uint8_t)((percent * 31 + 50) / 100));
}

void hal_display_test_pattern(bool on) {
  if (!s_panel) return;
  esp_lcd_dpi_panel_set_pattern(s_panel, on ? MIPI_DSI_PATTERN_BAR_HORIZONTAL : MIPI_DSI_PATTERN_NONE);
}

#endif  // RM_BOARD_METRO_P4
