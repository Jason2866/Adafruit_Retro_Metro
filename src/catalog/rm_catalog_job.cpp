// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// See rm_catalog_job.h.
//
// The status line is a small buffer under a mutex: the scan writes a line a
// system (a few dozen in all), the UI reads it once a frame, and either side
// holds the lock only to copy ~100 bytes. `done` is published with release
// after the scan returns, so once the UI sees it (acquire), everything the
// scan built (rm_catalog's vectors) is visible on the UI's core too.

#include "catalog/rm_catalog_job.h"

#include <stdio.h>
#include <string.h>

#include <atomic>
#include <mutex>
#include <string>

#include "catalog/rm_catalog.h"

namespace {

std::mutex g_lock;
char g_status[128];
unsigned g_status_seq, g_seen_seq;  // g_status_seq under the lock; g_seen_seq UI only
std::atomic<bool> g_done{false};
size_t g_systems;  // written before g_done (release)

void on_line(const char *line) {
  std::lock_guard<std::mutex> l(g_lock);
  snprintf(g_status, sizeof(g_status), "%s", line);
  g_status_seq++;
}

}  // namespace

void rm_catalog_job_reset(void) {
  std::lock_guard<std::mutex> l(g_lock);
  g_status[0] = 0;
  g_status_seq = g_seen_seq = 0;
  g_systems = 0;
  g_done.store(false, std::memory_order_relaxed);
}

void rm_catalog_job_run(const char *root) {
  std::string r(root ? root : "");
  g_systems = rm_catalog_scan(r.c_str(), on_line);
  g_done.store(true, std::memory_order_release);
}

bool rm_catalog_job_status(char *out, size_t cap) {
  std::lock_guard<std::mutex> l(g_lock);
  if (g_status_seq == g_seen_seq) return false;
  g_seen_seq = g_status_seq;
  snprintf(out, cap, "%s", g_status);
  return true;
}

bool rm_catalog_job_done(size_t *systems) {
  if (!g_done.load(std::memory_order_acquire)) return false;
  if (systems) *systems = g_systems;
  return true;
}
