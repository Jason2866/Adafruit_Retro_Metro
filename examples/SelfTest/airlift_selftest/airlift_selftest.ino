// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro AirLift self-test: Wi-Fi through the Metro ESP32-P4's ESP32-C6
// running Adafruit's AirLift firmware (nina-fw, board metro_p4_c6), the way
// the Fruit Jam uses its C6. The C6 does the networking; the P4 sends it
// commands over SPI (src/boards/metro_p4/net_metro_p4.cpp).
//
// Board: Tools > Board > Adafruit Metro ESP32-P4, USB Mode "Hardware CDC and
// JTAG", PSRAM Enabled. Open Serial Monitor at 115200.
//
// The C6 must have the AirLift firmware (it ships with Espressif's
// ESP-Hosted; see extras/DEVNOTES.md #70 for flashing it, and for going
// back). The network goes in /retro_metro/wifi.txt on the SD card:
//
//   ssid=MyNetwork
//   password=my password
//
// It checks, in order: the SD card; the C6 answers, and its firmware
// version; a scan; joining the network in wifi.txt; the time from the C6's
// NTP client; the card again. Internal RAM at each step (the console has
// ~130 KB free in the launcher and ~70 KB in a game). Then every 5 s: still
// connected, the signal, a card read.

#include <Retro_Metro.h>
#include "hal/rm_hal_net.h"
#include "hal/rm_hal_storage.h"

#include <dirent.h>
#include <stdio.h>
#include <time.h>
#include "esp_heap_caps.h"

static void mem(const char *what) {
  Serial.printf("  mem %-20s internal %4u KB free (largest block %3u KB), PSRAM %5u KB free\n", what,
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}

static bool card_ok(const char *when) {
  int n = 0;
  if (DIR *d = opendir("/sdcard/roms")) {
    while (readdir(d)) n++;
    closedir(d);
  }
  Serial.printf("  card %-19s %s (%d entries in /roms)\n", when, n ? "OK" : "FAILED", n);
  return n > 0;
}

static bool load_network(char *ssid, size_t scap, char *pass, size_t pcap) {
  FILE *f = fopen("/sdcard/retro_metro/wifi.txt", "r");
  if (!f) return false;
  char line[160];
  ssid[0] = pass[0] = 0;
  while (fgets(line, sizeof(line), f)) {
    line[strcspn(line, "\r\n")] = 0;
    if (!strncmp(line, "ssid=", 5)) snprintf(ssid, scap, "%s", line + 5);
    else if (!strncmp(line, "password=", 9)) snprintf(pass, pcap, "%s", line + 9);
  }
  fclose(f);
  return ssid[0] != 0;
}

static const char *status_name(hal_net_status_t s) {
  switch (s) {
    case HAL_NET_NO_MODULE: return "no module";
    case HAL_NET_IDLE: return "idle";
    case HAL_NET_CONNECTING: return "connecting";
    case HAL_NET_CONNECTED: return "connected";
    case HAL_NET_NO_SSID: return "network not found";
    case HAL_NET_FAILED: return "failed (password?)";
    case HAL_NET_LOST: return "connection lost";
  }
  return "?";
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  delay(3000);  // a monitor reopening after the reset catches the first lines
  Serial.println("\nRetro_Metro AirLift self-test");
  heap_caps_malloc_extmem_enable(0);  // as the console runs
  mem("at start");

  Serial.println("1. SD card");
  if (!hal_storage_mount(true)) {
    Serial.printf("  FAILED: %s\n", hal_storage_last_error());
    return;
  }
  card_ok("mounted");
  mem("card mounted");

  Serial.println("2. The C6 (AirLift)");
  t = millis();
  if (!hal_net_init()) {
    Serial.printf("  FAILED: %s\n", hal_net_last_error());
    return;
  }
  Serial.printf("  firmware %s, %lu ms\n", hal_net_firmware(), (unsigned long)(millis() - t));
  mem("C6 started");

  Serial.println("3. Scan");
  static hal_net_ap_t aps[20];
  t = millis();
  int n = hal_net_scan(aps, 20);
  if (n < 0) Serial.printf("  FAILED: %s\n", hal_net_last_error());
  else Serial.printf("  %d networks, %lu ms\n", n, (unsigned long)(millis() - t));
  for (int i = 0; i < n; i++)
    Serial.printf("  %4d dBm  ch %2u  %-4s %s\n", aps[i].rssi, aps[i].channel, aps[i].open ? "open" : "", aps[i].ssid);
  mem("after scan");

  char ssid[64], pass[96];
  if (!load_network(ssid, sizeof(ssid), pass, sizeof(pass))) {
    Serial.println("4. No /retro_metro/wifi.txt: not joining.");
    return;
  }
  Serial.printf("4. Join \"%s\"\n", ssid);
  t = millis();
  if (!hal_net_connect(ssid, pass)) {
    Serial.printf("  FAILED: %s\n", hal_net_last_error());
    return;
  }
  hal_net_status_t s;
  while ((s = hal_net_status()) == HAL_NET_CONNECTING || s == HAL_NET_IDLE) {
    if (millis() - t > 20000) break;
    delay(100);
  }
  if (s != HAL_NET_CONNECTED) {
    Serial.printf("  FAILED after %lu ms: %s\n", (unsigned long)(millis() - t), status_name(s));
    return;
  }
  char ip[20] = "";
  hal_net_ip(ip, sizeof(ip));
  Serial.printf("  connected in %lu ms: %s, %d dBm\n", (unsigned long)(millis() - t), ip, hal_net_rssi());
  mem("connected");

  Serial.println("5. Time (the C6's NTP)");
  int64_t now = 0;
  for (int i = 0; i < 40 && !(now = hal_net_time()); i++) delay(250);
  if (now) {
    time_t tt = (time_t)now;
    char buf[40];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", gmtime(&tt));
    Serial.printf("  %s\n", buf);
  } else {
    Serial.println("  not yet (NTP takes a few seconds after joining)");
  }

  Serial.println("6. Card with Wi-Fi up");
  card_ok("while connected");
  mem("done");
  Serial.println("Done. Every 5 s: Wi-Fi and the card.");
}

void loop() {
  static uint32_t last;
  if (millis() - last < 5000) return;
  last = millis();
  hal_net_status_t s = hal_net_status();
  int64_t now = s == HAL_NET_CONNECTED ? hal_net_time() : 0;
  char when[32] = "no time yet";
  if (now) {
    time_t tt = (time_t)now;
    strftime(when, sizeof(when), "%H:%M:%S UTC", gmtime(&tt));
  }
  Serial.printf("%6lus  %s %d dBm, %s\n", (unsigned long)(millis() / 1000), status_name(s),
                s == HAL_NET_CONNECTED ? hal_net_rssi() : 0, when);
  card_ok("");
}
