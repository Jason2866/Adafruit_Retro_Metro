// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Audio output contract: the consumer side of the audio ring
// (src/audio/rm_audio_ring.h). The board starts its codec and a task that
// pulls mono samples from the ring and plays them, forever: silence when the
// ring is empty or paused, so the clocks never stop (an I2S amp like the
// MAX98357 mutes when its clocks stop and pops when they come back).
//
// Order (DEVNOTES #39): rm_audio_ring_init(), then hal_audio_init(), THEN
// start the game. A game that runs before the output pulls fills the ring
// far over its target, which the ring's gentle correction takes seconds to
// work off.

#ifndef RM_HAL_AUDIO_H
#define RM_HAL_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Starts the output at `sample_rate` (RM_GAME_SAMPLE_RATE for games).
// Once only: a second call with the same rate returns true, another rate
// false.
bool hal_audio_init(uint32_t sample_rate);
const char *hal_audio_last_error(void);

// Which outputs play, for a board with more than one (the Metro: the amp,
// and HDMI when the adapter is the display). Any time after init; one that's
// off gets silence with its clocks still running, so nothing pops. Both on
// at first. False if the board has only the one output.
bool hal_audio_has_outputs(void);
void hal_audio_set_outputs(bool speaker, bool hdmi);

typedef struct {
  bool running;
  uint32_t sample_rate;   // as asked for
  uint32_t block;         // samples per pull
  uint32_t blocks;        // pulls written since init
  uint32_t write_errors;  // writes that failed or timed out
  uint32_t max_pull_us;   // longest pull (ring copy + stereo expand) so far
} hal_audio_stats_t;
void hal_audio_get_stats(hal_audio_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif  // RM_HAL_AUDIO_H
