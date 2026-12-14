// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "boards/board_config.h"
#ifdef RM_BOARD_ESP32_P4_EV

// hal_audio_* for the Espressif ESP32-P4-Function-EV-Board:
// onboard ES8311 audio codec (I2C 0x18) + NS4150B speaker amplifier (GPIO53).

#include "hal/rm_hal_audio.h"
#include "audio/rm_audio_ring.h"
#include "boards/rm_i2c.h"

#include <stdio.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef RM_AUDIO_TASK_CORE
#define RM_AUDIO_TASK_CORE 0
#endif
#ifndef RM_AUDIO_TASK_PRIORITY
#define RM_AUDIO_TASK_PRIORITY 6
#endif

namespace {

const uint32_t BLOCK = 256;
const uint32_t DMA_BUFFERS = 3;
const TickType_t WRITE_TIMEOUT = pdMS_TO_TICKS(100);

i2s_chan_handle_t s_tx = nullptr;
i2c_master_dev_handle_t s_es8311 = nullptr;
uint32_t s_rate = 0;
char s_err[64] = "not initialised";

int16_t s_mono[BLOCK];
int16_t s_stereo[BLOCK * 2];

volatile uint32_t s_blocks = 0, s_write_errors = 0, s_max_pull_us = 0;

bool es8311_write(uint8_t reg, uint8_t val) {
  if (!s_es8311) return false;
  uint8_t buf[2] = {reg, val};
  return i2c_master_transmit(s_es8311, buf, sizeof(buf), 20) == ESP_OK;
}

// Configure ES8311 as I2S slave DAC fed by MCLK = 256 * sample_rate.
bool es8311_init_dac(void) {
  i2c_master_bus_handle_t bus = rm_i2c_bus(EV_P4_I2C_SDA, EV_P4_I2C_SCL);
  if (!bus) return false;
  if (!s_es8311) {
    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = EV_P4_ES8311_ADDR;
    dev_cfg.scl_speed_hz = 100000;
    if (i2c_master_bus_add_device(bus, &dev_cfg, &s_es8311) != ESP_OK) {
      s_es8311 = nullptr;
      return false;
    }
  }

  if (!es8311_write(0x00, 0x1F)) return false;  // soft reset
  vTaskDelay(pdMS_TO_TICKS(20));
  if (!es8311_write(0x00, 0x00)) return false;
  if (!es8311_write(0x00, 0x80)) return false;  // power on CSM

  // Clocking: MCLK from pin, 256*Fs -> single-speed BCLK/LRCK slave.
  const struct {
    uint8_t reg;
    uint8_t val;
  } seq[] = {
      {0x01, 0x3F},  // enable all clocks
      {0x02, 0x00},  // MCLK/1 pre-div, mult=1
      {0x03, 0x10},  // single-speed ADC/DAC OSR
      {0x04, 0x10},  // DAC OSR
      {0x05, 0x00},  // ADC/DAC clock div = 1
      {0x06, 0x03},  // BCLK div
      {0x07, 0x00},  // LRCK div H
      {0x08, 0xFF},  // LRCK div L (256 * Fs)
      {0x09, 0x0C},  // SDP IN: 16-bit Philips I2S
      {0x0A, 0x0C},  // SDP OUT: 16-bit Philips I2S
      {0x0D, 0x01},  // power up analog reference
      {0x0E, 0x02},  // power up analog bias
      {0x12, 0x00},  // power up DAC
      {0x13, 0x10},  // enable output to HP/SPK driver
      {0x1C, 0x6A},  // DAC EQ / DC offset
      {0x37, 0x08},  // DAC ramp rate
      {0x31, 0x00},  // unmute DAC
      {0x32, 0xBF},  // DAC volume (~0 dB)
  };
  for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
    if (!es8311_write(seq[i].reg, seq[i].val)) return false;
  }
  return true;
}

