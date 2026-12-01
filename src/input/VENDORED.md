<!--
SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
SPDX-License-Identifier: MIT
-->

# Vendored from Adafruit_Arcade_Machines

`usb_gamepad_decode.h` and `usb_gamepad_decode.cpp` are copied unchanged from
[adafruit/Adafruit_Arcade_Machines](https://github.com/adafruit/Adafruit_Arcade_Machines)
`src/input/` at commit e31bae5 (MIT). They are pure report
decoding with no USB stack, so the same code runs behind TinyUSB on the
Fruit Jam and behind ESP-IDF's USB host library here. Fix bugs upstream
first and copy them back, so the two projects don't drift apart.
