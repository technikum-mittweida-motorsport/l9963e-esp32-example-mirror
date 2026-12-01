// SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// App "ring": dual access ring - a second L9963T at the ISOH port of the last device
// (pins RING_PIN_* in include/board_pins.h, l9963e-lib docs/ring.md).
//
//  - After reset: start with both transceivers, then once per second a ring check, a
//    conversion of all devices and one status line. "EVENT ..." lines when the ring opens
//    or closes. Pull a cable while it runs: the measurements keep coming (failover).
//  - Key 't': guided cable test. The operator opens and closes every cable in turn, the app
//    checks failover, the reported position and the way back; PASS/FAIL per step, last line
//    "RINGTEST RESULT: PASS (n/m)" (tools/run.py ring relays the questions).
//  - Key 'c': ring check now, 's': statistics, 'r': restart the chain.

#include "app_common.h"

static L9963E::Esp32Chain bms(boardPins(), chainConfig());

static const uint32_t ALL_DEVICES = (1u << CHAIN_N_DEVICES) - 1u;

// ---- helpers ------------------------------------------------------------------------------

static bool start()
{
    bms.ring(boardRingPins()); // switches Config::dualRing() on
    const L9963E::Status st = bms.begin();
    const l9963e_esp32_cfg_t &hw = bms.hw();
    const l9963e_esp32_cfg_t top = bms.topConfig();
    OUT("bottom L9963T: CS %d TXEN %d BNE %d ISOFREQ %d DIS %d | top L9963T: CS %d TXEN %d BNE %d ISOFREQ %d DIS %d "
        "(SPI%d shared)\n",
        hw.pin_cs, hw.pin_txen, hw.pin_bne, hw.pin_isofreq, hw.pin_dis, top.pin_cs, top.pin_txen, top.pin_bne,
        top.pin_isofreq, top.pin_dis, (int)hw.spi_host + 1);
    if (!bms.ready()) {
        OUT("ESP32 init failed: %s (esp_err %d)\n", L9963E::toString(st), (int)bms.hwError());
        return false;
    }
    if (st != L9963E_OK) {
        const l9963e_error_info_t e = bms.chain().lastError();
        OUT("chain start failed: %s (device %u), found mask 0x%08lX\n", L9963E::toString(st), e.dev,
            (unsigned long)bms.chain().foundMask());
        OUT("note: with an open cable the devices above it cannot be numbered after power-up\n");
        return false;
    }
    OUT("chain ready (dual ring): %u devices, link %s\n", bms.chain().size(), linkStrategy(hw));
    printRing(bms.ringStatus());
    return true;
}

struct Cycle {
    L9963E::Status conv;
    uint32_t failed; // devices whose cells could not be read
    uint32_t stale;  // devices without fresh data (start broadcast lost at a just opened cable)
};

/// conversion of all devices, cells of every device
static Cycle measureAll(bool print)
{
    Cycle r = {L9963E_OK, 0u, 0u};
    r.conv = bms.convert();
    for (uint8_t d = 1; d <= CHAIN_N_DEVICES; d++) {
        l9963e_cells_t c;
        if (bms.device(d).readCells(c) != L9963E_OK) {
            r.failed |= 1u << (d - 1u);
            continue;
        }
        if (c.ready == 0u) {
            r.stale |= 1u << (d - 1u);
        }
        if (print) {
            OUT("  dev %u: sum %6.3f V, cell 1 %5.3f V%s\n", d, c.vsum_uv / 1e6, c.uv[0] / 1e6,
                c.ready ? "" : " (not fresh)");
        }
    }
    return r;
}

static void printStats()
{
    const l9963e_stats_t &s = bms.stats();
    OUT("link: frames %lu, timeout %lu, crc %lu, echo %lu, retries %lu, resyncs %lu | ring: switches %lu, "
        "failovers %lu\n",
        (unsigned long)s.frames, (unsigned long)s.timeout, (unsigned long)s.crc, (unsigned long)s.echo,
        (unsigned long)s.retries, (unsigned long)s.resyncs, (unsigned long)s.ring_switches,
        (unsigned long)s.ring_failovers);
}

/// cable k: 0 = bottom L9963T - device 1, n = device n - top L9963T
static void cableName(uint8_t k, char *buf, size_t len)
{
    if (k == 0u) {
        snprintf(buf, len, "bottom L9963T <-> device 1 (ISOL)");
    } else if (k == CHAIN_N_DEVICES) {
        snprintf(buf, len, "device %u (ISOH) <-> top L9963T", k);
    } else {
        snprintf(buf, len, "device %u (ISOH) <-> device %u (ISOL)", k, k + 1u);
    }
}

// ---- monitor ------------------------------------------------------------------------------

static bool s_running = false;
static bool s_last_intact = true;
static uint8_t s_last_open = L9963E_RING_NO_BREAK;

static void monitorStep()
{
    l9963e_ring_status_t rs;
    const L9963E::Status rst = bms.ringCheck(rs);
    if (rs.intact != s_last_intact || rs.open_after != s_last_open) {
        if (rs.intact) {
            OUT("EVENT ring closed again\n");
        } else {
            char name[48];
            cableName(rs.open_after, name, sizeof(name));
            OUT("EVENT ring open: cable %s\n", name);
        }
        s_last_intact = rs.intact;
        s_last_open = rs.open_after;
    }
    printRing(rs);
    if (rst != L9963E_OK) {
        OUT("devices lost (reachable from neither end): 0x%lX\n", (unsigned long)rs.lost_mask);
    }
    const Cycle c = measureAll(true);
    if (c.conv != L9963E_OK || c.failed != 0u) {
        OUT("measurement: conversion %s, failed 0x%lX\n", L9963E::toString(c.conv), (unsigned long)c.failed);
    }
    printStats();
    OUT("\n");
}

