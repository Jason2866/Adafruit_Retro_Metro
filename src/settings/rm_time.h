// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Local time: the time zones the "Time zone" setting offers (each a POSIX
// TZ rule, so daylight saving changes over by itself), and the clock's
// text. The time itself comes from the network (rm_net_now(): the
// co-processor's NTP client); the board has no clock of its own, so it is
// unknown until Wi-Fi has joined. Board-agnostic.

#ifndef RM_TIME_H
#define RM_TIME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The zones' names, NULL-terminated: the setting's choices.
extern const char *const RM_TIME_ZONES[];

// Makes zone `index` the local time (TZ, for localtime() and the SD card's
// file times).
void rm_time_set_zone(int index);

// Seconds since 1970 as local text: "8:41 PM" or "20:41"; with `date`,
// "Mon Nov 23, 8:41 PM". "" if `when` is 0 (not known).
void rm_time_format(int64_t when, bool h24, bool date, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif  // RM_TIME_H
