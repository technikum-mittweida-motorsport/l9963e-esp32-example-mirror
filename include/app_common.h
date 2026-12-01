// SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by all apps of this project: chain configuration and serial helpers for
// Arduino and ESP-IDF.
#ifndef APP_COMMON_H
#define APP_COMMON_H

#include <stdio.h>

#include <L9963E_ESP32.hpp>

#include "board_pins.h"

#ifdef ARDUINO
#include <Arduino.h>
#define OUT(...) Serial.printf(__VA_ARGS__)
static inline void app_serial_begin() { Serial.begin(115200); delay(300); }
static inline int app_getc() { return Serial.available() ? Serial.read() : -1; } // -1 = nothing
static inline void app_sleep_ms(uint32_t ms) { delay(ms); }
static inline void app_putc(int c) { Serial.write(static_cast<uint8_t>(c)); }
#else
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define OUT(...) printf(__VA_ARGS__)
static inline void app_serial_begin() {}
static inline int app_getc() { const int c = getchar(); return (c == EOF) ? -1 : c; }
static inline void app_sleep_ms(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
static inline void app_putc(int c) { putchar(c); }
#endif

// ---- the chain under test: set in platformio.ini ([env] build_flags) ----------------------
#ifndef CHAIN_N_DEVICES
#define CHAIN_N_DEVICES 2      // L9963E in the chain
#endif
#ifndef CHAIN_CELL_MASK
#define CHAIN_CELL_MASK 0x3FFF // bit n = cell n+1 connected
#endif
#ifndef CHAIN_CELL_MIN_MV
#define CHAIN_CELL_MIN_MV 2000 // plausible range of the cells / cell simulator
#endif
#ifndef CHAIN_CELL_MAX_MV
#define CHAIN_CELL_MAX_MV 4500
#endif

static inline L9963E::Config chainConfig()
{
    return L9963E::Config()
        .devices(CHAIN_N_DEVICES)
        .cells(CHAIN_CELL_MASK)
        .vcellLimits(CHAIN_CELL_MIN_MV, CHAIN_CELL_MAX_MV)
        .vtref(L9963E_VTREF_ON); // VTREF on: GPIO/NTC measurements
}

/// "BNE", "TXEN" or "none": the answer strategy the pins allow
static inline const char *linkStrategy(const l9963e_esp32_cfg_t &hw)
{
    if (hw.pin_txen >= 0 && hw.pin_bne >= 0) {
        return "BNE (event driven)";
    }
    return hw.pin_txen >= 0 ? "TXEN (pipelined)" : "none (pipelined + dummy frame)";
}

#endif // APP_COMMON_H
