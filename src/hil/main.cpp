// SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// App "hil": the hardware-in-the-loop suite of l9963e-lib (test/hil/test_hil.c, 14 Unity tests,
// about 2.5 minutes) on the ESP32. scripts/hil_sources.py compiles test_hil.c, hil_common.c and
// Unity from the l9963e-lib checkout in .pio/libdeps.
//
// Runs 3 s after reset, again on key 'r'. Two tests ask the operator (">>> seen? [y/n]"):
// answer with y or n in the serial monitor, or let tools/run.py relay the question.
// Unity ends with "N Tests M Failures K Ignored" and "OK" / "FAIL".
// Non-destructive: no NVM write; the chain is left asleep.

#include "app_common.h"

extern "C" {
#include "hil.h"
int hil_run(void);
}

static l9963e_esp32_t s_port;
static bool s_port_ok = false;

extern "C" const l9963e_port_t *hil_port(void)
{
    if (!s_port_ok) {
        const L9963E::Esp32Pins p = boardPins();
        l9963e_esp32_cfg_t hw;
        l9963e_esp32_cfg_default(&hw);
        hw.pin_sck = p.sck;
        hw.pin_mosi = p.mosi;
        hw.pin_miso = p.miso;
        hw.pin_cs = p.cs;
        hw.pin_txen = p.txen;
        hw.pin_bne = p.bne;
        hw.pin_isofreq = p.isofreq;
        hw.pin_txamp = p.txamp;
        hw.pin_dis = p.dis;
        hw.pin_fault = p.fault;
        const esp_err_t e = l9963e_esp32_init(&s_port, &hw);
        OUT("ESP32 port init: esp_err %d\n", (int)e);
        s_port_ok = (e == ESP_OK);
    }
    return l9963e_esp32_port(&s_port); // NULL -> l9963e_init fails -> every test fails visibly
}

extern "C" void hil_prepare(void)
{
    // The stack cannot be power-cycled from here; every test starts with l9963e_init() and a
    // full wake-up/addressing, and the previous test left the chain asleep or awake - both work.
}

extern "C" void hil_putc(int c) { app_putc(c); }

extern "C" int hil_getc(void)
{
    int c;
    while ((c = app_getc()) < 0) {
        app_sleep_ms(10);
    }
    return c;
}

static void runSuite()
{
    OUT("\n==== l9963e-lib HIL suite: %u devices, cells 0x%04X ====\n", HIL_N_DEVICES, HIL_CELL_MASK);
    const int failures = hil_run();
    OUT("HIL RESULT: %s (%d failures)\npress 'r' to run again\n", failures == 0 ? "PASS" : "FAIL", failures);
}

static void step(uint32_t &ms, bool &done)
{
    const int c = app_getc();
    if ((!done && ms >= 3000) || c == 'r') {
        done = true;
        runSuite();
    }
    ms += 50;
    app_sleep_ms(50);
}

#ifdef ARDUINO
static uint32_t s_ms = 0;
static bool s_done = false;
void setup()
{
    app_serial_begin();
    OUT("HIL suite starts in 3 s (or press 'r')\n");
}
void loop() { step(s_ms, s_done); }
#else
extern "C" void app_main(void)
{
    uint32_t ms = 0;
    bool done = false;
    OUT("HIL suite starts in 3 s (or press 'r')\n");
    for (;;) {
        step(ms, done);
    }
}
#endif
