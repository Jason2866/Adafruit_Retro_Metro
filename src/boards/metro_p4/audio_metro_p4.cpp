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
// HDMI AUDIO (DEVNOTES #66). With the LT8912B adapter as the display, the
// same I2S signals also go out on A0 (BCK), A1 (LRC), A2 (DIN) to the
// adapter's I2S header, routed through the GPIO matrix, so the amp and the
// monitor play together. The bridge takes only 48 kHz stereo in 32-bit
// slots, so on HDMI the task resamples each block from the games' rate to
// 48 kHz (linear interpolation, an exact rational step: 256 in, 384 out at
// 32 kHz) and sends 32-bit slots on both pin sets; the MAX98357 takes that
// as well, once clocked from the audio PLL (the crystal's fractional
// divider left it silent). Other displays keep 16-bit slots at the games'
// rate from the default clock, unchanged.
//
// CHOOSING THE OUTPUT ("Sound output" setting). On HDMI either pin set can
// be silenced: its data pin is taken off the I2S controller and held low,
// while its clocks keep running, so the amp neither pops nor shuts down.

#include "boards/board_config.h"
#ifdef RM_BOARD_METRO_P4

#include "hal/rm_hal_audio.h"
#include "audio/rm_audio_ring.h"
#include "hal/rm_hal_display.h"

#include <stdio.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_heap_caps.h"
#include "esp_rom_gpio.h"
#if __has_include("hal/i2s_periph.h")
#include "hal/i2s_periph.h"  // ESP-IDF 6 (arduino-esp32 4.x)
#else
#include "soc/i2s_periph.h"  // ESP-IDF 5
#endif
#include "soc/gpio_sig_map.h"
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

// HDMI: 48 kHz, 32-bit slots, resampled from s_rate.
const uint32_t HDMI_RATE = 48000;
const uint32_t MAX_DMA_FRAMES = 4092 / 8;  // a DMA buffer is at most 4092 bytes
bool s_hdmi = false;
int32_t *s_wide = nullptr;  // stereo out, sized for one block's output
uint32_t s_wide_frames = 0;
uint32_t s_idx = 0, s_acc = 0;  // next input sample; its fraction, in 1/HDMI_RATE
int16_t s_prev = 0;             // the last block's last sample (input -1)
uint32_t s_in_rate = 0;         // the games' rate, set before the task starts
uint32_t s_data_sig = 0;        // the controller's data-out signal, for the HDMI case
bool s_speaker_on = true, s_hdmi_on = true;

// One block of s_mono at s_rate to s_wide at HDMI_RATE. Returns the frames
// written. Output k sits between inputs idx-1 and idx, acc/HDMI_RATE of the
// way: an exact step, so no drift against the ring.
uint32_t resample_block(void) {
  uint32_t n = 0, idx = s_idx, acc = s_acc;
  while (idx < BLOCK && n < s_wide_frames) {
    int32_t a = idx ? s_mono[idx - 1] : s_prev, b = s_mono[idx];
    int32_t v = a + (int32_t)((int64_t)(b - a) * acc / HDMI_RATE);
    s_wide[2 * n] = s_wide[2 * n + 1] = v << 16;
    n++;
    acc += s_in_rate;
    while (acc >= HDMI_RATE) {
      acc -= HDMI_RATE;
      idx++;
    }
  }
  s_idx = idx - BLOCK;
  s_acc = acc;
  s_prev = s_mono[BLOCK - 1];
  return n;
}

// Sends an output signal of the I2S controller to one more pin too.
void mirror_pin(int pin, uint32_t signal) {
  esp_rom_gpio_pad_select_gpio(pin);
  gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);  // resets the pin to plain GPIO out...
  esp_rom_gpio_connect_out_signal(pin, signal, false, false);  // ...so connect after
}

// A data pin on the I2S controller, or held low (silence).
void route_data(int pin, bool on) {
  if (on) {
    esp_rom_gpio_connect_out_signal(pin, s_data_sig, false, false);
  } else {
    gpio_set_level((gpio_num_t)pin, 0);
    esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);
  }
}

volatile uint32_t s_blocks = 0, s_write_errors = 0, s_max_pull_us = 0;

