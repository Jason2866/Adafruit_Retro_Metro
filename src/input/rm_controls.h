// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Controller buttons -> each system's buttons, with the player's remaps.
//
// Two steps between a controller and a game:
//
//   1. The controller's buttons by POSITION (USB_PAD_SOUTH, ...) become the
//      launcher's buttons (RM_BTN_A, ...): rm_controls_from_pad(), with the
//      "Button layout" setting (input.layout): Nintendo puts A on the right
//      face button, Xbox on the bottom one. The menus use these too.
//
//   2. In a game, those become the system's own buttons: rm_controls_apply()
//      (the shared game loop does it each tick). Each system has a table
//      here: its buttons, named as on its controller, each with the
//      controller buttons that press it by default. The player can give any
//      of them another button, or none; that remap is per system and saved
//      in settings.json as "map.<system>.<button>": "<controller button>"
//      ("map.megadrive.a": "X"). No entry means the default.
//
// The cores read RM_BTN_* bits (rm_machine.h); a table entry's `bit` is the
// one that core reads for that button (the Genesis's A is RM_BTN_Y: the
// left of its three face buttons, where Y sits).
//
// Board-agnostic.

#ifndef RM_CONTROLS_H
#define RM_CONTROLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RM_CONTROL_DEFAULT 0xFFFFFFFFu  // rm_controls_set(): back to the table's default

typedef struct {
  const char *key;    // saved name: "a", "fire", "diff_l"
  const char *label;  // as on the system's controller: "A", "Button I", "Fire"
  uint32_t bit;       // the RM_BTN_* the core reads for it
  uint32_t def;       // the controller buttons (RM_BTN_*) that press it by default
} rm_control_t;

typedef struct {
  const char *system;  // Retro_Metro system id
  const char *name;    // "Genesis"
  const rm_control_t *controls;
  size_t count;
} rm_control_layout_t;

// The table for a system id ("nes", "snes", ...), NULL if it has none.
const rm_control_layout_t *rm_controls_for(const char *system);
size_t rm_controls_layout_count(void);
const rm_control_layout_t *rm_controls_layout(size_t i);

// The controller buttons that press control `i` of `system` now: the
// remap, else the default. 0: none.
uint32_t rm_controls_source(const char *system, size_t i);
bool rm_controls_is_default(const char *system, size_t i);
// `src`: one RM_BTN_* bit, 0 (no button), or RM_CONTROL_DEFAULT. True if it changed.
bool rm_controls_set(const char *system, size_t i, uint32_t src);
// Left/right in the remap menu: Default, each controller button, None.
void rm_controls_step(const char *system, size_t i, int dir);
// Every control of `system` back to its default. True if any changed.
bool rm_controls_reset(const char *system);
// "B", "None", "Default (A, R)".
void rm_controls_format(const char *system, size_t i, char *out, size_t cap);

// Held controller buttons (RM_BTN_*) -> the bits `system`'s core reads.
// A system with no table gets them unchanged.
uint32_t rm_controls_apply(const char *system, uint32_t held);

// "A", "Up", "Start" for one RM_BTN_* bit; "?" otherwise.
const char *rm_controls_button_name(uint32_t bit);
// The controller buttons in the remap menu's order (D-pad, face, shoulder,
// Start, Select), and how many.
extern const uint32_t RM_CONTROLS_BUTTONS[];
extern const size_t RM_CONTROLS_BUTTON_COUNT;

// A USB controller's buttons by position (USB_PAD_*, src/input/
// usb_gamepad_decode.h) -> RM_BTN_*, for `layout` (the input.layout
// setting: 0 Nintendo, 1 Xbox). Home becomes RM_BTN_MENU (the in-game
// menu); L2/R2 also press L/R.
uint32_t rm_controls_from_pad(uint32_t usb_pad, int layout);

#ifdef __cplusplus
}
#endif

#endif  // RM_CONTROLS_H
