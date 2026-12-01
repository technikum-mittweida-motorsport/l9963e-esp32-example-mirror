// SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// App "console": drive the chain by hand over the serial monitor (115200, line end LF or CR).
// Every answer ends with a line "OK" or "ERR <reason>" so a script (tools/run.py) can wait for it.
// Type "help" for the commands.

#include <stdlib.h>
#include <string.h>

#include "app_common.h"
#include "esp_timer.h"

static L9963E::Esp32Chain bms(boardPins(), chainConfig());
static const L9963E::Esp32Pins s_pins = boardPins();

static void ok() { OUT("OK\n"); }
static void err(const char *why) { OUT("ERR %s\n", why); }
static void status(L9963E::Status st)
{
    if (st == L9963E_OK) {
        ok();
    } else {
        OUT("ERR %s\n", L9963E::toString(st));
    }
}

static bool needChain()
{
    if (!bms.ready() || bms.chain().state() != L9963E_CHAIN_READY) {
        err("chain not started (start)");
        return false;
    }
    return true;
}

static bool devArg(const char *s, uint8_t &dev)
{
    const long v = (s != nullptr) ? strtol(s, nullptr, 0) : 0;
    if (v < 1 || v > CHAIN_N_DEVICES) {
        err("device 1..CHAIN_N_DEVICES");
        return false;
    }
    dev = static_cast<uint8_t>(v);
    return true;
}

static void cmdHelp()
{
    OUT("commands (dev = 1..%u, numbers decimal or 0x..):\n"
        "  start                 init SPI/GPIOs, wake-up, addressing, configuration\n"
        "  cells [dev]           convert and print cell voltages\n"
        "  gpios [dev]           convert and print GPIO3..9, VTREF, chip temperature\n"
        "  faults [dev] / clear  fault flags / clear latched faults\n"
        "  bal <dev> <mask>      balance cells in mask (bit n = cell n+1), 0 = stop\n"
        "  balinfo <dev>         balancing state\n"
        "  openwire <dev>        open-wire check, mask of open cells\n"
        "  hwsc <dev>            hardware self check\n"
        "  reg <dev> <addr> [v]  read / write a register\n"
        "  fast / slow           isoSPI speed (needs ISOFREQ pin)\n"
        "  bench [n]             n cell reads of the top device: time and errors\n"
        "  probe                 which devices answer\n"
        "  sleep                 put the chain to sleep\n"
        "  stats / resetstats    link statistics\n"
        "  link <bne|txen|none>  restart using only these L9963T pins (others act as hard-wired)\n"
        "  clock <hz>            restart with another SPI clock\n"
        "  ring <on|off>         restart with / without the top L9963T (dual ring, RING_PIN_*)\n"
        "  ring                  ring check: intact or where it is open, routing\n"
        "  pins                  configured pins and FAULT input\n",
        CHAIN_N_DEVICES);
    ok();
}

static void printCells(uint8_t d)
{
    l9963e_cells_t c;
    const L9963E::Status st = bms.device(d).readCells(c);
    if (st != L9963E_OK) {
        OUT("dev %u: %s\n", d, L9963E::toString(st));
        return;
    }
    OUT("dev %u sum %.4f V cells", d, c.vsum_uv / 1e6);
    for (unsigned i = 0; i < L9963E_CELLS; i++) {
        if (CHAIN_CELL_MASK & (1u << i)) {
            OUT(" %u:%.4f", i + 1, c.uv[i] / 1e6);
        }
    }
    OUT("\n");
}

static void printGpios(uint8_t d)
{
    l9963e_gpios_t g;
    const L9963E::Status st = bms.device(d).readGpios(g);
    if (st != L9963E_OK) {
        OUT("dev %u: %s\n", d, L9963E::toString(st));
        return;
    }
    OUT("dev %u VTREF %.4f V chip %.2f degC gpio", d, g.vtref_uv / 1e6, g.chip_temp_mdegc / 1000.0);
    for (unsigned i = 0; i < L9963E_GPIOS; i++) {
        OUT(" %u:%lu%s", i + 3, (unsigned long)g.value[i], g.ratiometric[i] ? "/10000" : "uV");
    }
    OUT("\n");
}

