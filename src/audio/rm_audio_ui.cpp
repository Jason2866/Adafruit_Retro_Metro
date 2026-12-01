// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// See rm_audio_ui.h.

#include "audio/rm_audio_ui.h"
#include "audio/rm_audio_ring.h"

#include <atomic>

namespace {

struct Note {
  uint16_t hz;      // 0: a rest
  uint16_t end_hz;  // 0: hz throughout; else a linear sweep to this
  uint16_t ms;
};

struct Sound {
  const Note *notes;
  uint8_t count;
  uint8_t level;  // percent of LEVEL
  uint8_t duty;   // of 256: 128 square, 64 a 25 % pulse, 32 12.5 %
};

#define N(a) a, (uint8_t)(sizeof(a) / sizeof(a[0]))

// RETRO, the built-in theme's: plain square waves.
const Note R_MOVE[] = {{1568, 0, 22}};                                   // G6, a tick
const Note R_SELECT[] = {{988, 0, 35}, {1319, 0, 60}};                   // B5 up to E6
const Note R_BACK[] = {{1319, 0, 35}, {988, 0, 60}};                     // E6 down to B5
const Note R_LAUNCH[] = {{523, 0, 55}, {659, 0, 55}, {784, 0, 55}, {1047, 0, 180}};  // C5 E5 G5 C6

// CHIP: thin pulses, quick arpeggios and sweeps, the sound of an 8-bit
// sound chip.
const Note C_MOVE[] = {{1760, 1175, 18}};                                // a falling blip
const Note C_SELECT[] = {{784, 0, 28}, {988, 0, 28}, {1175, 0, 28}, {1568, 0, 70}};  // G5 B5 D6 G6
const Note C_BACK[] = {{1175, 0, 28}, {988, 0, 28}, {784, 0, 70}};       // D6 B5 G5
const Note C_LAUNCH[] = {{523, 0, 45}, {784, 0, 45}, {1047, 0, 45},
                         {1319, 0, 45}, {1568, 0, 45}, {2093, 2217, 240}};  // C5 G5 C6 E6 G6, C7 bending up

const Sound SOUNDS[RM_UI_SOUND_SETS][4] = {
  {{N(R_MOVE), 45, 128}, {N(R_SELECT), 70, 128}, {N(R_BACK), 70, 128}, {N(R_LAUNCH), 80, 128}},
  {{N(C_MOVE), 50, 32}, {N(C_SELECT), 65, 64}, {N(C_BACK), 65, 64}, {N(C_LAUNCH), 75, 64}},
};

const float LEVEL = 0.25f * 32767.0f;  // full volume, level 100

uint32_t g_rate = 32000;

// Producer -> consumer: a new request bumps the generation last.
std::atomic<uint32_t> g_req_set{0}, g_req_sound{0}, g_req_volume{0}, g_gen{0};

// Consumer only.
uint32_t g_seen_gen = 0;
const Sound *g_sound = nullptr;
uint32_t g_note = 0, g_pos = 0, g_len = 0;  // note, sample in it, its samples
uint32_t g_phase = 0;                       // the top byte against the duty
int64_t g_step0 = 0, g_step1 = 0;           // phase step at the note's start and end
int32_t g_amp = 0;                          // peak, scaled by volume and level

int64_t step_for(uint32_t hz) { return hz ? (int64_t)(((uint64_t)hz << 32) / g_rate) : 0; }

void start_note() {
  const Note &n = g_sound->notes[g_note];
  g_pos = 0;
  g_len = (uint32_t)((uint64_t)n.ms * g_rate / 1000);
  g_step0 = step_for(n.hz);
  g_step1 = n.end_hz ? step_for(n.end_hz) : g_step0;
}

}  // namespace

void rm_audio_ui_set_rate(uint32_t rate) {
  if (rate) g_rate = rate;
}

void rm_audio_ui_play(rm_ui_sound_set_t set, rm_ui_sound_t sound, uint32_t volume) {
  if ((unsigned)set >= RM_UI_SOUND_SETS || (unsigned)sound >= 4) return;
  g_req_set.store((uint32_t)set, std::memory_order_relaxed);
  g_req_sound.store((uint32_t)sound, std::memory_order_relaxed);
  g_req_volume.store(volume, std::memory_order_relaxed);
  g_gen.fetch_add(1, std::memory_order_release);
}

void rm_audio_ui_mix(int16_t *out, uint32_t n) {
  uint32_t gen = g_gen.load(std::memory_order_acquire);
  if (gen != g_seen_gen) {
    g_seen_gen = gen;
    g_sound = &SOUNDS[g_req_set.load(std::memory_order_relaxed)][g_req_sound.load(std::memory_order_relaxed)];
    uint32_t vol = g_req_volume.load(std::memory_order_relaxed);
    if (vol > RM_AUDIO_VOLUME_FULL) vol = RM_AUDIO_VOLUME_FULL;
    g_amp = (int32_t)(LEVEL * g_sound->level / 100 * vol / RM_AUDIO_VOLUME_FULL);
    g_note = 0;
    g_phase = 0;
    start_note();
  }
  if (!g_sound) return;
  const uint32_t rise = g_rate / 1000;
  for (uint32_t i = 0; i < n; i++) {
    while (g_pos >= g_len) {  // next note, or done
      if (++g_note >= g_sound->count) {
        g_sound = nullptr;
        return;
      }
      start_note();
    }
    // Each note falls from full to 40 % (the last one to nothing), with a
    // 1 ms rise so it doesn't click in.
    bool last = g_note + 1 == g_sound->count;
    int32_t env = 1024 - (int32_t)((uint64_t)g_pos * (last ? 1024 : 614) / g_len);
    if (g_pos < rise) env = env * (int32_t)g_pos / (int32_t)rise;
    int64_t step = g_step0 + (g_step1 - g_step0) * g_pos / g_len;
    int32_t v = 0;
    if (step) v = ((g_phase >> 24) < g_sound->duty ? g_amp : -g_amp) * env / 1024;
    g_phase += (uint32_t)step;
    g_pos++;
    int32_t s = out[i] + v;
    out[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
  }
}
