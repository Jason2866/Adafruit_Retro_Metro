// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "boards/board_config.h"
#ifdef RM_BOARD_ESP32_P4_EV

// hal_net_* for the Espressif ESP32-P4-Function-EV-Board:
// Wi-Fi through the onboard ESP32-C6-MINI-1 over SDIO (ESP-Hosted), using
// arduino-esp32's WiFi / WiFiClient / WiFiClientSecure / WiFiServer.

#include "hal/rm_hal_net.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <WiFiServer.h>
#include <esp_heap_caps.h>
#include <freertos/task.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_hosted_os_abstraction.h"

namespace {

// The game owns core 1 alone (emulator + audio + presentation input), but
// ESP-Hosted creates all of its tasks (sdio_*, rpc_*, rpc_supp_cb, ...) with
// tskNO_AFFINITY, and IDF FreeRTOS has no API to pin a task after creation.
// g_hosted_osi_funcs is a plain global table, though: swapping its
// _h_thread_create before WiFi.mode() makes every hosted task land on core 0.
// Same allocation pattern as the port's hosted_thread_create (handle via
// malloc, StaticTask_t internal, stack PSRAM when configured), so
// hosted_thread_cancel() keeps working unchanged.
void *hosted_thread_create_core0(const char *tname, uint32_t tprio, uint32_t tstack_size,
                                 void (*start_routine)(void const *), void *sr_arg) {
  if (!start_routine) return nullptr;
  TaskHandle_t *thread_handle = (TaskHandle_t *)malloc(sizeof(TaskHandle_t));
  if (!thread_handle) return nullptr;
#if CONFIG_ESP_HOSTED_DFLT_TASK_FROM_SPIRAM
  StaticTask_t *task_buffer = (StaticTask_t *)heap_caps_calloc(1, sizeof(StaticTask_t), MALLOC_CAP_INTERNAL);
  StackType_t *thread_stack = (StackType_t *)heap_caps_malloc(tstack_size, MALLOC_CAP_SPIRAM);
  if (!task_buffer || !thread_stack) {
    heap_caps_free(task_buffer);
    heap_caps_free(thread_stack);
    free(thread_handle);
    return nullptr;
  }
  *thread_handle = xTaskCreateStaticPinnedToCore((void (*)(void *))start_routine, tname, tstack_size, sr_arg,
                                               tprio, thread_stack, task_buffer, 0);
  if (!*thread_handle) {
    heap_caps_free(thread_stack);
    heap_caps_free(task_buffer);
    free(thread_handle);
    return nullptr;
  }
#else
  if (xTaskCreatePinnedToCore((void (*)(void *))start_routine, tname, tstack_size, sr_arg, tprio,
                              thread_handle, 0) != pdPASS) {
    free(thread_handle);
    return nullptr;
  }
#endif
  return thread_handle;
}

const int MAX_SOCKS = 8;
const int MAX_SERVERS = 2;

struct SockSlot {
  bool used;
  bool tls;
  WiFiClient plain;
  WiFiClientSecure secure;
  WiFiClient *client() { return tls ? static_cast<WiFiClient *>(&secure) : &plain; }
};

SockSlot s_socks[MAX_SOCKS];
WiFiServer *s_servers[MAX_SERVERS] = {nullptr, nullptr};
bool s_wifi_started = false;
bool s_ok = false;
bool s_joining = false;
bool s_ntp_started = false;
char s_err[96] = "not started";

bool fail(const char *what) {
  snprintf(s_err, sizeof(s_err), "%s", what);
  return false;
}

int alloc_sock() {
  for (int i = 0; i < MAX_SOCKS; i++) {
    if (!s_socks[i].used) {
      s_socks[i].used = true;
      s_socks[i].tls = false;
      return i;
    }
  }
  return -1;
}

}  // namespace

