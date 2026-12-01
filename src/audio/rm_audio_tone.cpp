// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// See rm_audio_tone.h.

#include "audio/rm_audio_tone.h"

#include <math.h>

namespace {

const float NOTE_S = 0.25f;           // each note
const float FADE_S = 0.01f;           // in and out of each note
const float FREQ[2] = {659.26f, 880.0f};  // E5, A5
const float LEVEL = 0.5f * 32767.0f;  // half scale: the volume setting does the rest

}  // namespace

uint32_t rm_audio_test_tone_frame(uint32_t frame, uint32_t rate, int16_t *out, uint32_t cap) {
  if (!rate) return 0;
  const uint32_t total = (uint32_t)(2 * NOTE_S * rate);
  uint32_t start = (uint32_t)((uint64_t)frame * rate / 60), end = (uint32_t)((uint64_t)(frame + 1) * rate / 60);
  if (start >= total) return 0;
  if (end > total) end = total;
  uint32_t n = end - start;
  if (n > cap) n = cap;
  for (uint32_t i = 0; i < n; i++) {
    float t = (float)(start + i) / rate;
    int note = t < NOTE_S ? 0 : 1;
    float in_note = t - note * NOTE_S;
    float env = 1.0f;
    if (in_note < FADE_S) env = in_note / FADE_S;
    else if (NOTE_S - in_note < FADE_S) env = (NOTE_S - in_note) / FADE_S;
    out[i] = (int16_t)(LEVEL * env * sinf(2.0f * (float)M_PI * FREQ[note] * in_note));
  }
  return n;
}
