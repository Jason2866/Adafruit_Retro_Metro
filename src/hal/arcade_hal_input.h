// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// ArcadeHAL: input contract.
//
// A board backend exposes its physical buttons as a flat array of raw,
// already-debounced-or-not (board's choice) boolean levels, indexed by a
// board-defined constant (e.g. board_config_fruitjam.h's HAL_BTN_* enum).
// Which raw index means which *game* action (coin, shoot, joystick left...)
// is NOT decided here -- that mapping is inherently a one-off decision for
// a specific Machine+Board pairing, so it lives in the sketch (the SAMP
// composition root), not in this contract or in either library.
#ifndef ARCADE_HAL_INPUT_H
#define ARCADE_HAL_INPUT_H

// Retro_Metro: renamed to arcade_* so these never meet the board HAL's own
// hal_storage_mount(bool), hal_audio_init() (the I2S output) and friends.
// The machines' code still says hal_*; src/machines/arcade implements the
// arcade_* functions on top of Retro_Metro (zip members, the frame buffer,
// the audio ring, the launcher's buttons).
#define HAL_INPUT_BUTTON_COUNT arcade_HAL_INPUT_BUTTON_COUNT
#define hal_input_init arcade_input_init
#define hal_input_read arcade_input_read

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Number of raw buttons this board exposes. Board-defined.
extern const uint8_t HAL_INPUT_BUTTON_COUNT;

void hal_input_init(void);

// Reads raw button `index` (0..HAL_INPUT_BUTTON_COUNT-1). true = pressed.
// Active-low/pull-up handling, if any, is the board backend's concern.
bool hal_input_read(uint8_t index);

#ifdef __cplusplus
}
#endif

#endif