void audio_task(void *) {
  for (;;) {
    int64_t t0 = esp_timer_get_time();
    rm_audio_ring_pull(s_mono, BLOCK);
    for (uint32_t i = 0; i < BLOCK; i++) {
      s_stereo[2 * i] = s_stereo[2 * i + 1] = s_mono[i];
    }
    uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
    if (us > s_max_pull_us) s_max_pull_us = us;

    size_t written = 0;
    esp_err_t err = i2s_channel_write(s_tx, s_stereo, sizeof(s_stereo), &written, WRITE_TIMEOUT);
    if (err != ESP_OK || written != sizeof(s_stereo)) s_write_errors = s_write_errors + 1;
    s_blocks = s_blocks + 1;
  }
}

bool fail(const char *what, esp_err_t err) {
  if (err == ESP_OK) snprintf(s_err, sizeof(s_err), "%s", what);
  else snprintf(s_err, sizeof(s_err), "%s: %s", what, esp_err_to_name(err));
  if (s_tx) {
    i2s_del_channel(s_tx);
    s_tx = nullptr;
  }
  return false;
}

}  // namespace

bool hal_audio_init(uint32_t sample_rate) {
  if (s_rate) {
    if (sample_rate == s_rate) return true;
    snprintf(s_err, sizeof(s_err), "already running at %lu Hz", (unsigned long)s_rate);
    return false;
  }

  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan.dma_desc_num = DMA_BUFFERS;
  chan.dma_frame_num = BLOCK;
  chan.auto_clear = true;
  esp_err_t err = i2s_new_channel(&chan, &s_tx, nullptr);
  if (err != ESP_OK) return fail("i2s_new_channel", err);

  i2s_std_config_t std = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg =
          {
              .mclk = (gpio_num_t)EV_P4_I2S_MCLK,
              .bclk = (gpio_num_t)EV_P4_I2S_BCLK,
              .ws = (gpio_num_t)EV_P4_I2S_LRC,
              .dout = (gpio_num_t)EV_P4_I2S_DOUT,
              .din = I2S_GPIO_UNUSED,
              .invert_flags = {},
          },
  };
  std.clk_cfg.clk_src = I2S_CLK_SRC_APLL;
  std.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  err = i2s_channel_init_std_mode(s_tx, &std);
  if (err != ESP_OK) return fail("i2s_channel_init_std_mode", err);

  // Start I2S clocks before configuring ES8311 (the codec needs MCLK running).
  err = i2s_channel_enable(s_tx);
  if (err != ESP_OK) return fail("i2s_channel_enable", err);

  if (!es8311_init_dac()) {
    i2s_channel_disable(s_tx);
    return fail("ES8311 I2C init failed (0x18)", ESP_OK);
  }

  gpio_config_t pa_cfg = {};
  pa_cfg.pin_bit_mask = 1ULL << EV_P4_PA_CTRL;
  pa_cfg.mode = GPIO_MODE_OUTPUT;
  gpio_config(&pa_cfg);
  gpio_set_level((gpio_num_t)EV_P4_PA_CTRL, 1);

  if (xTaskCreatePinnedToCore(audio_task, "rm_audio", 3072, nullptr, RM_AUDIO_TASK_PRIORITY, nullptr,
                              RM_AUDIO_TASK_CORE) != pdPASS) {
    i2s_channel_disable(s_tx);
    return fail("xTaskCreatePinnedToCore", ESP_ERR_NO_MEM);
  }
  s_rate = sample_rate;
  snprintf(s_err, sizeof(s_err), "ok: ES8311, %lu Hz", (unsigned long)sample_rate);
  return true;
}

const char *hal_audio_last_error(void) { return s_err; }
void hal_audio_get_stats(hal_audio_stats_t *out) {
  out->running = s_rate != 0;
  out->sample_rate = s_rate;
  out->block = BLOCK;
  out->blocks = s_blocks;
  out->write_errors = s_write_errors;
  out->max_pull_us = s_max_pull_us;
}

#endif  // RM_BOARD_ESP32_P4_EV
