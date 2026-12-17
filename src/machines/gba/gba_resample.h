// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Converts the GBA core's audio rate (32768, 65536, ... Hz, the game chooses)
// to the output rate. Each output sample is the average of the input over its
// time span, which also damps what the lower rate cannot carry.
// Tested by extras/tools/gba_resample_test.

#pragma once

#include <stdint.h>

class GbaResampler {
 public:
  void reset() { sum_ = 0, fill_ = 0; }

  // Feeds one sample; calls emit(int16_t) for every output sample it completes.
  // One input sample lasts `out_rate` units of time, one output sample `in_rate`.
  template <typename Emit>
  void push(int16_t sample, uint32_t in_rate, uint32_t out_rate, Emit emit) {
    uint32_t left = out_rate;
    if (fill_ >= in_rate) reset();  // the rate has dropped
    while (left >= in_rate - fill_) {
      uint32_t part = in_rate - fill_;
      emit((int16_t)((sum_ + (int64_t)sample * part) / (int64_t)in_rate));
      left -= part;
      reset();
    }
    sum_ += (int64_t)sample * left;
    fill_ += left;
  }

 private:
  int64_t sum_ = 0;    // of the output sample in progress
  uint32_t fill_ = 0;  // how much of its time span is in
};
