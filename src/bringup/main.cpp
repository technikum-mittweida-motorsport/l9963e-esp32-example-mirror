// SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// App "bringup": first start of a new board, step by step.
// Every step prints PASS / FAIL / SKIP and, on FAIL, what to check. Runs 3 s after reset,
// again on key 'r'. Last line: "BRINGUP RESULT: PASS (n/m)" or "... FAIL ..." (tools/run.py
// waits for it). Non-destructive: no NVM write, no balancing.

#include <string.h>

#include "app_common.h"
#include "esp_timer.h"

static L9963E::Esp32Chain bms(boardPins(), chainConfig());

static unsigned s_pass, s_fail, s_skip;

static void result(const char *step, int ok, const char *hint)
{
    // ok: 1 pass, 0 fail, -1 skip
    const char *tag = ok > 0 ? "PASS" : (ok == 0 ? "FAIL" : "SKIP");
    OUT("[%s] %s\n", tag, step);
    if (ok == 0 && hint != nullptr) {
        OUT("       check: %s\n", hint);
    }
    if (ok > 0) {
        s_pass++;
    } else if (ok == 0) {
        s_fail++;
    } else {
        s_skip++;
    }
}

static uint32_t commErrors()
{
    const l9963e_stats_t &s = bms.stats();
    return s.crc + s.echo + s.special + s.timeout + s.burst + s.readback + s.rolling;
}

/// @p n reads of the cells of the top device, returns the errors that occurred
static uint32_t readLoop(unsigned n, uint32_t &avg_us)
{
    const uint32_t before = commErrors();
    const int64_t t0 = esp_timer_get_time();
    l9963e_cells_t cells;
    for (unsigned i = 0; i < n; i++) {
        (void)bms.device(CHAIN_N_DEVICES).readCells(cells);
    }
    avg_us = static_cast<uint32_t>((esp_timer_get_time() - t0) / static_cast<int64_t>(n));
    return commErrors() - before;
}

