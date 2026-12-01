// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro NES self-test: can the P4 run the NES core at full speed?
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and
// JTAG", PSRAM Enabled. Open Serial Monitor at 115200.
//
//   1. Mount the SD card and find the first game in /roms/nes
//   2. Load it (zips are unpacked) and start nofrendo at 32 kHz audio
//   3. Run 600 frames (10 s of game time) as fast as possible, pressing
//      START now and then, and report time per frame: a frame lasts
//      16.64 ms, so the core must stay well under that to leave time for
//      video, audio and input
//   4. Show the last frame's center row of pixels and the audio level, to
//      confirm it's really running
//
// No display or sound yet: this measures the core alone.

#include <Retro_Metro.h>
#include "catalog/rm_catalog.h"
#include "machines/nes/rm_nes.h"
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

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.setTxTimeoutMs(0);
  Serial.printf("\nRetro_Metro NES self-test, library %s\n", RETRO_METRO_VERSION);

  Serial.println("\n[1] SD card and the first NES game");
  if (!hal_storage_mount(true)) {
    Serial.printf("FAILED: %s\n", hal_storage_last_error());
    return;
  }
  rm_catalog_scan(HAL_STORAGE_ROOT, nullptr);
  const rm_system_t *nes = nullptr;
  for (size_t i = 0; i < rm_catalog_system_count(); i++)
    if (!strcmp(rm_catalog_system(i)->info->id, "nes")) nes = rm_catalog_system(i);
  const rm_entry_t *game = nes ? first_game(nes, 0, nes->top_count) : nullptr;
  if (!game) {
    Serial.println("FAILED: no games in /roms/nes");
    return;
  }
  char path[512];
  rm_catalog_entry_path(nes, game, path, sizeof(path));
  Serial.printf("    %s\n", path);

  Serial.println("\n[2] Load and start");
  rm_rom_t rom;
  rm_rom_status_t st = rm_rom_load(path, nes->info, 4 * 1024 * 1024, &rom);
  if (st != RM_ROM_OK) {
    Serial.printf("FAILED: %s\n", rm_rom_status_str(st));
    return;
  }
  char err[96];
  if (!rm_nes_start(rom.data, rom.size, 32000, nullptr, err, sizeof(err))) {
    Serial.printf("FAILED: %s\n", err);
    return;
  }
  Serial.printf("    %s: %u KB, CRC %08lX, mapper %s, loaded in %lu ms\n", rom.name, (unsigned)(rom.size / 1024),
                (unsigned long)rom.crc32, rm_nes_mapper(), (unsigned long)rom.load_ms);
  Serial.printf("    free RAM: internal %u KB, PSRAM %u KB\n",
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));

  Serial.println("\n[3] 600 frames");
  static int16_t audio[NES_APU_MAX_SAMPLES];
  uint32_t total = 0, worst = 0, best = UINT32_MAX;
  int peak = 0;
  for (int f = 0; f < 600; f++) {
    rm_nes_set_pad((f % 120) < 6 ? NES_BTN_START : 0);  // tap START every 2 s
    uint32_t t0 = micros();
    rm_nes_run_frame();
    uint32_t n = rm_nes_audio(audio, NES_APU_MAX_SAMPLES);
    uint32_t us = micros() - t0;
    total += us;
    worst = us > worst ? us : worst;
    best = us < best ? us : best;
    for (uint32_t i = 0; i < n; i++) peak = abs(audio[i]) > peak ? abs(audio[i]) : peak;
  }
  float avg = total / 600.0f / 1000.0f;
  Serial.printf("    %.2f ms/frame average, %.2f best, %.2f worst (a frame lasts 16.64 ms)\n", avg, best / 1000.0f,
                worst / 1000.0f);
  Serial.printf("    %s: %.0f%% of the frame time\n", avg < 12.0f ? "PASS" : "TOO SLOW", avg / 16.64f * 100.0f);

  Serial.println("\n[4] Is it running?");
  const uint16_t *frame = rm_nes_frame();
  uint32_t distinct = 0;
  uint16_t seen[16] = {0};
  for (int x = 0; x < NES_LCD_W; x++) {
    uint16_t c = frame[120 * NES_LCD_W + x];
    bool found = false;
    for (uint32_t k = 0; k < distinct && k < 16; k++) found |= seen[k] == c;
    if (!found && distinct < 16) seen[distinct++] = c;
  }
  Serial.printf("    row 120 has %lu colors; audio peak %d\n", (unsigned long)distinct, peak);
  rm_nes_stop();
  rm_rom_free(&rom);
  Serial.println("\nDone.");
}

void loop() { delay(1000); }
