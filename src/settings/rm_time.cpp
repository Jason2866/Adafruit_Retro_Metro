// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// See rm_time.h.

#include "settings/rm_time.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

namespace {

struct Zone {
  const char *name;
  const char *tz;  // POSIX: std offset (west positive) [dst [offset],start,end]
};

// West to east. Names for where people are, not abbreviations.
const Zone ZONES[] = {
  {"UTC", "UTC0"},
  {"Hawaii", "HST10"},
  {"Alaska", "AKST9AKDT,M3.2.0,M11.1.0"},
  {"US Pacific", "PST8PDT,M3.2.0,M11.1.0"},
  {"Arizona", "MST7"},
  {"US Mountain", "MST7MDT,M3.2.0,M11.1.0"},
  {"US Central", "CST6CDT,M3.2.0,M11.1.0"},
  {"US Eastern", "EST5EDT,M3.2.0,M11.1.0"},
  {"Atlantic (Halifax)", "AST4ADT,M3.2.0,M11.1.0"},
  {"Brazil (Sao Paulo)", "<-03>3"},
  {"UK, Ireland, Portugal", "GMT0BST,M3.5.0/1,M10.5.0"},
  {"Central Europe", "CET-1CEST,M3.5.0,M10.5.0/3"},
  {"Eastern Europe", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
  {"Moscow, Istanbul", "<+03>-3"},
  {"Dubai", "<+04>-4"},
  {"India", "IST-5:30"},
  {"China, Singapore", "CST-8"},
  {"Australia West (Perth)", "AWST-8"},
  {"Japan, Korea", "JST-9"},
  {"Australia Central (Adelaide)", "ACST-9:30ACDT,M10.1.0,M4.1.0/3"},
  {"Australia East (Sydney)", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
  {"New Zealand", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
};
const int N = sizeof(ZONES) / sizeof(ZONES[0]);

}  // namespace

const char *const RM_TIME_ZONES[N + 1] = {
  ZONES[0].name,  ZONES[1].name,  ZONES[2].name,  ZONES[3].name,  ZONES[4].name,  ZONES[5].name,
  ZONES[6].name,  ZONES[7].name,  ZONES[8].name,  ZONES[9].name,  ZONES[10].name, ZONES[11].name,
  ZONES[12].name, ZONES[13].name, ZONES[14].name, ZONES[15].name, ZONES[16].name, ZONES[17].name,
  ZONES[18].name, ZONES[19].name, ZONES[20].name, ZONES[21].name, nullptr,
};
static_assert(N == 22, "RM_TIME_ZONES lists every zone");

void rm_time_set_zone(int index) {
  if (index < 0 || index >= N) index = 0;
  setenv("TZ", ZONES[index].tz, 1);
  tzset();
}

void rm_time_format(int64_t when, bool h24, bool date, char *out, size_t cap) {
  if (!cap) return;
  out[0] = 0;
  if (!when) return;
  time_t t = (time_t)when;
  struct tm lt;
  localtime_r(&t, &lt);
  char clock[16];
  if (h24) snprintf(clock, sizeof(clock), "%02d:%02d", lt.tm_hour, lt.tm_min);
  else snprintf(clock, sizeof(clock), "%d:%02d %s", (lt.tm_hour + 11) % 12 + 1, lt.tm_min, lt.tm_hour < 12 ? "AM" : "PM");
  if (!date) {
    snprintf(out, cap, "%s", clock);
    return;
  }
  char day[16];
  strftime(day, sizeof(day), "%a %b", &lt);
  snprintf(out, cap, "%s %d, %s", day, lt.tm_mday, clock);  // "Mon Nov 23, 8:41 PM"
}
