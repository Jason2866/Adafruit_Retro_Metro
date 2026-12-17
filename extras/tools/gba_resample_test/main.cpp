// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Checks src/machines/gba/gba_resample.h: the number of samples, the pitch and
// the level of a tone for every rate a GBA game can choose, and that a change
// of rate in the middle does no harm.

#include <math.h>
#include <stdio.h>

#include <vector>

#include "machines/gba/gba_resample.h"

static int g_pass, g_fail;
static void check(bool ok, const char *what, uint32_t rate, double got) {
  ok ? g_pass++ : g_fail++;
  if (!ok) printf("FAIL: %s at %u Hz: %f\n", what, rate, got);
}

int main() {
  const uint32_t OUT = 32000;
  for (uint32_t in : {16000u, 32000u, 32768u, 65536u, 131072u, 262144u}) {
    GbaResampler r;
    std::vector<int16_t> out;
    for (uint32_t i = 0; i < in * 2; i++)
      r.push((int16_t)lround(10000 * sin(2 * M_PI * 1000 * i / in)), in, OUT, [&](int16_t v) { out.push_back(v); });
    check(out.size() == OUT * 2, "samples in 2 s", in, (double)out.size());
    int rising = 0, peak = 0;
    for (size_t i = 1; i < out.size(); i++) {
      rising += out[i - 1] < 0 && out[i] >= 0;
      if (out[i] > peak) peak = out[i];
    }
    check(abs(rising - 2000) <= 1, "periods of a 1000 Hz tone in 2 s", in, rising);
    check(peak > 9700 && peak <= 10000, "peak", in, peak);
  }
  GbaResampler r;
  size_t n = 0;
  bool level = true;
  for (int k = 0; k < 1000; k++)
    for (int i = 0; i < 37; i++)
      r.push(-32768, k & 1 ? 32768 : 262144, OUT, [&](int16_t v) { n++, level &= v == -32768; });
  check(level && n > 0, "constant level across rate changes", 0, (double)n);
  // Half an output sample of 10000 at 262144 Hz, then 32768 Hz silence: the
  // next output averages both halves.
  {
    GbaResampler q;
    std::vector<int16_t> out;
    for (int i = 0; i < 512; i++) q.push(10000, 262144, OUT, [&](int16_t v) { out.push_back(v); });
    for (int i = 0; i < 1024; i++) q.push(0, 32768, OUT, [&](int16_t v) { out.push_back(v); });
    size_t first = 62;  // 512 * 32000 / 262144 = 62.5 outputs; 1000 more after
    check(out.size() == 1062, "samples across a rate switch", 0, (double)out.size());
    check(out.size() > first && abs(out[first] - 5000) <= 1, "output spanning the switch", 0, out.size() > first ? out[first] : -1);
  }
  printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail != 0;
}
