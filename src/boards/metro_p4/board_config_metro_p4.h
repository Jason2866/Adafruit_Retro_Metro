// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Adafruit Metro ESP32-P4 Hydra: every pin and power fact the Retro_Metro
// board layer needs, in one place. Arduino pin numbers ARE raw P4 GPIO
// numbers on this board, so these values are both.
//
// Most of these duplicate the board variant's pins_arduino.h on purpose: the
// variant is still a local bring-up file (extras/board_support/), and the
// library should not break when its names change on the way upstream.

#ifndef BOARD_CONFIG_METRO_P4_H
#define BOARD_CONFIG_METRO_P4_H

#include "sdkconfig.h"  // CONFIG_IDF_TARGET_*, CONFIG_ESP32P4_SELECTS_REV_LESS_V3

// ---- Board guard ---------------------------------------------------------
// The generic "ESP32P4 Dev Module" variant defines GPIO45 as an active-LOW SD
// power pin and drives it as an output. On the Metro, GPIO45 is the microSD
// card-detect switch, so building for the generic board fights the switch.
// Refuse to build unless the Metro variant is selected.
#if !defined(ARDUINO_ADAFRUIT_METRO_ESP32P4)
#error "Select Tools > Board > Adafruit Metro ESP32-P4. See extras/board_support/README.md -- the generic ESP32P4 Dev Module drives GPIO45 (the Metro's card detect) as an output."
#endif

#if !defined(CONFIG_IDF_TARGET_ESP32P4)
#error "Retro_Metro targets the ESP32-P4 only."
#endif

// ---- I2C (shared: Metro header, STEMMA QT, CSI and DSI connectors) -------
// The Pi Touch Display 2's panel MCU (0x45) and GT911 touch (0x5D), and the
// LT8912B DSI-to-HDMI bridge, all live on this one bus.
#define METRO_P4_I2C_SDA 33
#define METRO_P4_I2C_SCL 32

// ---- DSI connector -------------------------------------------------------
// The 22-pin DSI connector carries two data lanes. Its two GPIOs mean
// different things depending on what is plugged in:
//  * Pi Touch Display 2: unused. The display has its own MCU (I2C 0x45)
//    that owns LCD reset, touch power and the backlight.
//  * LT8912B DSI-to-HDMI: GPIO19 is HPD_N (hot-plug detect, an INPUT).
//    Never drive it on an HDMI build.
#define METRO_P4_DSI_RESET     20
#define METRO_P4_DSI_BACKLIGHT 19  // HPD_N on the LT8912B adapter
#define METRO_P4_DSI_LANES     2

// Power for the MIPI D-PHY: the P4's on-chip LDO_VO3 at 2.5 V, as in
// Espressif's reference design. Confirmed on hardware (DEVNOTES #7).
#define METRO_P4_DSI_PHY_LDO_CHAN       3
#define METRO_P4_DSI_PHY_LDO_VOLTAGE_MV 2500

// ---- microSD (4-bit SDMMC, slot 0, GPIO39-44) ----------------------------
// The pins, slot and LDO power channel come from the variant
// (BOARD_HAS_SDMMC / BOARD_SDMMC_SLOT / BOARD_SDMMC_POWER_CHANNEL), which
// SD_MMC reads directly. Only card detect is ours to handle.
#define METRO_P4_SD_DETECT 45                // switch to GND when a card is in
#define METRO_P4_SD_DETECT_INSERTED_LEVEL 0  // measured: LOW = card in (DEVNOTES #8)

// ---- I2S audio: MAX98357 stereo breakout ---------------------------------
// The board has no fixed audio pins; the P4 GPIO matrix can route I2S to any
// GPIO. Chosen to leave D0/D1 (header UART) free and keep D13 (LED) last.
#define METRO_P4_I2S_BCLK 2  // D2
#define METRO_P4_I2S_LRC  3  // D3
#define METRO_P4_I2S_DIN  4  // D4
// The same I2S signals also go to the LT8912B HDMI adapter's I2S header
// when the HDMI adapter is the display (audio_metro_p4.cpp).
#define METRO_P4_HDMI_I2S_BCLK 49  // A0 -> BCK
#define METRO_P4_HDMI_I2S_LRC  50  // A1 -> LRC
#define METRO_P4_HDMI_I2S_DIN  51  // A2 -> DIN

// ---- ESP32-C6 co-processor: AirLift (nina-fw board metro_p4_c6) -----------
// SPI over the traces wired for SDIO (P4 GPIO -> C6 IO, from the schematic):
#define METRO_P4_C6_SCK    34  // SDIO CLK -> C6 IO19 (a P4 strapping pin; the C6 only reads it)
#define METRO_P4_C6_MOSI   36  // SDIO CMD -> C6 IO18 (a P4 strapping pin; the C6 only reads it)
#define METRO_P4_C6_MISO   31  // SDIO D0  <- C6 IO20
#define METRO_P4_C6_READY  30  // SDIO D1  <- C6 IO21: low when it can take a command
#define METRO_P4_C6_CS     28  // SDIO D3  -> C6 IO23: held low at reset for Bluetooth
#define METRO_P4_C6_ENABLE 47  // C6 EN (10K pull-up): low resets it
#define METRO_P4_C6_BOOT   46  // C6 IO9 (10K pull-up): low at reset for its ROM loader

// ---- USB host (USB-A, high-speed OTG) ------------------------------------
#define METRO_P4_USB_HOST_POWER 14  // software-controlled VBUS for the USB-A port

// ---- Misc ----------------------------------------------------------------
#define METRO_P4_NEOPIXEL 23
#define METRO_P4_LED      13
#define METRO_P4_BOOT_BTN 35

#endif  // BOARD_CONFIG_METRO_P4_H
