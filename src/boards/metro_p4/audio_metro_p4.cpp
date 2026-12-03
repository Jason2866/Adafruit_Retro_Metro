// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// hal_audio_* for the Metro ESP32-P4: the MAX98357 stereo I2S amp breakout
// (#6513) on D2 (BCLK), D3 (LRC), D4 (DIN), fed from the audio ring.
//
// The amp has no registers: it plays as soon as clocks and data arrive. So
// this file is the transport only: ESP-IDF's I2S standard-mode driver (the
// prebuilt one in arduino-esp32, no sdkconfig changes) and one task.
//
// THE TASK. Pinned to core 0, away from the game loop on core 1. It pulls a
// block of mono samples from the ring, copies each into both stereo slots,
// and writes the block with i2s_channel_write(), which blocks until a DMA
// buffer is free: that is the pacing, no timer. The ring hands out silence
// when it's empty or paused, so the task always writes something and the
// clocks never stop.
//
// SIZES. One block = one DMA buffer = 256 frames, 8 ms at 32 kHz (the
// Arcade Machines transport's block size). Three DMA buffers: 24 ms queued
// in hardware, on top of the ring's 32 ms target. auto_clear: if the task
// ever falls behind, DMA sends zeros instead of replaying an old buffer
// (a buzz).
//
// STEREO, NOT MONO MODE. The cores make mono. Duplicating each sample into
// L and R here costs 256 copies per 8 ms and works the same on every IDF
// version; the driver's mono slot mode has differed between chips in which
// slot it fills. The MAX98357's SD_MODE default plays (L+R)/2 on one
// speaker, and the stereo breakout's two amps play L and R: the same signal
// either way.
//
// The Metro has one output: the MAX98357 amp.

#include "boards/board_config.h"
#ifdef RM_BOARD_METRO_P4

#include "hal/rm_hal_audio.h"
#include "audio/rm_audio_ring.h"

#include <stdio.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Above the USB host tasks (5, also on core 0): a pull is a few
// microseconds every 8 ms, and a late one is audible where a late USB
// report is not.
#ifndef RM_AUDIO_TASK_CORE
#define RM_AUDIO_TASK_CORE 0
#endif
#ifndef RM_AUDIO_TASK_PRIORITY
#define RM_AUDIO_TASK_PRIORITY 6
#endif

namespace {

const uint32_t BLOCK = 256;      // frames per pull and per DMA buffer
const uint32_t DMA_BUFFERS = 3;
const TickType_t WRITE_TIMEOUT = pdMS_TO_TICKS(100);  // > 3 blocks: only a stuck driver hits it

i2s_chan_handle_t s_tx = nullptr;
uint32_t s_rate = 0;
char s_err[64] = "not initialised";

int16_t s_mono[BLOCK];
int16_t s_stereo[BLOCK * 2];

volatile uint32_t s_blocks = 0, s_write_errors = 0, s_max_pull_us = 0;

void audio_task(void *) {
  for (;;) {
    int64_t t0 = esp_timer_get_time();
    rm_audio_ring_pull(s_mono, BLOCK);
    for (uint32_t i = 0; i < BLOCK; i++) s_stereo[2 * i] = s_stereo[2 * i + 1] = s_mono[i];
    uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
    if (us > s_max_pull_us) s_max_pull_us = us;

    size_t written = 0;
    size_t bytes = sizeof(s_stereo);
    esp_err_t err = i2s_channel_write(s_tx, s_stereo, bytes, &written, WRITE_TIMEOUT);
    if (err != ESP_OK || written != bytes) s_write_errors = s_write_errors + 1;
    s_blocks = s_blocks + 1;
  }
}

bool fail(const char *what, esp_err_t err) {
  snprintf(s_err, sizeof(s_err), "%s: %s", what, esp_err_to_name(err));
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

  uint32_t out_rate = sample_rate, dma_frames = BLOCK;

  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan.dma_desc_num = DMA_BUFFERS;
  chan.dma_frame_num = dma_frames;
  chan.auto_clear = true;
  esp_err_t err = i2s_new_channel(&chan, &s_tx, nullptr);
  if (err != ESP_OK) return fail("i2s_new_channel", err);

  i2s_std_config_t std = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(out_rate),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = I2S_GPIO_UNUSED,  // the MAX98357 makes its own clock from BCLK
      .bclk = (gpio_num_t)METRO_P4_I2S_BCLK,
      .ws = (gpio_num_t)METRO_P4_I2S_LRC,
      .dout = (gpio_num_t)METRO_P4_I2S_DIN,
      .din = I2S_GPIO_UNUSED,
      .invert_flags = {},
    },
  };
  err = i2s_channel_init_std_mode(s_tx, &std);
  if (err != ESP_OK) return fail("i2s_channel_init_std_mode", err);

  // The driver allocates the DMA buffers zeroed, so the clocks start on
  // silence.
  err = i2s_channel_enable(s_tx);
  if (err != ESP_OK) return fail("i2s_channel_enable", err);

  if (xTaskCreatePinnedToCore(audio_task, "rm_audio", 3072, nullptr, RM_AUDIO_TASK_PRIORITY, nullptr,
                              RM_AUDIO_TASK_CORE) != pdPASS) {
    i2s_channel_disable(s_tx);
    return fail("xTaskCreatePinnedToCore", ESP_ERR_NO_MEM);
  }
  s_rate = sample_rate;
  snprintf(s_err, sizeof(s_err), "ok: amp, %lu Hz", (unsigned long)sample_rate);
  return true;
}

const char *hal_audio_last_error(void) { return s_err; }

bool hal_audio_has_outputs(void) { return false; }

void hal_audio_set_outputs(bool speaker, bool hdmi) {
  (void)speaker;
  (void)hdmi;
}

void hal_audio_get_stats(hal_audio_stats_t *out) {
  out->running = s_rate != 0;
  out->sample_rate = s_rate;
  out->block = BLOCK;
  out->blocks = s_blocks;
  out->write_errors = s_write_errors;
  out->max_pull_us = s_max_pull_us;
}

#endif  // RM_BOARD_METRO_P4