static void printFaults(uint8_t d)
{
    l9963e_faults_t f;
    const L9963E::Status st = bms.device(d).faults(f);
    if (st != L9963E_OK) {
        OUT("dev %u: %s\n", d, L9963E::toString(st));
        return;
    }
    OUT("dev %u cellUV 0x%04X cellOV 0x%04X gpioOT 0x%02X gpioUT 0x%02X vsumUV %d vsumOV %d commTO %d faultL %d "
        "balOn %d hbFault %d\n",
        d, f.cell_uv, f.cell_ov, f.gpio_ot, f.gpio_ut, (int)f.vsum_uv, (int)f.vsum_ov, (int)f.comm_timeout,
        (int)f.fault_l_line, (int)f.bal_on, (int)f.heartbeat_fault);
}

static void printStats()
{
    const l9963e_stats_t &s = bms.stats();
    OUT("frames %lu txn %lu crc %lu echo %lu special %lu timeout %lu burst %lu readback %lu retries %lu resyncs %lu "
        "gsw %lu rolling %lu ringswitch %lu failover %lu\n",
        (unsigned long)s.frames, (unsigned long)s.txn, (unsigned long)s.crc, (unsigned long)s.echo,
        (unsigned long)s.special, (unsigned long)s.timeout, (unsigned long)s.burst, (unsigned long)s.readback,
        (unsigned long)s.retries, (unsigned long)s.resyncs, (unsigned long)s.gsw_fault, (unsigned long)s.rolling,
        (unsigned long)s.ring_switches, (unsigned long)s.ring_failovers);
}

static void restart()
{
    const L9963E::Status st = bms.begin();
    if (bms.ready() && st == L9963E_OK) {
        OUT("chain ready, link %s, SPI %lu Hz, inter-frame %lu us\n", linkStrategy(bms.hw()),
            (unsigned long)bms.hw().clock_hz, (unsigned long)bms.chain().timing().inter_frame_us);
    } else if (bms.ready()) {
        OUT("found mask 0x%08lX\n", (unsigned long)bms.chain().foundMask());
    } else {
        OUT("esp_err %d\n", (int)bms.hwError());
    }
    status(st);
}

