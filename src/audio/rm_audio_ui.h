// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Interface sounds: short retro blips for moving, choosing, going back and
// starting a game. Synthesized on the fly (a pulse wave with a decay), so no
// sound files and nothing to license. Two sets: RETRO (square waves, the
// built-in theme's) and CHIP (thin pulses, fast arpeggios and sweeps); a
// theme picks one with <sounds set="chip"/> (rm_theme.h).
//
// The launcher calls rm_audio_ui_play() from its thread; the audio ring's
// consumer mixes the sound into whatever it pulls (rm_audio_ring_pull calls
// rm_audio_ui_mix), so it plays in the launcher, where the ring is paused,
// over the in-game menu, and into the start of a game. One sound at a time:
// a new one replaces the one playing. Board-agnostic.

#ifndef RM_AUDIO_UI_H
#define RM_AUDIO_UI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  RM_UI_SOUND_MOVE,    // the selection moved, a setting changed
  RM_UI_SOUND_SELECT,  // into a system, folder or menu; a choice made
  RM_UI_SOUND_BACK,    // back out, a menu closed
  RM_UI_SOUND_LAUNCH,  // a game is starting
} rm_ui_sound_t;

typedef enum {
  RM_UI_SOUNDS_RETRO,
  RM_UI_SOUNDS_CHIP,
  RM_UI_SOUND_SETS
} rm_ui_sound_set_t;

// The output's sample rate (default 32000, RM_GAME_SAMPLE_RATE).
void rm_audio_ui_set_rate(uint32_t rate);

// Plays `sound` from `set` at `volume` (0 .. RM_AUDIO_VOLUME_FULL, as the
// ring's).
void rm_audio_ui_play(rm_ui_sound_set_t set, rm_ui_sound_t sound, uint32_t volume);

// Consumer side: adds the playing sound into `out`. Called by
// rm_audio_ring_pull().
void rm_audio_ui_mix(int16_t *out, uint32_t n);

#ifdef __cplusplus
}
#endif

#endif  // RM_AUDIO_UI_H
