/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Connection ESP32 -> L9963T. All pins in one place.
 *
 * Control pins that are strapped on your board (or not connected): L9963E::HARDWIRED.
 * The library then works without them:
 *   TXEN + BNE    fastest (waits for BNE instead of worst-case times)
 *   TXEN only     pipelined, last answer read without an extra frame
 *   neither       pipelined with one dummy frame per transaction
 *   ISOFREQ       needed to switch the chain to 2.66 Mbit/s (cfg isoFast())
 */
#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include <L9963E_ESP32.hpp>

#if defined(CONFIG_IDF_TARGET_ESP32S3)
/* ESP32-S3-DevKitC-1 */
#define PIN_SCK 12
#define PIN_MOSI 11     /* -> L9963T SDI */
#define PIN_MISO 13     /* <- L9963T SDO */
#define PIN_CS 10       /* -> L9963T NCS */
#define PIN_TXEN 4
#define PIN_BNE 5
#define PIN_ISOFREQ 6
#define PIN_TXAMP L9963E::HARDWIRED
#define PIN_DIS 7
#define PIN_FAULT 15
#else
/* ESP32 (WROOM, esp32dev): VSPI pins */
#define PIN_SCK 18
#define PIN_MOSI 23
#define PIN_MISO 19
#define PIN_CS 5
#define PIN_TXEN 25
#define PIN_BNE 26
#define PIN_ISOFREQ 27
#define PIN_TXAMP L9963E::HARDWIRED
#define PIN_DIS 32
#define PIN_FAULT 34    /* input-only pin, fine for FAULT */
#endif

static inline L9963E::Esp32Pins boardPins()
{
    L9963E::Esp32Pins p(PIN_SCK, PIN_MOSI, PIN_MISO, PIN_CS);
    p.txen = PIN_TXEN;
    p.bne = PIN_BNE;
    p.isofreq = PIN_ISOFREQ;
    p.txamp = PIN_TXAMP;
    p.dis = PIN_DIS;
    p.fault = PIN_FAULT;
    return p;
}

#endif /* BOARD_PINS_H */
