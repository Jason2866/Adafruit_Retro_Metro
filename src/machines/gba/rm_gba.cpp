// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Game Boy Advance in Retro_Metro: wraps mGBA (src/machines/gba/core/) with
// demand-paged ROM streaming from the SD card (rom_cache.c) for .gba files
// and rm_rom_load() fallback for .zip archives.

#include "machines/gba/rm_gba.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#include <esp_timer.h>
#endif

#include "rom/rm_rom_loader.h"
#include "rom_cache.h"
#include "gba_prof.h"  // GBA_PROF_APB: audio_post_buffer()'s share of the frame

extern "C" {
#include <mgba/core/core.h>
#include <mgba/core/interface.h>
#include <mgba/gba/core.h>
#include <mgba-util/audio-buffer.h>
#include <mgba-util/vfs.h>

// core.c: set GBAVideo.frameskipCounter for exactly the next emulated frame
// (1 = skip scanline drawing, 0 = draw). See gba_skip_video below.
extern "C" void GBACoreSkipFrameDraw(struct mCore *core, int skip);
}

#ifdef ESP_PLATFORM
extern "C" uint64_t g_gba_scanline_us;  // video-software.c: us spent drawing scanlines
#endif

namespace {

const uint16_t GBA_W = 240;
const uint16_t GBA_H = 160;
const double GBA_FPS = 16777216.0 / 280896.0;  // ~59.7275 Hz
const size_t GBA_CACHE_BYTES = 8u * 1024u * 1024u;
const size_t GBA_CACHE_FALLBACK_BYTES = 4u * 1024u * 1024u;
// Kept free next to the page cache for what mGBA allocates after it (the
// core, EWRAM, audio and save buffers) plus per-frame state saves.
const size_t GBA_CACHE_RESERVE_BYTES = 2u * 1024u * 1024u;
const size_t GBA_MAX_ROM_BYTES = 32u * 1024u * 1024u;

struct mCore *s_core = nullptr;
uint16_t *s_fb = nullptr;
struct VFile *s_save_vf = nullptr;
rm_rom_t s_zip_rom{};
bool s_has_zip_rom = false;
bool s_has_bios = false;
char s_info[64] = "";

// Audio state (stereo mGBA output -> mono sample_rate)
uint32_t s_in_rate = 32768;
uint32_t s_out_rate = 32000;
uint32_t s_acc = 0;
int16_t s_prev_mono = 0;
int16_t *s_audio_buf = nullptr;
uint32_t s_audio_len = 0;

struct mAVStream s_av{};
struct mRTCSource s_rtc{};

// Perf counters for the board's periodic log: per-runFrame cost and the ROM
// cache's hit/miss delta since the last read.
uint64_t s_perf_frames = 0;
uint64_t s_perf_us_total = 0;
uint64_t s_perf_render_us = 0;
uint32_t s_perf_us_max = 0;
uint64_t s_cache_hits_seen = 0;
uint64_t s_cache_misses_seen = 0;

void rtc_sample(struct mRTCSource *) {}
time_t rtc_unix_time(struct mRTCSource *) { return time(nullptr); }

void audio_rate_changed(struct mAVStream *, unsigned rate) {
  if (rate > 0) s_in_rate = rate;
}

void audio_post_buffer(struct mAVStream *, struct mAudioBuffer *buf) {
  if (!buf || !s_audio_buf) return;
#ifdef ESP_PLATFORM
  uint32_t _pt0 = gba_prof_now();  // aggregated per log interval, not logged per call
#endif
  int16_t tmp[512 * 2];
  while (mAudioBufferAvailable(buf) > 0) {
    size_t n = mAudioBufferRead(buf, tmp, 512);
    if (n == 0) break;
    for (size_t i = 0; i < n; i++) {
      int16_t cur = (int16_t)(((int32_t)tmp[2 * i] + (int32_t)tmp[2 * i + 1]) >> 1);
      if (s_in_rate == s_out_rate) {
        if (s_audio_len < RM_MACHINE_AUDIO_MAX) s_audio_buf[s_audio_len++] = cur;
      } else {
        while (s_acc < s_in_rate) {
          int32_t v = s_prev_mono + (int32_t)((int64_t)(cur - s_prev_mono) * s_acc / s_in_rate);
          if (s_audio_len < RM_MACHINE_AUDIO_MAX) s_audio_buf[s_audio_len++] = (int16_t)v;
          s_acc += s_out_rate;
        }
        s_acc -= s_in_rate;
      }
      s_prev_mono = cur;
    }
  }
#ifdef ESP_PLATFORM
  g_gba_prof_cycles[GBA_PROF_APB] += (uint32_t)(gba_prof_now() - _pt0);
#endif
}

bool ends_with_ci(const char *s, const char *suf) {
  size_t ls = strlen(s), lf = strlen(suf);
  return ls >= lf && strcasecmp(s + ls - lf, suf) == 0;
}

void cleanup_resources() {
  if (s_core) {
    s_core->deinit(s_core);
    s_core = nullptr;
  }
  s_save_vf = nullptr;  // owned and closed by core->deinit()
  rom_cache_deinit();
  if (s_has_zip_rom) {
    rm_rom_free(&s_zip_rom);
    s_has_zip_rom = false;
  }
  if (s_fb) {
    free(s_fb);
    s_fb = nullptr;
  }
  if (s_audio_buf) {
    free(s_audio_buf);
    s_audio_buf = nullptr;
  }
  s_has_bios = false;
  s_audio_len = 0;
  s_perf_frames = 0;
  s_perf_us_total = 0;
  s_perf_render_us = 0;
  s_perf_us_max = 0;
}

bool gba_start_file(const char *path, uint32_t sample_rate, const char *save_path, char *err, size_t cap) {
  cleanup_resources();
  s_out_rate = sample_rate ? sample_rate : 32000;
  s_in_rate = 32768;
  s_acc = 0;
  s_prev_mono = 0;

#ifdef ESP_PLATFORM
  s_fb = (uint16_t *)heap_caps_aligned_calloc(128, 1, (size_t)GBA_W * GBA_H * 2, MALLOC_CAP_SPIRAM);
  s_audio_buf = (int16_t *)heap_caps_malloc(sizeof(int16_t) * RM_MACHINE_AUDIO_MAX, MALLOC_CAP_SPIRAM);
#else
  s_fb = (uint16_t *)calloc((size_t)GBA_W * GBA_H, 2);
  s_audio_buf = (int16_t *)malloc(sizeof(int16_t) * RM_MACHINE_AUDIO_MAX);
#endif
  if (!s_fb || !s_audio_buf) {
    snprintf(err, cap, "out of memory for GBA buffers");
    cleanup_resources();
    return false;
  }

  struct VFile *rom_vf = nullptr;
  bool streamed = false;
  if (ends_with_ci(path, ".zip")) {
    const rm_system_info_t *gba_system = rm_system_by_id("gba");
    if (!gba_system) {
      snprintf(err, cap, "GBA system definition unavailable");
      cleanup_resources();
      return false;
    }
    rm_rom_status_t status = rm_rom_load(path, gba_system, GBA_MAX_ROM_BYTES, &s_zip_rom);
    if (status != RM_ROM_OK) {
      snprintf(err, cap, "failed to load GBA archive: %s", rm_rom_status_str(status));
      cleanup_resources();
      return false;
    }
    s_has_zip_rom = true;
    rom_vf = VFileFromMemory(s_zip_rom.data, s_zip_rom.size);
  } else {
    // Demand-paged ROM streaming. The cache is sized to the PSRAM actually
    // free: every extra resident 64 KiB page avoids a synchronous SD read in
    // the middle of a frame. rom_cache_init caps the slot count at
    // rom_pages + 1, so asking for more than the ROM needs costs only what
    // the ROM can use; the fixed sizes are fallbacks for a fragmented heap
    // where the adaptive request doesn't fit.
    size_t sizes[3];
    size_t n = 0;
#ifdef ESP_PLATFORM
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    if (largest > GBA_CACHE_RESERVE_BYTES) {
      sizes[n++] = largest - GBA_CACHE_RESERVE_BYTES;
    }
#endif
    sizes[n++] = GBA_CACHE_BYTES;
    sizes[n++] = GBA_CACHE_FALLBACK_BYTES;
    bool opened = false;
    for (size_t i = 0; i < n && !opened; ++i) opened = rom_cache_init(path, sizes[i]);
    if (!opened) {
      snprintf(err, cap, "failed to open GBA ROM for streaming: %s", path);
      cleanup_resources();
      return false;
    }
    streamed = true;
    rom_vf = VFileFromMemory((void *)rom_cache_buffer_base(), rom_cache_padded_size());
  }
  if (!rom_vf) {
    snprintf(err, cap, "VFileFromMemory failed");
    cleanup_resources();
    return false;
  }

  s_core = GBACoreCreate();
  if (!s_core) {
    rom_vf->close(rom_vf);
    snprintf(err, cap, "GBACoreCreate failed");
    cleanup_resources();
    return false;
  }
  mCoreConfigSetDefaultValue(&s_core->config, "idleOptimization", "detect");
  if (!s_core->init(s_core)) {
    rom_vf->close(rom_vf);
    snprintf(err, cap, "mGBA core init failed");
    cleanup_resources();
    return false;
  }

  s_core->opts.mute = false;
  s_core->opts.volume = 0x100;
  s_core->opts.frameskip = 0;
  s_core->reloadConfigOption(s_core, nullptr, nullptr);
  s_core->setVideoBuffer(s_core, s_fb, GBA_W);

  s_av = {};
  s_av.audioRateChanged = audio_rate_changed;
  s_av.postAudioBuffer = audio_post_buffer;
  s_core->setAudioBufferSize(s_core, 512);
  s_core->setAVStream(s_core, &s_av);
  if (s_core->audioSampleRate) {
    unsigned r = s_core->audioSampleRate(s_core);
    if (r > 0) s_in_rate = r;
  }

  // Optional real GBA BIOS on SD card; falls back to built-in HLE BIOS.
  struct VFile *bios_vf = VFileOpen("/sdcard/gba_bios.bin", O_RDONLY);
  if (!bios_vf) bios_vf = VFileOpen("/sdcard/bios/gba_bios.bin", O_RDONLY);
  if (bios_vf) {
    if (s_core->loadBIOS && s_core->loadBIOS(s_core, bios_vf, 0)) {
      s_has_bios = true;
    } else {
      bios_vf->close(bios_vf);
    }
  }

  if (!s_core->loadROM(s_core, rom_vf)) {
    rom_vf->close(rom_vf);
    snprintf(err, cap, "mGBA rejected ROM");
    cleanup_resources();
    return false;
  }

  if (save_path && *save_path) {
    s_save_vf = VFileOpen(save_path, O_RDWR | O_CREAT);
    if (s_save_vf && s_core->loadSave) {
      if (!s_core->loadSave(s_core, s_save_vf)) {
        s_save_vf->close(s_save_vf);
        s_save_vf = nullptr;
      }
    }
  }

  s_rtc = {};
  s_rtc.sample = rtc_sample;
  s_rtc.unixTime = rtc_unix_time;
  mCoreSetRTC(s_core, &s_rtc);

  s_core->reset(s_core);
  snprintf(s_info, sizeof(s_info), "mGBA (%s, %s)", streamed ? "SD-streamed" : "zip-RAM",
           s_has_bios ? "real BIOS" : "HLE BIOS");
  return true;
}

void gba_stop(void) { cleanup_resources(); }

void gba_set_buttons(uint32_t b) {
  if (!s_core) return;
  uint32_t keys = 0;
  if (b & RM_BTN_A) keys |= 1u << 0;
  if (b & RM_BTN_B) keys |= 1u << 1;
  if (b & RM_BTN_SELECT) keys |= 1u << 2;
  if (b & RM_BTN_START) keys |= 1u << 3;
  if (b & RM_BTN_RIGHT) keys |= 1u << 4;
  if (b & RM_BTN_LEFT) keys |= 1u << 5;
  if (b & RM_BTN_UP) keys |= 1u << 6;
  if (b & RM_BTN_DOWN) keys |= 1u << 7;
  if (b & RM_BTN_R) keys |= 1u << 8;
  if (b & RM_BTN_L) keys |= 1u << 9;
  s_core->setKeys(s_core, keys);
}

void gba_run_frame(void) {
  if (!s_core) return;
  s_audio_len = 0;
#ifdef ESP_PLATFORM
  int64_t t0 = esp_timer_get_time();
  uint64_t r0 = g_gba_scanline_us;
#endif
  s_core->runFrame(s_core);
#ifdef ESP_PLATFORM
  uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
  s_perf_render_us += g_gba_scanline_us - r0;
  s_perf_frames++;
  s_perf_us_total += us;
  if (us > s_perf_us_max) s_perf_us_max = us;
#endif
}

const uint16_t *gba_frame(void) { return s_fb; }

uint32_t gba_audio(int16_t *out, uint32_t cap) {
  if (!s_audio_buf) return 0;
  uint32_t n = s_audio_len < cap ? s_audio_len : cap;
  if (n && out) memcpy(out, s_audio_buf, n * sizeof(int16_t));
  return n;
}

bool gba_has_battery(void) { return s_save_vf != nullptr; }

bool gba_save(void) {
  if (!s_save_vf || !s_core || !s_core->savedataClone) return false;
  void *save_data = nullptr;
  size_t save_size = s_core->savedataClone(s_core, &save_data);
  if (!save_data || !save_size) {
    free(save_data);
    return false;
  }
  bool ok = s_save_vf->sync(s_save_vf, save_data, save_size);
  free(save_data);
  return ok;
}

bool gba_state_save(const char *path) {
  if (!s_core || !path) return false;
  size_t sz = s_core->stateSize(s_core);
#ifdef ESP_PLATFORM
  void *buf = heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) buf = malloc(sz);
#else
  void *buf = malloc(sz);
#endif
  if (!buf) return false;
  bool ok = s_core->saveState(s_core, buf);
  if (ok) {
    FILE *fp = fopen(path, "wb");
    ok = fp && fwrite(buf, 1, sz, fp) == sz;
    if (fp) fclose(fp);
  }
  free(buf);
  return ok;
}