static void execute(char *line)
{
    char *save = nullptr;
    const char *cmd = strtok_r(line, " \t", &save);
    const char *a1 = strtok_r(nullptr, " \t", &save);
    const char *a2 = strtok_r(nullptr, " \t", &save);
    const char *a3 = strtok_r(nullptr, " \t", &save);
    uint8_t d = 0;
    if (cmd == nullptr) {
        return;
    }
    if (!strcmp(cmd, "help")) {
        cmdHelp();
    } else if (!strcmp(cmd, "start")) {
        restart();
    } else if (!strcmp(cmd, "pins")) {
        const l9963e_esp32_cfg_t &hw = bms.hw();
        OUT("SPI%d %lu Hz SCK %d MOSI %d MISO %d CS %d | TXEN %d BNE %d ISOFREQ %d TXAMP %d DIS %d FAULT %d (%s)\n",
            (int)hw.spi_host + 1, (unsigned long)hw.clock_hz, hw.pin_sck, hw.pin_mosi, hw.pin_miso, hw.pin_cs,
            hw.pin_txen, hw.pin_bne, hw.pin_isofreq, hw.pin_txamp, hw.pin_dis, hw.pin_fault,
            bms.ready() ? (bms.faultLine() ? "FAULT active" : "FAULT idle") : "not started");
        ok();
    } else if (!strcmp(cmd, "link")) {
        l9963e_esp32_cfg_t &hw = bms.hw();
        if (a1 == nullptr || (strcmp(a1, "bne") && strcmp(a1, "txen") && strcmp(a1, "none"))) {
            err("link bne|txen|none");
            return;
        }
        hw.pin_txen = strcmp(a1, "none") ? s_pins.txen : L9963E::HARDWIRED;
        hw.pin_bne = strcmp(a1, "bne") ? L9963E::HARDWIRED : s_pins.bne;
        if ((hw.pin_txen < 0 && strcmp(a1, "none")) || (hw.pin_bne < 0 && !strcmp(a1, "bne"))) {
            err("pin not connected in board_pins.h");
            return;
        }
        // TXEN released to "hard-wired": drive it high like a strap to VDD (transmitter always
        // on). Its last level is not reliable: after a TXEN fetch the library leaves it low.
        if (hw.pin_txen < 0 && s_pins.txen >= 0) {
            gpio_set_direction(static_cast<gpio_num_t>(s_pins.txen), GPIO_MODE_OUTPUT);
            gpio_set_level(static_cast<gpio_num_t>(s_pins.txen), 1);
        }
        restart();
    } else if (!strcmp(cmd, "clock")) {
        const long hz = a1 ? strtol(a1, nullptr, 0) : 0;
        if (hz < 100000 || hz > 8000000) {
            err("clock 100000..8000000");
            return;
        }
        bms.hw().clock_hz = static_cast<uint32_t>(hz);
        restart();
    } else if (!bms.ready()) {
        err("not started (start)");
    } else if (!strcmp(cmd, "stats")) {
        printStats();
        ok();
    } else if (!strcmp(cmd, "resetstats")) {
        // statistics live in the handle: a restart clears them
        restart();
    } else if (!strcmp(cmd, "probe")) {
        uint32_t m = 0;
        const L9963E::Status st = bms.chain().probe(m);
        OUT("responding 0x%08lX\n", (unsigned long)m);
        status(st);
    } else if (!needChain()) {
        return;
    } else if (!strcmp(cmd, "cells") || !strcmp(cmd, "gpios")) {
        const bool g = !strcmp(cmd, "gpios");
        const L9963E::Status st = bms.convert(g);
        if (st != L9963E_OK) {
            status(st);
            return;
        }
        if (a1 != nullptr) {
            if (!devArg(a1, d)) {
                return;
            }
            g ? printGpios(d) : printCells(d);
        } else {
            for (d = 1; d <= CHAIN_N_DEVICES; d++) {
                g ? printGpios(d) : printCells(d);
            }
        }
        ok();
    } else if (!strcmp(cmd, "faults")) {
        if (a1 != nullptr) {
            if (!devArg(a1, d)) {
                return;
            }
            printFaults(d);
        } else {
            for (d = 1; d <= CHAIN_N_DEVICES; d++) {
                printFaults(d);
            }
        }
        ok();
    } else if (!strcmp(cmd, "clear")) {
        L9963E::Status st = L9963E_OK;
        for (d = 1; d <= CHAIN_N_DEVICES && st == L9963E_OK; d++) {
            st = bms.device(d).clearFaults();
        }
        status(st);
    } else if (!strcmp(cmd, "bal")) {
        if (!devArg(a1, d) || a2 == nullptr) {
            if (a2 == nullptr) {
                err("bal <dev> <mask>");
            }
            return;
        }
        const uint16_t mask = static_cast<uint16_t>(strtoul(a2, nullptr, 0));
        status(mask ? bms.device(d).balance(mask) : bms.device(d).stopBalancing());
    } else if (!strcmp(cmd, "balinfo")) {
        if (!devArg(a1, d)) {
            return;
        }
        l9963e_bal_info_t b;
        const L9963E::Status st = bms.device(d).balancingInfo(b);
        OUT("dev %u state %d selected 0x%04X timer %u wd %u silent %d\n", d, (int)b.state, b.selected, b.timer,
            b.wd_timer, (int)b.silent_enabled);
        status(st);
    } else if (!strcmp(cmd, "openwire")) {
        if (!devArg(a1, d)) {
            return;
        }
        uint16_t open = 0;
        const L9963E::Status st = bms.device(d).openWire(open);
        OUT("dev %u open 0x%04X (connected cells 0x%04X)\n", d, open, CHAIN_CELL_MASK);
        status(st);
    } else if (!strcmp(cmd, "hwsc")) {
        if (!devArg(a1, d)) {
            return;
        }
        l9963e_bist_t b;
        memset(&b, 0, sizeof(b));
        const L9963E::Status st = bms.device(d).selfCheck(b);
        OUT("dev %u done %d mux 0x%04X comp 0x%05lX open 0x%04X gpio 0x%02X vtref %d\n", d, (int)b.done, b.mux_fail,
            (unsigned long)b.comp_fail, b.open_fail, b.gpio_fail, (int)b.vtref_fail);
        status(st);
    } else if (!strcmp(cmd, "reg")) {
        if (!devArg(a1, d) || a2 == nullptr) {
            if (a2 == nullptr) {
                err("reg <dev> <addr> [value]");
            }
            return;
        }
        const uint8_t addr = static_cast<uint8_t>(strtoul(a2, nullptr, 0));
        uint32_t v = 0;
        L9963E::Status st = L9963E_OK;
        if (a3 != nullptr) {
            st = bms.device(d).write(addr, static_cast<uint32_t>(strtoul(a3, nullptr, 0)));
        }
        if (st == L9963E_OK) {
            st = bms.device(d).read(addr, v);
        }
        OUT("dev %u reg 0x%02X = 0x%05lX\n", d, addr, (unsigned long)v);
        status(st);
    } else if (!strcmp(cmd, "fast") || !strcmp(cmd, "slow")) {
        if (bms.hw().pin_isofreq < 0) {
            err("ISOFREQ is hard-wired");
            return;
        }
        status(bms.chain().setIsoFreq(!strcmp(cmd, "fast") ? L9963E::IsoFreq::Fast : L9963E::IsoFreq::Slow));
    } else if (!strcmp(cmd, "bench")) {
        const long n = a1 ? strtol(a1, nullptr, 0) : 1000;
        if (n < 1 || n > 1000000) {
            err("bench 1..1000000");
            return;
        }
        const l9963e_stats_t before = bms.stats();
        l9963e_cells_t c;
        unsigned failed = 0;
        const int64_t t0 = esp_timer_get_time();
        for (long i = 0; i < n; i++) {
            if (bms.device(CHAIN_N_DEVICES).readCells(c) != L9963E_OK) {
                failed++;
            }
        }
        const int64_t dt = esp_timer_get_time() - t0;
        const l9963e_stats_t &s = bms.stats();
        OUT("bench %ld reads: %lu us each, failed %u, crc %lu echo %lu timeout %lu rolling %lu retries %lu\n", n,
            (unsigned long)(dt / n), failed, (unsigned long)(s.crc - before.crc), (unsigned long)(s.echo - before.echo),
            (unsigned long)(s.timeout - before.timeout), (unsigned long)(s.rolling - before.rolling),
            (unsigned long)(s.retries - before.retries));
        if (failed == 0) {
            ok();
        } else {
            err("reads failed");
        }
    } else if (!strcmp(cmd, "ring")) {
        if (a1 != nullptr && (!strcmp(a1, "on") || !strcmp(a1, "off"))) {
            if (!strcmp(a1, "on")) {
                bms.ring(boardRingPins());
            } else {
                bms.noRing();
            }
            restart();
            return;
        }
        if (!needChain()) {
            return;
        }
        if (!bms.ringEnabled()) {
            err("no ring (ring on)");
            return;
        }
        l9963e_ring_status_t rs;
        const L9963E::Status st = bms.ringCheck(rs);
        printRing(rs);
        OUT("ring switches %lu failovers %lu\n", (unsigned long)bms.stats().ring_switches,
            (unsigned long)bms.stats().ring_failovers);
        status(st);
    } else if (!strcmp(cmd, "sleep")) {
        status(bms.chain().sleep());
    } else {
        err("unknown command (help)");
    }
}

static char s_line[96];
static size_t s_len = 0;

static void poll()
{
    int c;
    while ((c = app_getc()) >= 0) {
        if (c == '\r' || c == '\n') {
            if (s_len > 0) {
                s_line[s_len] = '\0';
                OUT("> %s\n", s_line);
                execute(s_line);
                s_len = 0;
            }
        } else if (s_len < sizeof(s_line) - 1) {
            s_line[s_len++] = static_cast<char>(c);
        }
    }
}

#ifdef ARDUINO
void setup()
{
    app_serial_begin();
    OUT("L9963E console, %u devices - type help\nREADY\n", CHAIN_N_DEVICES);
}
void loop()
{
    poll();
    app_sleep_ms(5);
}
#else
extern "C" void app_main(void)
{
    OUT("L9963E console, %u devices - type help\nREADY\n", CHAIN_N_DEVICES);
    for (;;) {
        poll();
        app_sleep_ms(5);
    }
}
#endif
