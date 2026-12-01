// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The catalog scan on a thread of its own, so the splash keeps animating
// while the card is read. The scan doesn't touch LVGL; the splash (on the
// UI thread) polls this for the latest line to show and for the end.
//
// The platform owns the thread (the board: a FreeRTOS task; the preview: a
// std::thread) and runs rm_catalog_job_run() on it:
//
//   rm_catalog_job_reset();                    // UI thread, before starting the worker
//   start a worker that calls rm_catalog_job_run(root);
//   until rm_catalog_job_done(&n):             // UI thread
//     if (rm_catalog_job_status(line, sizeof line)) show it on the splash;
//     run LVGL;
//   join or forget the worker; the catalog (rm_catalog_*) is now the UI's.
//
// Nothing may read the catalog while a job runs. Board-agnostic.

#ifndef RM_CATALOG_JOB_H
#define RM_CATALOG_JOB_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Ready for a new job: not done, no status. UI thread, no job running.
void rm_catalog_job_reset(void);

// The worker's body: rm_catalog_scan(root), publishing each log line as the
// status, then done. Copies `root` before anything else.
void rm_catalog_job_run(const char *root);

// UI thread. True once, for each new status line since the last call (lines
// in between are skipped: the splash only shows the latest).
bool rm_catalog_job_status(char *out, size_t cap);

// UI thread. True when the scan has finished; `systems` (may be NULL) gets
// rm_catalog_scan()'s result.
bool rm_catalog_job_done(size_t *systems);

#ifdef __cplusplus
}
#endif

#endif  // RM_CATALOG_JOB_H
