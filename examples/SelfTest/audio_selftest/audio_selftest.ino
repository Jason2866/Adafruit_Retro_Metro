// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro audio self-test: the audio ring and the I2S task on a MAX98357
// amp, the same path a game's sound takes.
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and
// JTAG", PSRAM Enabled. Open Serial Monitor at 115200.
//
// Wiring (MAX98357 stereo breakout #6513, or the mono #3006):
//   BCLK -> D2   LRC -> D3   DIN -> D4   Vin -> 5V   GND -> GND
//
// This sketch stands in for a game: every 1/60 s it pushes one frame of
// samples (533 or 534 at 32 kHz) into the ring, and the I2S task on core 0
// pulls them out. It plays, over and over:
//   1. 440 Hz (A4) sine, 3 s
//   2. a sweep from 100 Hz to 4 kHz, 3 s
//   3. pause, 2 s: silence, and the ring takes nothing
//   4. 440 Hz at 70 %, 40 % and 10 % volume, 1 s each
//
// Once a second it prints:
//   rate      the I2S clock's real sample rate, from the blocks written, since
//             the start. 32000 is perfect; the ring absorbs about +-0.5 %.
//   depth     samples queued now, and the lowest the I2S task saw (target 1024)
//   under/over  samples the I2S task wanted that weren't there / dropped
//             because the ring was full. Both should stay 0.
//   drop/rep  the ring's clock correction. Over a long run, (rep - drop) per
//             second matches (rate - 32000): the frame clock against the
//             audio clock.
//   pull      the I2S task's longest pull, microseconds (it has 8000)
//   errors    I2S writes that failed or timed out. Should stay 0.
//
// What you should hear: a clean tone, a smooth sweep, silence with no pop
// before or after, and three quieter tones. Clicks or crackle with "under"
// still 0 point at wiring or power; with "under" climbing, at the task.

#include <Retro_Metro.h>
#include "audio/rm_audio_ring.h"
#include "game/rm_game.h"
#include "hal/rm_hal_audio.h"

#include <math.h>
#include "esp_timer.h"

static const uint32_t RATE = RM_GAME_SAMPLE_RATE;  // 32000
static const uint32_t FPS = 60;
static const float TWO_PI_F = 6.28318531f;

struct Step {
  const char *name;
  uint32_t ms;
  int kind;     // 0 tone, 1 sweep, 2 pause
  int percent;  // volume
};
static const Step STEPS[] = {
  {"440 Hz sine", 3000, 0, 100},
  {"sweep 100 Hz -> 4 kHz", 3000, 1, 100},
  {"pause (silence)", 2000, 2, 100},
  {"440 Hz at 70 %", 1000, 0, 70},
  {"440 Hz at 40 %", 1000, 0, 40},
  {"440 Hz at 10 %", 1000, 0, 10},
};
static const int STEP_COUNT = sizeof(STEPS) / sizeof(STEPS[0]);

static int s_step = -1;
static uint32_t s_step_frames = 0, s_step_len = 0;
static float s_phase = 0;
static uint32_t s_frac = 0;  // sample remainder, so frames average RATE / FPS exactly
static int64_t s_start_us, s_clock_us, s_last_print_us;
static uint64_t s_frames = 0;  // since s_clock_us
static hal_audio_stats_t s_start_stats;

static void begin_step(int i) {
  const Step &st = STEPS[i];
  s_step = i;
  s_step_frames = 0;
  s_step_len = st.ms * FPS / 1000;
  Serial.printf("-- %s\n", st.name);
  if (st.kind == 2) {
    rm_audio_ring_pause();
  } else {
    rm_audio_ring_set_volume(rm_audio_ring_volume_for_percent(st.percent));
    if (i == 0 || STEPS[i - 1].kind == 2) rm_audio_ring_restart();  // after a pause, as a game resumes
  }
}

// One frame of the current step.
static void push_frame() {
  static int16_t buf[RATE / FPS + 1];
  s_frac += RATE;
  uint32_t n = s_frac / FPS;
  s_frac -= n * FPS;

  const Step &st = STEPS[s_step];
  if (st.kind == 2) return;  // paused: a paused game pushes nothing
  for (uint32_t i = 0; i < n; i++) {
    float hz = 440.0f;
    if (st.kind == 1) {  // exponential, so each octave takes the same time
      float t = (s_step_frames + (float)i / n) / s_step_len;
      hz = 100.0f * powf(40.0f, t);
    }
    buf[i] = (int16_t)(sinf(s_phase) * 12000.0f);  // about -8.7 dBFS, room for the amp
    s_phase += TWO_PI_F * hz / RATE;
    if (s_phase >= TWO_PI_F) s_phase -= TWO_PI_F;
  }
  rm_audio_ring_push(buf, n);
}

static void print_stats(int64_t now) {
  rm_audio_ring_stats_t r;
  rm_audio_ring_take_stats(&r);
  hal_audio_stats_t a;
  hal_audio_get_stats(&a);
  double secs = (now - s_start_us) / 1e6;
  double rate = (a.blocks - s_start_stats.blocks) * (double)a.block / secs;
  Serial.printf("rate %8.1f Hz  depth %4lu (min %4lu)  under %lu over %lu  drop %lu rep %lu  pull %lu us  errors %lu\n",
                rate, (unsigned long)r.depth, (unsigned long)(r.min_depth == 0xFFFFFFFFu ? r.depth : r.min_depth),
                (unsigned long)r.underruns, (unsigned long)r.overruns, (unsigned long)r.dropped,
                (unsigned long)r.repeated, (unsigned long)a.max_pull_us, (unsigned long)a.write_errors);
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.setTxTimeoutMs(0);
  Serial.printf("\nRetro_Metro audio self-test, library %s\n", RETRO_METRO_VERSION);
#ifdef RM_BOARD_METRO_P4
  Serial.printf("MAX98357 on BCLK D%d, LRC D%d, DIN D%d, %lu Hz\n", METRO_P4_I2S_BCLK, METRO_P4_I2S_LRC,
                METRO_P4_I2S_DIN, (unsigned long)RATE);
#else
  Serial.printf("ES8311 on MCLK %d, BCLK %d, LRC %d, DOUT %d, %lu Hz\n", EV_P4_I2S_MCLK, EV_P4_I2S_BCLK,
                EV_P4_I2S_LRC, EV_P4_I2S_DOUT, (unsigned long)RATE);
#endif

  // The order a game uses: ring, then output, then the producer.
  rm_audio_ring_init(RM_AUDIO_RING_TARGET_DEFAULT);
  if (!hal_audio_init(RATE)) {
    Serial.printf("FAILED: %s\n", hal_audio_last_error());
    for (;;) delay(1000);
  }
  hal_audio_get_stats(&s_start_stats);
  s_start_us = s_last_print_us = esp_timer_get_time();
  s_clock_us = s_start_us;
  begin_step(0);
}

void loop() {
  int64_t now = esp_timer_get_time();
  // Frame k is due at k/60 s, exactly. More than 100 ms behind (the loop
  // was held up): start the clock again rather than burst to catch up.
  int64_t due = s_clock_us + (int64_t)(s_frames * 1000000 / FPS);
  if (now < due) {
    delay(1);
    return;
  }
  if (now - due > 100000) {
    s_clock_us = now;
    s_frames = 0;
  }
  s_frames++;

  push_frame();
  if (++s_step_frames >= s_step_len) begin_step((s_step + 1) % STEP_COUNT);

  if (now - s_last_print_us >= 1000000) {
    s_last_print_us += 1000000;
    print_stats(now);
  }
}
