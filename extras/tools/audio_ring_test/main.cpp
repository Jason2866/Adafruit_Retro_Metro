// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Checks src/audio/rm_audio_ring:
//   1. Simulated time: a producer making exactly 32000/59.92 samples a frame
//      at 59.92 Hz, a consumer pulling 256 at a time at 32 kHz +- an audio
//      clock error, for 10 simulated minutes. The level stays near the
//      target, nothing underruns after the start, and the correction makes up
//      exactly the clock difference.
//   2. Restart (no stale audio, no starved start), pause, volume, overflow.
//   3. Real threads: the producer pushes a numbered ramp, the consumer checks
//      every sample is either the next one, a repeat (correction), a skip of
//      at most 3 (correction), or silence (underrun / restart). Run the
//      ThreadSanitizer build for races.

#include <stdio.h>
#include <string.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "audio/rm_audio_ring.h"

static int g_pass, g_fail;
#define CHECK(c)                                                       \
  do {                                                                 \
    if (c) g_pass++;                                                   \
    else {                                                             \
      g_fail++;                                                        \
      printf("FAIL line %d: %s\n", __LINE__, #c);                      \
    }                                                                  \
  } while (0)

static const double FPS = 59.922743, RATE = 32000.0;

// 10 simulated minutes; returns the stats over the last 9 (after settling).
static rm_audio_ring_stats_t simulate(double clock_error, uint32_t *max_dev) {
  rm_audio_ring_init(RM_AUDIO_RING_TARGET_DEFAULT);
  static int16_t frame[RM_AUDIO_RING_MAX_FRAME], out[256];
  for (uint32_t i = 0; i < RM_AUDIO_RING_MAX_FRAME; i++) frame[i] = 1000;
  double due = 0, t_frame = 0, t_pull = 0;
  const double frame_s = 1.0 / FPS, pull_s = 256.0 / (RATE * (1.0 + clock_error));
  rm_audio_ring_stats_t st{};
  *max_dev = 0;
  bool settled = false;
  for (double t = 0; t < 600.0;) {
    if (t_frame <= t_pull) {
      due += RATE / FPS;
      uint32_t n = (uint32_t)due;
      due -= n;
      rm_audio_ring_push(frame, n);
      t = t_frame;
      t_frame += frame_s;
    } else {
      rm_audio_ring_pull(out, 256);
      t = t_pull;
      t_pull += pull_s;
    }
    if (t >= 60.0) {
      uint32_t d = rm_audio_ring_depth(), tg = RM_AUDIO_RING_TARGET_DEFAULT;
      uint32_t dev = d > tg ? d - tg : tg - d;
      if (dev > *max_dev) *max_dev = dev;
    }
    if (!settled && t >= 60.0) {  // count from the first minute on
      settled = true;
      rm_audio_ring_take_stats(&st);
    }
  }
  rm_audio_ring_take_stats(&st);
  return st;
}

int main() {
  // ---- 1. Clock drift ----
  for (double err : {0.0, 0.002, -0.002, 0.005, -0.005}) {
    uint32_t max_dev;
    rm_audio_ring_stats_t st = simulate(err, &max_dev);
    double diff = (double)st.dropped - (double)st.repeated;  // + = consumer slower: drop
    double expect = -err * RATE * 540.0;                      // samples over the 9 minutes
    printf("clock %+.1f%%: level within %u of the target, underruns %u, overruns %u, dropped %u, repeated %u\n",
           err * 100, max_dev, st.underruns, st.overruns, st.dropped, st.repeated);
    CHECK(st.underruns == 0 && st.overruns == 0);
    CHECK(max_dev < 3 * 128 + 256 + 600);  // deadband steps + one pull + one frame
    CHECK(diff > expect - 200 && diff < expect + 200);
  }

  // ---- 2. Restart, pause, volume, overflow ----
  static int16_t frame[2048], out[4096];
  rm_audio_ring_init(1024);
  CHECK(rm_audio_ring_depth() == 1024);
  for (int i = 0; i < 534; i++) frame[i] = 777;
  rm_audio_ring_push(frame, 534);
  rm_audio_ring_restart();  // the 777s are stale now
  uint32_t got = rm_audio_ring_pull(out, 4096);
  bool stale = false;
  for (uint32_t i = 0; i < got; i++) stale |= out[i] == 777;
  CHECK(!stale);
  CHECK(got == 1024);  // exactly the silence prefill

  rm_audio_ring_init(1024);
  rm_audio_ring_pull(out, 1024);
  for (int i = 0; i < 534; i++) frame[i] = 5;
  rm_audio_ring_push(frame, 534);
  rm_audio_ring_pause();
  uint32_t before = rm_audio_ring_depth();
  CHECK(rm_audio_ring_pull(out, 256) == 0 && out[0] == 0 && out[255] == 0);
  CHECK(rm_audio_ring_depth() == before);  // paused: nothing taken
  rm_audio_ring_restart();
  rm_audio_ring_pull(out, 0);  // the consumer applies the restart at its next pull
  CHECK(rm_audio_ring_depth() == 1024);

  rm_audio_ring_init(0);
  rm_audio_ring_set_volume(128);
  for (int i = 0; i < 100; i++) frame[i] = 1000;
  rm_audio_ring_push(frame, 100);
  rm_audio_ring_pull(out, 100);
  CHECK(out[0] == 500 && out[50] == 500);
  CHECK(rm_audio_ring_volume_for_percent(100) == 256 && rm_audio_ring_volume_for_percent(0) == 0);
  CHECK(rm_audio_ring_volume_for_percent(70) == 125);  // about -6 dB

  rm_audio_ring_init(0);
  for (int i = 0; i < 2048; i++) frame[i] = 1;
  for (int i = 0; i < 4; i++) rm_audio_ring_push(frame, 2048);  // 8192 into 4096
  rm_audio_ring_stats_t st;
  rm_audio_ring_take_stats(&st);
  CHECK(rm_audio_ring_depth() == RM_AUDIO_RING_SIZE && st.overruns > 0);

  // ---- 3. Real threads ----
  rm_audio_ring_init(RM_AUDIO_RING_TARGET_DEFAULT);
  std::atomic<bool> done{false};
  std::atomic<uint32_t> bad{0}, checked{0};
  std::thread consumer([&] {
    int16_t buf[256];
    int prev = 0;
    while (!done.load()) {
      uint32_t n = rm_audio_ring_pull(buf, 256);
      for (uint32_t i = 0; i < n; i++) {
        int v = buf[i];
        if (v != 0 && prev != 0) {
          int step = (v - prev + 30000) % 30000;
          if (step > 4) bad++;  // next, a repeat (0), or up to 3 dropped (+4)
        }
        prev = v;
        checked++;
      }
      std::this_thread::sleep_for(std::chrono::microseconds(n ? 7000 : 2000));
    }
  });
  int value = 1;
  int16_t f[600];
  for (int frame_no = 0; frame_no < 600; frame_no++) {  // ~10 s
    for (int i = 0; i < 534; i++) {
      f[i] = (int16_t)value;
      value = value % 29999 + 1;  // 1..29999, never 0 (silence)
    }
    rm_audio_ring_push(f, 534);
    if (frame_no % 150 == 149) {  // a pause and a restart now and then
      rm_audio_ring_pause();
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      rm_audio_ring_restart();
    }
    std::this_thread::sleep_for(std::chrono::microseconds(16690));
  }
  done.store(true);
  consumer.join();
  printf("threads: %u samples checked, %u out of order\n", checked.load(), bad.load());
  CHECK(checked.load() > 200000 && bad.load() == 0);  // pauses and restarts leave silence between runs

  printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