bool hal_net_init(void) {
  s_ok = false;
  s_joining = false;
  if (!s_wifi_started) {
    g_hosted_osi_funcs._h_thread_create = hosted_thread_create_core0;
    if (!WiFi.mode(WIFI_STA)) {
      return fail("ESP-Hosted Wi-Fi init failed (C6 not responding?)");
    }
    s_wifi_started = true;
  }
  s_ok = true;
  snprintf(s_err, sizeof(s_err), "ok");
  return true;
}

const char *hal_net_last_error(void) { return s_err; }

void hal_net_off(void) {
  for (int i = 0; i < MAX_SOCKS; i++) {
    if (s_socks[i].used) hal_net_close(i);
  }
  for (int i = 0; i < MAX_SERVERS; i++) {
    if (s_servers[i]) {
      s_servers[i]->stop();
      delete s_servers[i];
      s_servers[i] = nullptr;
    }
  }
  // Keep WIFI_STA active: toggling WIFI_OFF -> WIFI_STA can wedge ESP-Hosted RPC.
  if (s_wifi_started) WiFi.disconnect(false);
  s_ok = false;
  s_joining = false;
  snprintf(s_err, sizeof(s_err), "off");
}

const char *hal_net_firmware(void) { return s_ok ? "esp-hosted" : ""; }

int hal_net_scan(hal_net_ap_t *out, int max) {
  if (!s_ok || !out || max <= 0) return -1;
  int n = WiFi.scanNetworks(false, false, false, 150);
  if (n < 0) {
    WiFi.scanDelete();
    fail("Wi-Fi scan failed");
    return -1;
  }
  int count = 0;
  for (int i = 0; i < n && count < max; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;
    bool dup = false;
    int8_t rssi = (int8_t)WiFi.RSSI(i);
    for (int j = 0; j < count; j++) {
      if (strncmp(out[j].ssid, ssid.c_str(), sizeof(out[j].ssid)) == 0) {
        if (rssi > out[j].rssi) {
          out[j].rssi = rssi;
          out[j].channel = (uint8_t)WiFi.channel(i);
          out[j].open = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
        }
        dup = true;
        break;
      }
    }
    if (dup) continue;
    snprintf(out[count].ssid, sizeof(out[count].ssid), "%s", ssid.c_str());
    out[count].rssi = rssi;
    out[count].channel = (uint8_t)WiFi.channel(i);
    out[count].open = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
    count++;
  }
  WiFi.scanDelete();
  // Sort strongest first.
  for (int i = 0; i < count; i++) {
    for (int j = i + 1; j < count; j++) {
      if (out[j].rssi > out[i].rssi) {
        hal_net_ap_t tmp = out[i];
        out[i] = out[j];
        out[j] = tmp;
      }
    }
  }
  return count;
}

bool hal_net_connect(const char *ssid, const char *password) {
  if (!s_ok || !ssid || !*ssid) return fail("no network name");
  s_joining = true;
  if (password && *password) WiFi.begin(ssid, password);
  else WiFi.begin(ssid);
  return true;
}

void hal_net_disconnect(void) {
  s_joining = false;
  if (s_ok) WiFi.disconnect(false);
}

hal_net_status_t hal_net_status(void) {
  if (!s_ok) return HAL_NET_NO_MODULE;
  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) {
    s_joining = false;
    if (!s_ntp_started) {
      configTime(0, 0, "pool.ntp.org", "time.nist.gov");
      s_ntp_started = true;
    }
    return HAL_NET_CONNECTED;
  }
  if (st == WL_NO_SSID_AVAIL) {
    s_joining = false;
    return HAL_NET_NO_SSID;
  }
  if (st == WL_CONNECT_FAILED) {
    s_joining = false;
    return HAL_NET_FAILED;
  }
  if (st == WL_CONNECTION_LOST) {
    s_joining = false;
    return HAL_NET_LOST;
  }
  if (s_joining || st == WL_IDLE_STATUS) return HAL_NET_CONNECTING;
  return HAL_NET_IDLE;
}

