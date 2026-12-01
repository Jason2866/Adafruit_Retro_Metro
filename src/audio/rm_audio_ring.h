// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The game's audio ring: one frame of mono samples at a time in from the
// game loop (the producer, rm_game's audio callback), copied out by the
// audio output (the consumer: the board's I2S task, the preview's SDL
// callback), each on its own thread or core. Lock-free, one producer and
// one consumer.
//
// The pattern of Adafruit_Arcade_Machines' console_audio: the ring is
// prefilled with silence to a target level and the producer nudges the
// level back toward it by at most 3 samples a frame (dropping from the end
// of a frame when high, repeating the last sample when low), because the
// emulator's frame pacing and the audio clock never match exactly. The
// volume is applied on the producer side; the consumer only copies.
//
// Producer: rm_audio_ring_push() each frame; rm_audio_ring_pause() when the
// game pauses; rm_audio_ring_restart() when a game starts or resumes.
// Consumer: rm_audio_ring_pull() whenever the output wants samples.
// Board-agnostic.

#ifndef RM_AUDIO_RING_H
#define RM_AUDIO_RING_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RM_AUDIO_RING_SIZE 4096u          // samples, a power of two
#define RM_AUDIO_RING_TARGET_DEFAULT 1024u  // 32 ms at 32 kHz
#define RM_AUDIO_RING_MAX_FRAME 2048u     // samples per push, at most
#define RM_AUDIO_VOLUME_FULL 256u

// Everything to its start: empty, prefilled with `target` samples of
// silence, full volume, unpaused, statistics cleared. Call before the
// consumer starts.
void rm_audio_ring_init(uint32_t target);

// The level the ring aims for (at most RM_AUDIO_RING_SIZE / 2). More absorbs
// a burstier producer or consumer, at the cost of latency. A board property.
void rm_audio_ring_set_target(uint32_t samples);
uint32_t rm_audio_ring_target(void);

// 0 (mute) .. RM_AUDIO_VOLUME_FULL (as made), linear; from the next push.
void rm_audio_ring_set_volume(uint32_t volume);
// The "sound.volume" setting (0-100 %) as a volume: squared, roughly how
// loudness is heard (70 % is about half the amplitude, -6 dB).
uint32_t rm_audio_ring_volume_for_percent(int percent);

// ---- Producer ----
void rm_audio_ring_push(const int16_t *samples, uint32_t n);
// The output plays silence and stops taking samples (the game is paused).
void rm_audio_ring_pause(void);
// Drops anything queued, prefills silence to the target, and unpauses: for a
// game starting or resuming, so it neither plays stale audio nor starts
// starved.
void rm_audio_ring_restart(void);

// ---- Consumer ----
// Fills `out` with `n` samples, silence where the ring is empty or paused.
// Returns how many came from the ring.
uint32_t rm_audio_ring_pull(int16_t *out, uint32_t n);

// ---- Either side ----
// The level: samples queued. Right after a restart it still counts the old
// audio until the consumer's next pull drops it.
uint32_t rm_audio_ring_depth(void);

// ---- Producer side ----
typedef struct {
  uint32_t underruns;  // samples the consumer wanted that weren't there (not counting pauses)
  uint32_t overruns;   // samples dropped because the ring was full
  uint32_t min_depth;  // lowest level the consumer saw at a pull's start
  uint32_t depth;      // level now
  uint32_t produced;   // samples queued (after correction)
  uint32_t consumed;   // samples the consumer took from the ring
  uint32_t dropped;    // correction: samples removed
  uint32_t repeated;   // correction: samples added
} rm_audio_ring_stats_t;
// Since the last call (counters reset). From the producer's thread; the
// consumer's counters are approximate while it runs.
void rm_audio_ring_take_stats(rm_audio_ring_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif  // RM_AUDIO_RING_H