// ---- guided cable test ----------------------------------------------------------------

static unsigned s_pass, s_fail, s_skip;

static void result(const char *step, int ok)
{
    const char *tag = ok > 0 ? "PASS" : (ok == 0 ? "FAIL" : "SKIP");
    OUT("[%s] %s\n", tag, step);
    if (ok > 0) {
        s_pass++;
    } else if (ok == 0) {
        s_fail++;
    } else {
        s_skip++;
    }
}

/// operator action; the chain is kept awake meanwhile (comm timeout 2 s)
static bool ask(const char *action)
{
    OUT("\n>>> ACTION: %s\n>>> done? [y/n]\n", action);
    uint32_t waited = 0;
    for (;;) {
        const int c = app_getc();
        if (c == 'y' || c == 'Y') {
            return true;
        }
        if (c == 'n' || c == 'N') {
            return false;
        }
        app_sleep_ms(20);
        waited += 20;
        if (waited >= 500) { // keep-alive reaches both halves of an open ring (failover on the way)
            (void)bms.chain().keepalive();
            waited = 0;
        }
    }
}

static void runRingTest()
{
    char name[48];
    char step[120];
    s_pass = s_fail = s_skip = 0;
    OUT("\n==== dual ring cable test: %u devices, %u cables ====\n", CHAIN_N_DEVICES, CHAIN_N_DEVICES + 1u);

    s_running = start();
    result("start with both transceivers", s_running);
    if (!s_running) {
        goto done;
    }
    {
        l9963e_ring_status_t rs;
        (void)bms.ringCheck(rs);
        result("ring intact after the start (top transceiver reaches the last device)", rs.intact);
        const Cycle c = measureAll(false);
        result("all devices measured, fresh data", c.conv == L9963E_OK && c.failed == 0u && c.stale == 0u);
    }

    for (uint8_t k = 0; k <= CHAIN_N_DEVICES; k++) {
        cableName(k, name, sizeof(name));
        snprintf(step, sizeof(step), "unplug the isoSPI cable %s", name);
        if (!ask(step)) {
            snprintf(step, sizeof(step), "cable %s (operator skipped)", name);
            result(step, -1);
            continue;
        }
        {
            const uint32_t failovers = bms.stats().ring_failovers;
            (void)measureAll(false); // the first conversion may miss the devices above the cable
            const Cycle c = measureAll(false);
            snprintf(step, sizeof(step), "cable %u open: every device measured (failovers +%lu)", k,
                     (unsigned long)(bms.stats().ring_failovers - failovers));
            result(step, c.conv == L9963E_OK && c.failed == 0u && c.stale == 0u);
            l9963e_ring_status_t rs;
            const L9963E::Status st = bms.ringCheck(rs);
            const uint32_t want_top = (k < CHAIN_N_DEVICES) ? (ALL_DEVICES & ~((1u << k) - 1u)) : 0u;
            snprintf(step, sizeof(step), "cable %u open: check reports it (open above device %u, via top 0x%lX)", k,
                     rs.open_after, (unsigned long)rs.route_top);
            result(step, st == L9963E_OK && !rs.intact && rs.open_after == k && rs.route_top == want_top);
        }
        snprintf(step, sizeof(step), "plug the cable %s back in", name);
        (void)ask(step);
        {
            l9963e_ring_status_t rs;
            (void)bms.ringCheck(rs);
            snprintf(step, sizeof(step), "cable %u closed: ring intact, everything via the bottom again", k);
            result(step, rs.intact && rs.route_top == 0u);
            const Cycle c = measureAll(false);
            snprintf(step, sizeof(step), "cable %u closed: all devices measured", k);
            result(step, c.conv == L9963E_OK && c.failed == 0u && c.stale == 0u);
        }
    }
    printStats();

done:
    OUT("\nRINGTEST RESULT: %s (%u pass, %u fail, %u skip)\n", s_fail == 0 && s_pass > 0 ? "PASS" : "FAIL", s_pass,
        s_fail, s_skip);
    s_last_intact = true;
    s_last_open = L9963E_RING_NO_BREAK;
}

// ---- main loop ----------------------------------------------------------------------------

static void keys()
{
    const int c = app_getc();
    if (c == 't') {
        runRingTest();
    } else if (c == 'r') {
        s_running = start();
    } else if (c == 'c' && s_running) {
        l9963e_ring_status_t rs;
        OUT("ring check: %s\n", L9963E::toString(bms.ringCheck(rs)));
        printRing(rs);
    } else if (c == 's' && s_running) {
        printStats();
    }
}

static void step()
{
    static uint32_t ms = 0;
    keys();
    app_sleep_ms(20);
    ms += 20;
    if (ms < 1000) {
        return;
    }
    ms = 0;
    if (!s_running) {
        s_running = start();
    } else {
        monitorStep();
    }
}

#ifdef ARDUINO
void setup()
{
    app_serial_begin();
    OUT("L9963E dual ring, %u devices - keys: t cable test, c check, s stats, r restart\nREADY\n", CHAIN_N_DEVICES);
}
void loop() { step(); }
#else
extern "C" void app_main(void)
{
    OUT("L9963E dual ring, %u devices - keys: t cable test, c check, s stats, r restart\nREADY\n", CHAIN_N_DEVICES);
    for (;;) {
        step();
    }
}
#endif
