// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// rm_catalog_job: the catalog scan on a worker thread, polled from another,
// as the splash does it. Built with ThreadSanitizer (build.sh) as well.
//
//   catalog_job_test <card root>
//
// Scans the card once directly for a reference, then 20 times on a worker
// thread while this thread polls status and done in a tight loop, checking
// each result is identical to the reference (every system, every entry's
// path, name and links). Then a root with no /roms: done, 0 systems.

#include <stdio.h>
#include <string.h>

#include <string>
#include <thread>

#include "catalog/rm_catalog.h"
#include "catalog/rm_catalog_job.h"

static int g_fails = 0;
#define CHECK(c, ...)                         \
  do {                                        \
    if (!(c)) {                               \
      printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      printf(__VA_ARGS__);                    \
      printf("\n");                           \
      g_fails++;                              \
    }                                         \
  } while (0)

// Everything the launcher reads from the catalog, as one string.
static std::string fingerprint() {
  std::string f;
  for (size_t i = 0; i < rm_catalog_system_count(); i++) {
    const rm_system_t *s = rm_catalog_system(i);
    f += s->info->id;
    f += '|';
    f += s->dir;
    f += '|' + std::to_string(s->entry_count) + '|' + std::to_string(s->top_count) + '|' +
         std::to_string(s->game_count) + '\n';
    for (uint32_t k = 0; k < s->entry_count; k++) {
      const rm_entry_t &e = s->entries[k];
      f += e.path;
      f += '|';
      f += e.name;
      f += '|';
      f += e.image;
      f += '|' + std::to_string(e.parent) + '|' + std::to_string(e.first_child) + '|' +
           std::to_string(e.child_count) + '\n';
    }
  }
  return f;
}

// One job, polled as the splash does. Returns the systems found.
static size_t run_job(const char *root, unsigned *lines, unsigned *polls) {
  rm_catalog_job_reset();
  char line[128];
  CHECK(!rm_catalog_job_done(nullptr), "done right after reset");
  CHECK(!rm_catalog_job_status(line, sizeof(line)), "a status right after reset");
  std::thread worker(rm_catalog_job_run, root);
  size_t n = 0;
  *lines = *polls = 0;
  for (;;) {
    bool done = rm_catalog_job_done(&n);
    if (rm_catalog_job_status(line, sizeof(line))) {
      ++*lines;
      CHECK(line[0], "an empty status line");
    }
    if (done) break;
    ++*polls;
  }
  worker.join();
  return n;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s <card root>\n", argv[0]);
    return 2;
  }
  const char *root = argv[1];

  size_t ref_n = rm_catalog_scan(root, nullptr);
  std::string ref = fingerprint();
  printf("reference: %zu systems, %zu bytes of fingerprint\n", ref_n, ref.size());
  CHECK(ref_n > 0, "no systems on %s: %s", root, rm_catalog_error());

  const int RUNS = 20;
  for (int r = 0; r < RUNS; r++) {
    unsigned lines, polls;
    size_t n = run_job(root, &lines, &polls);
    CHECK(n == ref_n, "run %d: %zu systems, expected %zu", r, n, ref_n);
    CHECK(fingerprint() == ref, "run %d: the catalog differs from the reference", r);
    CHECK(lines >= 1, "run %d: no status lines", r);
    if (r == 0) printf("job: %zu systems, %u status lines seen, %u polls while scanning\n", n, lines, polls);
  }
  printf("%d threaded scans identical to the reference\n", RUNS);

  // A root with no /roms: the job still finishes, with nothing.
  unsigned lines, polls;
  size_t n = run_job("/nonexistent-retro-metro-root", &lines, &polls);
  CHECK(n == 0, "missing root: %zu systems", n);
  CHECK(rm_catalog_job_done(nullptr), "missing root: not done");

  if (g_fails) {
    printf("%d FAILED\n", g_fails);
    return 1;
  }
  printf("all passed\n");
  return 0;
}
