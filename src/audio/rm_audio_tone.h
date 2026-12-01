// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The test tone for Sound settings > Play a test tone: a two-note chime,
// E5 then A5, a quarter second each, with short fades so it doesn't click.
// Made a frame (1/60 s) at a time, the way a game hands over its sound, so
// the caller pushes each frame into the audio ring and waits a frame:
//
//   rm_audio_ring_restart();
//   for (uint32_t f = 0; (n = rm_audio_test_tone_frame(f, rate, buf, cap)); f++) {
//     rm_audio_ring_push(buf, n);
//     wait until (f + 1) / 60 s from the start;
//   }
//   rm_audio_ring_pause();
//
// Board-agnostic: no timing, no audio output of its own.

#ifndef RM_AUDIO_TONE_H
#define RM_AUDIO_TONE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Frame `frame`'s samples at `rate` Hz into `out` (at most `cap`). Returns
// how many: 533 or 534 at 32 kHz, 0 once the chime is over.
uint32_t rm_audio_test_tone_frame(uint32_t frame, uint32_t rate, int16_t *out, uint32_t cap);

#ifdef __cplusplus
}
#endif

#endif  // RM_AUDIO_TONE_H
