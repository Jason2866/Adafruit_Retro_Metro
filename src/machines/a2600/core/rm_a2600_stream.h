// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Retro_Metro: libretro's file streams, which KidVid.cxx uses (it declares
// rfopen/rfclose/rfseek/rfgetc itself), on plain stdio. The functions are in
// ../rm_a2600.cpp.
#ifndef RM_A2600_STREAM_H
#define RM_A2600_STREAM_H
#include <stdio.h>
typedef FILE RFILE;
#endif
