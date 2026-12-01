// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro game catalog self-test: scans the SD card's /roms folder the
// way the launcher will, and prints what it found.
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and
// JTAG", PSRAM Enabled. Open Serial Monitor at 115200.
//
// Card layout: extras/SD_CARD_LAYOUT.md (RetroPie style, /roms/<system>/).
// Nothing on the card is written.
//
//   1. Mount the card (4-bit, 40 MHz)
//   2. Scan: one line per system with game counts, gamelist.xml matches and
//      skipped files, then totals: time, catalog memory, free RAM
//   3. Scan again, the way the launcher does at startup: in a task of its
//      own (rm_catalog_job) while this one keeps polling, as the splash
//      does. Shows the cost with the directory data already cached, how
//      often the poller ran meanwhile, and how much of the task's stack the
//      scan used (the launcher sizes its scan task from this)
//   4. Print each system's top level (the first 12 entries)
//   5. Load each system's first game into PSRAM -- zips are unpacked with
//      the inflate in the P4's ROM -- and print size, CRC-32 and load time
//
// The same code runs on a computer: extras/tools/catalog_host.

#include <Retro_Metro.h>
#include "catalog/rm_catalog.h"
#include "catalog/rm_catalog_job.h"
#include "rom/rm_rom_loader.h"

#include <esp_heap_caps.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static void log_line(const char *line) { Serial.println(line); }

static void print_ram(const char *when) {
  Serial.printf("    free RAM %s: internal %u KB, PSRAM %u KB\n", when,
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}

static void scan(const char *label) {
  Serial.printf("\n[%s] Scanning %s/roms\n", label, HAL_STORAGE_ROOT);
  uint32_t t0 = millis();
  size_t n = rm_catalog_scan(HAL_STORAGE_ROOT, log_line);
  uint32_t ms = millis() - t0;
  if (!n) {
    Serial.printf("FAILED: %s\n", rm_catalog_error());
    return;
  }
  uint32_t games = 0;
  for (size_t i = 0; i < n; i++) games += rm_catalog_system(i)->game_count;
  Serial.printf("    %u systems, %lu games in %lu ms, catalog uses %u KB\n", (unsigned)n,
                (unsigned long)games, (unsigned long)ms, (unsigned)(rm_catalog_memory_used() / 1024));
  print_ram("after scan");
}

// The scan task as the launcher will run it: core 0, away from LVGL on
// core 1. 16 KB of stack, generous until this measures the real need.
static const uint32_t SCAN_STACK = 16384;
static volatile UBaseType_t s_scan_stack_left;  // bytes never touched (high-water mark)

static void scan_task(void *) {
  rm_catalog_job_run(HAL_STORAGE_ROOT);
  s_scan_stack_left = uxTaskGetStackHighWaterMark(nullptr);
  vTaskDelete(nullptr);
}

static void scan_in_task(const char *label) {
  Serial.printf("\n[%s] Scanning %s/roms in a task (as the launcher's splash does)\n", label, HAL_STORAGE_ROOT);
  rm_catalog_job_reset();
  s_scan_stack_left = 0;
  uint32_t t0 = millis();
  if (xTaskCreatePinnedToCore(scan_task, "rm_scan", SCAN_STACK, nullptr, 2, nullptr, 0) != pdPASS) {
    Serial.println("FAILED: couldn't create the scan task");
    return;
  }
  size_t n = 0;
  uint32_t polls = 0;
  char line[128];
  for (;;) {
    bool done = rm_catalog_job_done(&n);
    if (rm_catalog_job_status(line, sizeof(line))) Serial.printf("    > %s\n", line);
    if (done) break;
    polls++;
    delay(5);  // the splash's frame: LVGL would run here
  }
  uint32_t ms = millis() - t0;
  while (!s_scan_stack_left) delay(1);  // the task's last act, after done
  if (!n) {
    Serial.printf("FAILED: %s\n", rm_catalog_error());
    return;
  }
  Serial.printf("    %u systems in %lu ms; polled %lu times meanwhile (every 5 ms)\n", (unsigned)n,
                (unsigned long)ms, (unsigned long)polls);
  Serial.printf("    scan task stack: %lu of %lu bytes used\n", (unsigned long)(SCAN_STACK - s_scan_stack_left),
                (unsigned long)SCAN_STACK);
  print_ram("after scan");
}

static void print_systems() {
  Serial.println("\n[4] Top level of each system");
  for (size_t i = 0; i < rm_catalog_system_count(); i++) {
    const rm_system_t *s = rm_catalog_system(i);
    Serial.printf("\n  %s (%s) -- %lu games\n", s->info->name, s->dir, (unsigned long)s->game_count);
    uint32_t shown = s->top_count < 12 ? s->top_count : 12;
    for (uint32_t k = 0; k < shown; k++) {
      const rm_entry_t *e = &s->entries[k];
      if (e->is_folder) {
        Serial.printf("    [%s]  %lu games\n", e->name, (unsigned long)e->game_count);
      } else {
        Serial.printf("    %s%s\n", e->name, (*e->thumbnail || *e->image) ? "  [art]" : "");
      }
    }
    if (s->top_count > shown) Serial.printf("    ... and %lu more\n", (unsigned long)(s->top_count - shown));
  }
}

// First game in the system, depth-first through any folders.
static const rm_entry_t *first_game(const rm_system_t *s, uint32_t first, uint32_t count) {
  for (uint32_t i = first; i < first + count; i++) {
    const rm_entry_t *e = &s->entries[i];
    if (!e->is_folder) return e;
    if (const rm_entry_t *g = first_game(s, e->first_child, e->child_count)) return g;
  }
  return nullptr;
}

static void load_games() {
  Serial.println("\n[5] Loading the first game of each system");
  for (size_t i = 0; i < rm_catalog_system_count(); i++) {
    const rm_system_t *s = rm_catalog_system(i);
    const rm_entry_t *e = first_game(s, 0, s->top_count);
    if (!e) continue;
    char path[512];
    if (!rm_catalog_entry_path(s, e, path, sizeof(path))) continue;
    rm_rom_t rom;
    rm_rom_status_t st = rm_rom_load(path, s->info, 0, &rom);
    if (st != RM_ROM_OK) {
      Serial.printf("    %-12s %s: FAILED, %s\n", s->info->id, e->file, rm_rom_status_str(st));
      continue;
    }
    float kb = rom.size / 1024.0f;
    Serial.printf("    %-12s %s%s: %.0f KB, CRC %08lX, %lu ms (%.0f KB/s)\n", s->info->id, rom.name,
                  rom.from_zip ? " (unzipped)" : "", kb, (unsigned long)rom.crc32,
                  (unsigned long)rom.load_ms, rom.load_ms ? kb * 1000.0f / rom.load_ms : 0.0f);
    rm_rom_free(&rom);
  }
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.setTxTimeoutMs(0);  // never block on an unread port (DEVNOTES #12)
  Serial.printf("\nRetro_Metro catalog self-test, library %s\n", RETRO_METRO_VERSION);

  Serial.println("\n[1] Mounting the SD card");
  if (!hal_storage_card_present()) Serial.println("    card detect says no card -- trying anyway");
  if (!hal_storage_mount(true)) {
    Serial.printf("FAILED: %s\n", hal_storage_last_error());
    return;
  }
  print_ram("before scan");

  scan("2");
  scan_in_task("3");  // second pass: FAT directory sectors are cached now
  print_systems();
  load_games();
  Serial.println("\nDone.");
}

void loop() { delay(1000); }
