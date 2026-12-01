// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro Atari 2600 self-test: can the P4 run the Atari 2600 core
// (Stella, from libretro's stella2014) at full speed?
//
// Board: Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and JTAG", PSRAM
// Enabled. Serial Monitor at 115200.
//
//   1. Mount the SD card, find the first game under /roms/atari2600
//   2. Load it and start the core at 32 kHz audio
//   3. Run 600 frames as fast as possible, pressing fire now and then, and
//      report time per frame against the 16.69 ms a frame lasts
//   4. Show a row of the last picture and the audio level, to confirm it's
//      really running

#include <Retro_Metro.h>
#include "catalog/rm_catalog.h"
#include "rom/rm_rom_loader.h"
#include "machines/a2600/rm_a2600.h"

#include <esp_heap_caps.h>

static const rm_entry_t *first_game(const rm_system_t *s, uint32_t first, uint32_t count) {
  for (uint32_t i = first; i < first + count; i++) {
    const rm_entry_t *e = &s->entries[i];
    if (!e->is_folder) return e;
    if (const rm_entry_t *g = first_game(s, e->first_child, e->child_count)) return g;
  }
  return nullptr;
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.setTxTimeoutMs(0);
  Serial.printf("\nRetro_Metro Atari 2600 self-test, library %s\n", RETRO_METRO_VERSION);

  if (!hal_storage_mount(true)) {
    Serial.printf("FAILED: %s\n", hal_storage_last_error());
    return;
  }
  rm_catalog_scan(HAL_STORAGE_ROOT, nullptr);
  const rm_system_t *md = nullptr;  // the Atari 2600 system
  for (size_t i = 0; i < rm_catalog_system_count(); i++)
    if (!strcmp(rm_catalog_system(i)->info->id, "atari2600")) md = rm_catalog_system(i);
  const rm_entry_t *game = md ? first_game(md, 0, md->top_count) : nullptr;
  if (!game) {
    Serial.println("FAILED: no games in /roms/atari2600");
    return;
  }
  char path[512];
  rm_catalog_entry_path(md, game, path, sizeof(path));
  Serial.printf("[1] %s\n", path);
  rm_rom_t rom;
  rm_rom_status_t st = rm_rom_load(path, md->info, 8 * 1024 * 1024, &rom);
  if (st != RM_ROM_OK) {
    Serial.printf("FAILED: %s\n", rm_rom_status_str(st));
    return;
  }
  char err[96];
  if (!rm_a2600_start(rom.data, rom.size, 32000, nullptr, err, sizeof(err))) {
    Serial.printf("FAILED: %s\n", err);
    return;
  }
  rm_rom_free(&rom);  // the core keeps its own copy (each cartridge copies its image)
  Serial.printf("[2] started; free RAM: internal %u KB, PSRAM %u KB\n",
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));

  Serial.println("[3] 600 frames");
  static int16_t audio[2048];
  uint32_t total = 0, worst = 0, best = UINT32_MAX;
  int peak = 0;
  for (int f = 0; f < 600; f++) {
    rm_a2600_set_pad((f % 120) < 6 ? RM_A2600_FIRE : 0);  // tap START every 2 s
    uint32_t t0 = micros();
    rm_a2600_run_frame();
    uint32_t n = rm_a2600_audio(audio, 2048);
    uint32_t us = micros() - t0;
    total += us;
    worst = us > worst ? us : worst;
    best = us < best ? us : best;
    for (uint32_t i = 0; i < n; i++) peak = abs(audio[i]) > peak ? abs(audio[i]) : peak;
  }
  float avg = total / 600.0f / 1000.0f, frame_ms = 1000.0f / (float)RM_A2600_FPS;
  Serial.printf("    %.2f ms/frame average, %.2f best, %.2f worst (a frame lasts %.2f ms)\n", avg, best / 1000.0f,
                worst / 1000.0f, frame_ms);
  Serial.printf("    %s: %.0f%% of the frame time (%.0f fps if nothing else ran)\n",
                avg < frame_ms * 0.72f ? "PASS" : "TOO SLOW", avg / frame_ms * 100.0f, 1000.0f / avg);

  const rm_video_format_t *fmt = rm_a2600_frame_format();
  const uint16_t *frame = rm_a2600_frame();
  uint32_t distinct = 0;
  uint16_t seen[16] = {0};
  for (int x = 0; x < fmt->w; x++) {
    uint16_t c = frame[(fmt->h / 2) * fmt->w + x];
    bool found = false;
    for (uint32_t k = 0; k < distinct; k++) found |= seen[k] == c;
    if (!found && distinct < 16) seen[distinct++] = c;
  }
  Serial.printf("[4] %ux%u picture, middle row has %lu colors; audio peak %d\n", fmt->w, fmt->h,
                (unsigned long)distinct, peak);
  rm_a2600_stop();
  Serial.println("\nDone.");
}

void loop() { delay(1000); }