bool gba_state_load(const char *path) {
  if (!s_core || !path) return false;
  FILE *fp = fopen(path, "rb");
  if (!fp) return false;
  size_t sz = s_core->stateSize(s_core);
#ifdef ESP_PLATFORM
  void *buf = heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) buf = malloc(sz);
#else
  void *buf = malloc(sz);
#endif
  bool ok = false;
  if (buf) {
    ok = fread(buf, 1, sz, fp) == sz && s_core->loadState(s_core, buf);
    free(buf);
  }
  fclose(fp);
  return ok;
}

void gba_reset(void) {
  if (s_core) s_core->reset(s_core);
}

const char *gba_info(void) { return s_info; }

void gba_skip_video(bool skip) {
  if (!s_core || !s_core->board) return;
  // opts.frameskip is a render-every-Nth-frame rate whose phase isn't aligned
  // to the tick: it still rasterized ~half of all frames — including catch-up
  // frames that are never presented — and could skip the frame that IS
  // presented. frameskipCounter is checked per scanline (<= 0 draws) and
  // decremented once per frame at vblank, so this skips/draws exactly the
  // frame about to run: only the last frame of each rm_game_tick batch, the
  // one that gets presented, is rendered.
  GBACoreSkipFrameDraw(s_core, skip ? 1 : 0);
}

