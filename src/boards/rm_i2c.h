// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#ifndef RM_I2C_H
#define RM_I2C_H

#include "driver/i2c_master.h"

// Returns the shared I2C0 master bus handle, initialising it on first call.
i2c_master_bus_handle_t rm_i2c_bus(int sda, int scl);

#endif  // RM_I2C_H