bool hal_net_ip(char *out, size_t cap) {
  if (!s_ok || !out || !cap || WiFi.status() != WL_CONNECTED) return false;
  IPAddress ip = WiFi.localIP();
  snprintf(out, cap, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  return true;
}

bool hal_net_ssid(char *out, size_t cap) {
  if (!s_ok || !out || !cap || WiFi.status() != WL_CONNECTED) return false;
  String s = WiFi.SSID();
  snprintf(out, cap, "%s", s.c_str());
  return true;
}

int hal_net_rssi(void) {
  static int s_last_rssi = 0;
  static uint32_t s_last_ms = 0;
  if (!s_ok || WiFi.status() != WL_CONNECTED) {
    s_last_rssi = 0;
    s_last_ms = 0;
    return 0;
  }
  uint32_t now = millis();
  if (!s_last_ms || now - s_last_ms >= 15000) {
    s_last_rssi = WiFi.RSSI();
    s_last_ms = now;
  }
  return s_last_rssi;
}

int64_t hal_net_time(void) {
  if (!s_ok || !s_ntp_started) return 0;
  time_t now = time(nullptr);
  return now > 1700000000 ? (int64_t)now : 0;
}

int hal_net_listen(uint16_t port) {
  if (!s_ok) return -1;
  for (int i = 0; i < MAX_SERVERS; i++) {
    if (!s_servers[i]) {
      s_servers[i] = new WiFiServer(port);
      s_servers[i]->begin();
      return i;
    }
  }
  return -1;
}

int hal_net_accept(int server) {
  if (!s_ok || server < 0 || server >= MAX_SERVERS || !s_servers[server]) return -1;
  WiFiClient c = s_servers[server]->accept();
  if (!c) return -1;
  int sock = alloc_sock();
  if (sock < 0) {
    c.stop();
    return -1;
  }
  s_socks[sock].tls = false;
  s_socks[sock].plain = c;
  return sock;
}

int hal_net_available(int sock) {
  if (!s_ok || sock < 0 || sock >= MAX_SOCKS || !s_socks[sock].used) return -1;
  WiFiClient *c = s_socks[sock].client();
  int avail = c->available();
  if (avail > 0) return avail;
  return c->connected() ? 0 : -1;
}

bool hal_net_connected(int sock) {
  if (!s_ok || sock < 0 || sock >= MAX_SOCKS || !s_socks[sock].used) return false;
  return s_socks[sock].client()->connected();
}

int hal_net_read(int sock, void *buf, size_t max) {
  if (!s_ok || sock < 0 || sock >= MAX_SOCKS || !s_socks[sock].used) return -1;
  WiFiClient *c = s_socks[sock].client();
  int avail = c->available();
  if (avail <= 0) return c->connected() ? 0 : -1;
  int want = (int)max < avail ? (int)max : avail;
  return c->read((uint8_t *)buf, want);
}

int hal_net_write(int sock, const void *buf, size_t n) {
  if (!s_ok || sock < 0 || sock >= MAX_SOCKS || !s_socks[sock].used) return -1;
  WiFiClient *c = s_socks[sock].client();
  size_t written = c->write((const uint8_t *)buf, n);
  return written == n ? (int)written : -1;
}

void hal_net_close(int sock) {
  if (sock < 0 || sock >= MAX_SOCKS || !s_socks[sock].used) return;
  s_socks[sock].client()->stop();
  s_socks[sock].used = false;
}

int hal_net_open(const char *host, uint16_t port, bool tls) {
  if (!s_ok || !host || !*host) return fail("Wi-Fi is off"), -1;
  int sock = alloc_sock();
  if (sock < 0) return fail("no free socket"), -1;
  s_socks[sock].tls = tls;
  if (tls) {
    s_socks[sock].secure.setInsecure();
    if (!s_socks[sock].secure.connect(host, port, 30000)) {
      s_socks[sock].used = false;
      return fail("couldn't make a secure connection"), -1;
    }
  } else {
    if (!s_socks[sock].plain.connect(host, port, 15000)) {
      s_socks[sock].used = false;
      return fail("couldn't connect"), -1;
    }
  }
  return sock;
}

#endif  // RM_BOARD_ESP32_P4_EV
