// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro microSD self-test: 4-bit SDMMC on the Metro ESP32-P4.
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and
// JTAG", PSRAM Enabled. Open Serial Monitor at 115200.
//
//   1. Card detect: prints GPIO45 live for 10 s -- pull the card out and put
//      it back so we learn which level means "inserted"
//   2. Mount at 20 MHz, report card type and size
//   3. List the card's top level and the Retro_Metro folders (/roms/<system>)
//   4. Speed: write then read back a 4 MB file at 20 MHz and at 40 MHz,
//      checking every byte. The file is deleted afterwards; nothing else on
//      the card is touched.

#include <Retro_Metro.h>
#include <SD_MMC.h>

#define TEST_FILE   "/retro_metro_selftest.bin"
#define TEST_BYTES  (4u * 1024u * 1024u)
#define CHUNK_BYTES (32u * 1024u)

static uint8_t *chunk;

static void card_detect_watch() {
  Serial.println("\n[1] Card detect (GPIO45, internal pull-up) -- 10 s.");
  Serial.println("    Remove the card and re-insert it now:");
  int last = -1;
  uint32_t t0 = millis();
  while (millis() - t0 < 10000) {
    int v = hal_storage_detect_raw();
    if (v != last) {
      Serial.printf("    %5lu ms  GPIO45 = %d\n", (unsigned long)(millis() - t0), v);
      last = v;
    }
    delay(5);
  }
  Serial.println("    The level shown while the card is IN goes in board_config_metro_p4.h");
  Serial.println("    as METRO_P4_SD_DETECT_INSERTED_LEVEL. Make sure the card is in now.");
  delay(1500);
}

static const char *type_name(uint8_t t) {
  switch (t) {
    case CARD_MMC: return "MMC";
    case CARD_SD: return "SDSC";
    case CARD_SDHC: return "SDHC/SDXC";
    default: return "unknown";
  }
}

static void list_dir(const char *path, int max_entries) {
  File dir = SD_MMC.open(path);
  if (!dir || !dir.isDirectory()) {
    Serial.printf("    %s: (missing)\n", path);
    return;
  }
  Serial.printf("    %s:\n", path);
  int n = 0;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    if (n++ < max_entries) {
      if (f.isDirectory()) Serial.printf("      [%s]\n", f.name());
      else Serial.printf("      %-40s %10lu\n", f.name(), (unsigned long)f.size());
    }
    f.close();
  }
  if (n > max_entries) Serial.printf("      ... %d more\n", n - max_entries);
  if (n == 0) Serial.println("      (empty)");
}

static bool speed_test(bool high_speed) {
  Serial.printf("\n[4%s] %s MHz: write + verify %u KB\n", high_speed ? "b" : "a",
                high_speed ? "40" : "20", TEST_BYTES / 1024);
  hal_storage_unmount();
  if (!hal_storage_mount(high_speed)) {
    Serial.printf("    mount failed: %s\n", hal_storage_last_error());
    return false;
  }

  File f = SD_MMC.open(TEST_FILE, FILE_WRITE);
  if (!f) {
    Serial.println("    could not create the test file (card write-protected?)");
    return false;
  }
  uint32_t t0 = micros();
  for (uint32_t off = 0; off < TEST_BYTES; off += CHUNK_BYTES) {
    for (uint32_t i = 0; i < CHUNK_BYTES; i += 4) *(uint32_t *)(chunk + i) = off + i;
    if (f.write(chunk, CHUNK_BYTES) != CHUNK_BYTES) {
      Serial.println("    short write (card full?)");
      f.close();
      SD_MMC.remove(TEST_FILE);
      return false;
    }
  }
  f.close();
  uint32_t wus = micros() - t0;

  f = SD_MMC.open(TEST_FILE, FILE_READ);
  bool ok = (bool)f;
  t0 = micros();
  for (uint32_t off = 0; ok && off < TEST_BYTES; off += CHUNK_BYTES) {
    if (f.read(chunk, CHUNK_BYTES) != (int)CHUNK_BYTES) {
      Serial.println("    short read");
      ok = false;
      break;
    }
    for (uint32_t i = 0; i < CHUNK_BYTES; i += 4) {
      if (*(uint32_t *)(chunk + i) != off + i) {
        Serial.printf("    DATA MISMATCH at byte %lu\n", (unsigned long)(off + i));
        ok = false;
        break;
      }
    }
  }
  uint32_t rus = micros() - t0;
  if (f) f.close();
  SD_MMC.remove(TEST_FILE);

  float mb = TEST_BYTES / (1024.0f * 1024.0f);
  Serial.printf("    write %.2f MB/s, read+verify %.2f MB/s, data %s\n", mb / (wus / 1e6f),
                mb / (rus / 1e6f), ok ? "OK" : "BAD");
  Serial.printf("    (a 4 MB SNES ROM would load in about %.1f s at this read speed)\n",
                rus / 1e6f);
  return ok;
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.printf("\nRetro_Metro microSD self-test, library %s\n", RETRO_METRO_VERSION);

  chunk = (uint8_t *)heap_caps_malloc(CHUNK_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!chunk) {
    Serial.println("no DMA-capable RAM for the test buffer");
    return;
  }

  card_detect_watch();

  Serial.println("\n[2] Mount (4-bit, 20 MHz)");
  if (!hal_storage_mount(false)) {
    Serial.printf("    FAILED: %s\n", hal_storage_last_error());
    Serial.println("    Card in? Formatted FAT32 (32 GB and under) or exFAT?");
    return;
  }
  Serial.printf("    %s, %llu MB card, %llu MB used of %llu MB\n", type_name(SD_MMC.cardType()),
                SD_MMC.cardSize() / (1024 * 1024), SD_MMC.usedBytes() / (1024 * 1024),
                SD_MMC.totalBytes() / (1024 * 1024));

  Serial.println("\n[3] Card contents");
  list_dir("/", 30);
  list_dir("/roms", 30);

  bool ok20 = speed_test(false);
  bool ok40 = speed_test(true);
  hal_storage_unmount();

  Serial.printf("\nDone: 20 MHz %s, 40 MHz %s.\n", ok20 ? "OK" : "FAILED", ok40 ? "OK" : "FAILED");
  if (ok20 && !ok40) Serial.println("40 MHz failed: keep BOARD_MAX_SDMMC_FREQ at the default.");
}

void loop() {}