void audio_task(void *) {
  for (;;) {
    int64_t t0 = esp_timer_get_time();
    rm_audio_ring_pull(s_mono, BLOCK);
    const void *out = s_stereo;
    size_t bytes = sizeof(s_stereo);
    if (s_hdmi) {
      out = s_wide;
      bytes = resample_block() * 2 * sizeof(int32_t);
    } else {
      for (uint32_t i = 0; i < BLOCK; i++) s_stereo[2 * i] = s_stereo[2 * i + 1] = s_mono[i];
    }
    uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
    if (us > s_max_pull_us) s_max_pull_us = us;

    size_t written = 0;
    esp_err_t err = i2s_channel_write(s_tx, out, bytes, &written, WRITE_TIMEOUT);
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

  // HDMI audio if the adapter is the display and its bridge took the
  // command; otherwise the amp alone, as before.
  s_hdmi = sample_rate <= HDMI_RATE && hal_display_hdmi_audio_enable();
  uint32_t out_rate = sample_rate, dma_frames = BLOCK;
  if (s_hdmi) {
    out_rate = HDMI_RATE;
    s_wide_frames = (BLOCK * HDMI_RATE + sample_rate - 1) / sample_rate + 1;
    s_wide = (int32_t *)heap_caps_malloc(s_wide_frames * 2 * sizeof(int32_t), MALLOC_CAP_INTERNAL);
    if (!s_wide) return fail("HDMI audio buffer", ESP_ERR_NO_MEM);
    dma_frames = s_wide_frames - 1 < MAX_DMA_FRAMES ? s_wide_frames - 1 : MAX_DMA_FRAMES;
  }

  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan.dma_desc_num = DMA_BUFFERS;
  chan.dma_frame_num = dma_frames;
  chan.auto_clear = true;
  esp_err_t err = i2s_new_channel(&chan, &s_tx, nullptr);
  if (err != ESP_OK) return fail("i2s_new_channel", err);

  i2s_std_config_t std = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(out_rate),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(s_hdmi ? I2S_DATA_BIT_WIDTH_32BIT : I2S_DATA_BIT_WIDTH_16BIT,
                                                    I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = I2S_GPIO_UNUSED,  // the MAX98357 makes its own clock from BCLK
      .bclk = (gpio_num_t)METRO_P4_I2S_BCLK,
      .ws = (gpio_num_t)METRO_P4_I2S_LRC,
      .dout = (gpio_num_t)METRO_P4_I2S_DIN,
      .din = I2S_GPIO_UNUSED,
      .invert_flags = {},
    },
  };
  // HDMI: clocked from the audio PLL. From the default source (the 40 MHz
  // crystal through a fractional divider) the bridge played but the
  // MAX98357 stayed silent at 48 kHz in 32-bit slots (DEVNOTES #66).
  if (s_hdmi) std.clk_cfg.clk_src = I2S_CLK_SRC_APLL;
  err = i2s_channel_init_std_mode(s_tx, &std);
  if (err != ESP_OK) return fail("i2s_channel_init_std_mode", err);

  if (s_hdmi) {
    i2s_chan_info_t info = {};
    err = i2s_channel_get_info(s_tx, &info);
    if (err != ESP_OK) return fail("i2s_channel_get_info", err);
    const i2s_signal_conn_t &sig = i2s_periph_signal[info.id];
    s_data_sig = sig.data_out_sig;
    mirror_pin(METRO_P4_HDMI_I2S_BCLK, sig.m_tx_bck_sig);
    mirror_pin(METRO_P4_HDMI_I2S_LRC, sig.m_tx_ws_sig);
    mirror_pin(METRO_P4_HDMI_I2S_DIN, sig.data_out_sig);
    route_data(METRO_P4_I2S_DIN, s_speaker_on);
    route_data(METRO_P4_HDMI_I2S_DIN, s_hdmi_on);
  }

  // The driver allocates the DMA buffers zeroed, so the clocks start on
  // silence.
  err = i2s_channel_enable(s_tx);
  if (err != ESP_OK) return fail("i2s_channel_enable", err);

  s_in_rate = sample_rate;
  if (xTaskCreatePinnedToCore(audio_task, "rm_audio", 3072, nullptr, RM_AUDIO_TASK_PRIORITY, nullptr,
                              RM_AUDIO_TASK_CORE) != pdPASS) {
    i2s_channel_disable(s_tx);
    return fail("xTaskCreatePinnedToCore", ESP_ERR_NO_MEM);
  }
  s_rate = sample_rate;
  if (s_hdmi) snprintf(s_err, sizeof(s_err), "ok: amp and HDMI, %lu Hz resampled to 48 kHz", (unsigned long)sample_rate);
  else snprintf(s_err, sizeof(s_err), "ok: amp, %lu Hz", (unsigned long)sample_rate);
  return true;
}

const char *hal_audio_last_error(void) { return s_err; }

bool hal_audio_has_outputs(void) { return s_hdmi; }

void hal_audio_set_outputs(bool speaker, bool hdmi) {
  if (!s_hdmi) return;  // the amp alone: always on
  if (speaker != s_speaker_on) route_data(METRO_P4_I2S_DIN, speaker);
  if (hdmi != s_hdmi_on) route_data(METRO_P4_HDMI_I2S_DIN, hdmi);
  s_speaker_on = speaker;
  s_hdmi_on = hdmi;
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
