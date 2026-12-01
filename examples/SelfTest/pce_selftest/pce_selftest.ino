// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro PC Engine self-test: can the P4 run the PC Engine / TurboGrafx-16
// core (PCE-GO) at full speed?
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and
// JTAG", PSRAM Enabled. Open Serial Monitor at 115200.
//
// For the first game in /roms/pcengine:
//   1. Load it (zips are unpacked) and start the core at 32 kHz audio
//   2. Run 600 frames (10 s of game time) as fast as possible, pressing
//      START now and then, and report time per frame: a frame lasts
//      16.72 ms, so the core must stay well under that to leave time for
//      video, audio and input
//   3. Show the last frame's center row of pixels and the audio level, to
//      confirm it's really running
//
// It drives the core through rm_machine, the interface the game loop uses
// for every system. No display or sound yet: this measures the core alone.

#include <Retro_Metro.h>
#include "catalog/rm_catalog.h"
#include "machines/rm_machine.h"
#include "rom/rm_rom_loader.h"

#include <esp_heap_caps.h>

static const rm_entry_t *first_game(const rm_system_t *s, uint32_t first, uint32_t count) {
  for (uint32_t i = first; i < first + count; i++) {
    const rm_entry_t *e = &s->entries[i];
    if (!e->is_folder) return e;
    if (const rm_entry_t *g = first_game(s, e->first_child, e->child_count)) return g;
  }
  return nullptr;
}

static void test_system(const char *id) {
  Serial.printf("\n==== %s ====\n", id);
  const rm_system_t *sys = nullptr;
  for (size_t i = 0; i < rm_catalog_system_count(); i++)
    if (!strcmp(rm_catalog_system(i)->info->id, id)) sys = rm_catalog_system(i);
  const rm_entry_t *game = sys ? first_game(sys, 0, sys->top_count) : nullptr;
  if (!game) {
    Serial.printf("skipped: no games in /roms/%s\n", id);
    return;
  }
  const rm_machine_t *m = rm_machine_for(id);
  char path[512];
  rm_catalog_entry_path(sys, game, path, sizeof(path));
  Serial.printf("[1] Load and start\n    %s\n", path);
  rm_rom_t rom;
  rm_rom_status_t st = rm_rom_load(path, sys->info, 8 * 1024 * 1024, &rom);
  if (st != RM_ROM_OK) {
    Serial.printf("FAILED: %s\n", rm_rom_status_str(st));
    return;
  }
  char err[96];
  if (!m->start(rom.data, rom.size, 32000, nullptr, err, sizeof(err))) {
    Serial.printf("FAILED: %s\n", err);
    rm_rom_free(&rom);
    return;
  }
  Serial.printf("    %s: %u KB, CRC %08lX, %s, loaded in %lu ms\n", rom.name, (unsigned)(rom.size / 1024),
                (unsigned long)rom.crc32, m->info(), (unsigned long)rom.load_ms);
  Serial.printf("    free RAM: internal %u KB, PSRAM %u KB\n",
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));

  Serial.println("[2] 600 frames");
  static int16_t audio[RM_MACHINE_AUDIO_MAX];
  uint32_t total = 0, worst = 0, best = UINT32_MAX, samples = 0;
  int peak = 0;
  for (int f = 0; f < 600; f++) {
    m->set_buttons((f % 120) < 6 ? RM_BTN_START : 0);  // tap START every 2 s
    uint32_t t0 = micros();
    m->run_frame();
    uint32_t n = m->audio(audio, RM_MACHINE_AUDIO_MAX);
    uint32_t us = micros() - t0;
    total += us;
    worst = us > worst ? us : worst;
    best = us < best ? us : best;
    samples += n;
    for (uint32_t i = 0; i < n; i++) peak = abs(audio[i]) > peak ? abs(audio[i]) : peak;
  }
  float avg = total / 600.0f / 1000.0f, frame_ms = 1000.0f / (float)m->fps;
  Serial.printf("    %.2f ms/frame average, %.2f best, %.2f worst (a frame lasts %.2f ms)\n", avg, best / 1000.0f,
                worst / 1000.0f, frame_ms);
  Serial.printf("    %s: %.0f%% of the frame time\n", avg < frame_ms * 0.72f ? "PASS" : "TOO SLOW",
                avg / frame_ms * 100.0f);

  Serial.println("[3] Is it running?");
  const uint16_t *frame = m->frame();
  int fw = m->video_format ? m->video_format()->w : m->w, fh = m->video_format ? m->video_format()->h : m->h;
  uint32_t distinct = 0;
  uint16_t seen[16] = {0};
  for (int x = 0; x < fw; x++) {
    uint16_t c = frame[(fh / 2) * fw + x];
    bool found = false;
    for (uint32_t k = 0; k < distinct; k++) found |= seen[k] == c;
    if (!found && distinct < 16) seen[distinct++] = c;
  }
  Serial.printf("    %dx%d picture, row %d has %lu colors; %lu audio samples (about %u a frame), peak %d\n", fw, fh, fh / 2,
                (unsigned long)distinct, (unsigned long)samples, (unsigned)(samples / 600), peak);
  m->stop();
  rm_rom_free(&rom);
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.setTxTimeoutMs(0);
  Serial.printf("\nRetro_Metro PC Engine self-test, library %s\n", RETRO_METRO_VERSION);

  Serial.println("\nSD card");
  if (!hal_storage_mount(true)) {
    Serial.printf("FAILED: %s\n", hal_storage_last_error());
    return;
  }
  rm_catalog_scan(HAL_STORAGE_ROOT, nullptr);
  test_system("pcengine");
  Serial.println("\nDone.");
}

void loop() { delay(1000); }