static void runBringup()
{
    s_pass = s_fail = s_skip = 0;
    const l9963e_esp32_cfg_t &hw = bms.hw();
    OUT("\n==== L9963E bring-up ====\n");
    OUT("chain: %u devices, cells 0x%04X, range %u..%u mV\n", CHAIN_N_DEVICES, CHAIN_CELL_MASK, CHAIN_CELL_MIN_MV,
        CHAIN_CELL_MAX_MV);
    OUT("SPI%d %lu Hz: SCK %d MOSI %d MISO %d CS %d\n", (int)hw.spi_host + 1, (unsigned long)hw.clock_hz, hw.pin_sck,
        hw.pin_mosi, hw.pin_miso, hw.pin_cs);
    OUT("L9963T: TXEN %d BNE %d ISOFREQ %d TXAMP %d DIS %d FAULT %d (-1 = hard-wired), link %s\n\n", hw.pin_txen,
        hw.pin_bne, hw.pin_isofreq, hw.pin_txamp, hw.pin_dis, hw.pin_fault, linkStrategy(hw));

    // 1 ---------------------------------------------------------------------------------
    L9963E::Status st = bms.begin(false);
    result("ESP32 port init (SPI bus, GPIOs)", bms.ready() && st == L9963E_OK,
           "pin numbers in include/board_pins.h, SPI host free (Arduino SPI uses SPI2)");
    if (!bms.ready() || st != L9963E_OK) {
        OUT("       %s, esp_err %d\n", L9963E::toString(st), (int)bms.hwError());
        goto done;
    }

    // 2 ---------------------------------------------------------------------------------
    st = bms.chain().start();
    {
        const uint32_t found = bms.chain().foundMask();
        const uint32_t all = (1u << CHAIN_N_DEVICES) - 1u;
        if (st != L9963E_OK) {
            const l9963e_error_info_t e = bms.chain().lastError();
            OUT("       start: %s, device %u, address 0x%02X, found mask 0x%08lX\n", L9963E::toString(st), e.dev,
                e.addr, (unsigned long)found);
        }
        if (found == 0u) {
            result("chain start: wake-up, addressing, configuration", 0,
                   "no device answered: MOSI->SDI, MISO<-SDO, SCK, NCS; SPI mode 1; L9963T supply; DIS low, "
                   "TXEN high, NSLAVE strap; isoSPI cable to device 1; device 1 supplied (cells / VBAT)");
            goto done;
        }
        if (found != all) {
            unsigned first_missing = 1;
            while (found & (1u << (first_missing - 1))) {
                first_missing++;
            }
            OUT("       device %u is the first that did not answer\n", first_missing);
            result("chain start: wake-up, addressing, configuration", 0,
                   "isoSPI cable between the last answering device and the next, supply of the missing device, "
                   "CHAIN_N_DEVICES in platformio.ini");
            goto done;
        }
        result("chain start: wake-up, addressing, configuration", st == L9963E_OK,
               "all devices answered but the configuration read-back failed: see the status above");
        if (st != L9963E_OK) {
            goto done;
        }
        OUT("       inter-frame gap %lu us\n", (unsigned long)bms.chain().timing().inter_frame_us);
    }

    // 3 ---------------------------------------------------------------------------------
    {
        bool ok = true;
        for (uint8_t d = 1; d <= CHAIN_N_DEVICES; d++) {
            uint32_t v = 0;
            const L9963E::Status rs = bms.device(d).read(L9963E_REG_DEV_GEN_CFG, v);
            const uint32_t id = L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_CHIP_ID);
            OUT("       device %u: DEV_GEN_CFG 0x%05lX, chip id %lu\n", d, (unsigned long)v, (unsigned long)id);
            ok = ok && rs == L9963E_OK && id == d;
        }
        result("chip IDs = position in the chain", ok, "addressing; repeat after a power cycle of the stack");
    }

    // 4 ---------------------------------------------------------------------------------
    {
        bool ok = bms.convert(true) == L9963E_OK;
        for (uint8_t d = 1; ok && d <= CHAIN_N_DEVICES; d++) {
            l9963e_cells_t c;
            ok = bms.device(d).readCells(c) == L9963E_OK;
            OUT("       device %u: sum %.3f V, cells [V]:", d, c.vsum_uv / 1e6);
            for (unsigned i = 0; ok && i < L9963E_CELLS; i++) {
                if (CHAIN_CELL_MASK & (1u << i)) {
                    const uint32_t mv = c.uv[i] / 1000u;
                    OUT(" %.3f", c.uv[i] / 1e6);
                    ok = ok && mv >= CHAIN_CELL_MIN_MV && mv <= CHAIN_CELL_MAX_MV;
                }
            }
            OUT("\n");
        }
        result("cell voltages within CHAIN_CELL_MIN_MV..MAX_MV", ok,
               "cell wiring / cell simulator, CHAIN_CELL_MASK matches the connected cells");
    }

    // 5 ---------------------------------------------------------------------------------
    {
        bool ok = true;
        for (uint8_t d = 1; d <= CHAIN_N_DEVICES; d++) {
            l9963e_gpios_t g;
            ok = ok && bms.device(d).readGpios(g) == L9963E_OK;
            OUT("       device %u: VTREF %.3f V, chip %.1f degC\n", d, g.vtref_uv / 1e6, g.chip_temp_mdegc / 1000.0);
            ok = ok && g.vtref_uv > 4600000u && g.vtref_uv < 5200000u;
            ok = ok && g.chip_temp_mdegc > -20000 && g.chip_temp_mdegc < 100000;
        }
        result("VTREF 4.9 V and die temperature plausible", ok, "VTREF capacitor / load on VTREF");
    }

    // 6 ---------------------------------------------------------------------------------
    {
        bool ok = true;
        for (uint8_t d = 1; d <= CHAIN_N_DEVICES; d++) {
            l9963e_bist_t b;
            memset(&b, 0, sizeof(b));
            const L9963E::Status bs = bms.device(d).selfCheck(b);
            OUT("       device %u: HWSC %s, mux 0x%04X comp 0x%05lX open 0x%04X gpio 0x%02X vtref %d\n", d,
                L9963E::toString(bs), b.mux_fail, (unsigned long)b.comp_fail, b.open_fail, b.gpio_fail,
                (int)b.vtref_fail);
            ok = ok && bs == L9963E_OK && b.done && !b.mux_fail && !b.comp_fail && !b.open_fail && !b.gpio_fail &&
                 !b.vtref_fail;
        }
        result("hardware self check (HWSC)", ok, "device reported a BIST failure: see the bits above, DS 4.11.6");
    }

    // 7 ---------------------------------------------------------------------------------
    {
        bool ok = true;
        for (uint8_t d = 1; d <= CHAIN_N_DEVICES; d++) {
            uint16_t open = 0;
            const L9963E::Status os = bms.device(d).openWire(open);
            OUT("       device %u: open wire mask 0x%04X\n", d, open & CHAIN_CELL_MASK);
            ok = ok && os == L9963E_OK && (open & CHAIN_CELL_MASK) == 0u;
        }
        result("no open cell wire", ok, "cell sense wire / connector of the cells in the mask");
    }

    // 8 ---------------------------------------------------------------------------------
    {
        uint32_t avg = 0;
        const uint32_t err = readLoop(200, avg);
        OUT("       200 cell reads of device %u: %lu errors, %lu us each\n", CHAIN_N_DEVICES, (unsigned long)err,
            (unsigned long)avg);
        result("link without errors (slow)", err == 0u, "isoSPI cable, termination, SPI clock (try 1 MHz)");
    }

    // 9 ---------------------------------------------------------------------------------
    if (hw.pin_isofreq >= 0) {
        uint32_t avg = 0;
        bool ok = bms.chain().setIsoFreq(L9963E::IsoFreq::Fast) == L9963E_OK;
        const uint32_t err = ok ? readLoop(200, avg) : 1u;
        OUT("       fast: 200 reads, %lu errors, %lu us each\n", (unsigned long)err, (unsigned long)avg);
        ok = ok && err == 0u && bms.chain().setIsoFreq(L9963E::IsoFreq::Slow) == L9963E_OK;
        result("speed switch slow -> fast -> slow", ok, "ISOFREQ wiring, cable quality at 2.66 Mbit/s");
    } else {
        result("speed switch (ISOFREQ hard-wired)", -1, nullptr);
    }

    // 10 --------------------------------------------------------------------------------
    {
        bool ok = true;
        for (uint8_t d = 1; d <= CHAIN_N_DEVICES; d++) {
            l9963e_faults_t f;
            (void)bms.device(d).clearFaults();
            ok = ok && bms.device(d).faults(f) == L9963E_OK;
            OUT("       device %u: cell UV 0x%04X OV 0x%04X, GPIO OT 0x%02X UT 0x%02X, comm timeout %d\n", d, f.cell_uv,
                f.cell_ov, f.gpio_ot, f.gpio_ut, (int)f.comm_timeout);
            ok = ok && !f.cell_uv && !f.cell_ov && !f.comm_timeout;
        }
        result("no cell / communication fault after clearing", ok, "cell limits, cell wiring");
    }

    // 11 --------------------------------------------------------------------------------
    if (hw.pin_fault >= 0) {
        OUT("       FAULT input: %s\n", bms.faultLine() ? "active" : "idle");
        result("FAULT input idle", !bms.faultLine(), "fault_active_low, FAULTH/FAULTL wiring, a latched fault");
    } else {
        result("FAULT input (hard-wired)", -1, nullptr);
    }

    // 12 --------------------------------------------------------------------------------
    {
        bool ok = bms.chain().sleep() == L9963E_OK;
        app_sleep_ms(200);
        ok = ok && bms.chain().start() == L9963E_OK;
        result("sleep and restart", ok, "wake-up after sleep (DIS / TXEN levels)");
    }

done:
    OUT("\nBRINGUP RESULT: %s (%u passed, %u failed, %u skipped)\n", s_fail == 0 ? "PASS" : "FAIL", s_pass, s_fail,
        s_skip);
    OUT("press 'r' to run again\n");
}

static void step(uint32_t &since_boot_ms, bool &done)
{
    const int c = app_getc();
    if ((!done && since_boot_ms >= 3000) || c == 'r') {
        done = true;
        runBringup();
    }
    since_boot_ms += 50;
    app_sleep_ms(50);
}

#ifdef ARDUINO
static uint32_t s_ms = 0;
static bool s_done = false;
void setup()
{
    app_serial_begin();
    OUT("bring-up starts in 3 s (or press 'r')\n");
}
void loop() { step(s_ms, s_done); }
#else
extern "C" void app_main(void)
{
    uint32_t ms = 0;
    bool done = false;
    OUT("bring-up starts in 3 s (or press 'r')\n");
    for (;;) {
        step(ms, done);
    }
}
#endif
