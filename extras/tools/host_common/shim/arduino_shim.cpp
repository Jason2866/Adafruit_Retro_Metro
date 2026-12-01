// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// The one definition shim/Arduino.h needs, for host builds of the arcade
// machines (they print through Serial).
#include "Arduino.h"

HostSerial Serial;