const rm_machine_t GBA_M = {
    "Game Boy Advance",
    GBA_W,
    GBA_H,
    GBA_FPS,
    nullptr,  // start (in-memory ROM) unused; uses start_file for SD streaming
    gba_stop,
    gba_set_buttons,
    gba_run_frame,
    gba_frame,
    gba_audio,
    gba_has_battery,
    gba_save,
    gba_state_save,
    gba_state_load,
    gba_reset,
    gba_info,
    [](const char *) {},
    nullptr,         // video_format
    gba_start_file,  // start_file
    gba_skip_video,
};

}  // namespace

void gba_perf_stats(uint64_t *frames, uint64_t *us_total, uint64_t *render_us_total, uint32_t *us_max,
                    uint64_t *cache_hits, uint64_t *cache_misses) {
  if (frames) *frames = s_perf_frames;
  if (us_total) *us_total = s_perf_us_total;
  if (render_us_total) *render_us_total = s_perf_render_us;
  if (us_max) *us_max = s_perf_us_max;
  uint64_t h = 0, m = 0;
  rom_cache_stats(&h, &m);
  if (cache_hits) *cache_hits = h >= s_cache_hits_seen ? h - s_cache_hits_seen : 0;
  if (cache_misses) *cache_misses = m >= s_cache_misses_seen ? m - s_cache_misses_seen : 0;
  s_cache_hits_seen = h;
  s_cache_misses_seen = m;
  s_perf_frames = 0;
  s_perf_us_total = 0;
  s_perf_render_us = 0;
  s_perf_us_max = 0;
}

const rm_machine_t *rm_gba_machine(void) { return &GBA_M; }
