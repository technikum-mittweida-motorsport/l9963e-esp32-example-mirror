// SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// App "monitor": start the isoSPI chain, then once per second
//   cell voltages, stack voltage, chip temperature, fault summary and link statistics.
// The everyday example: copy this into your own project.
// Same code for framework = arduino (setup/loop) and framework = espidf (app_main).

#include "app_common.h"

static L9963E::Esp32Chain bms(boardPins(), chainConfig());

static bool start()
{
    // Optional hardware settings before begin(), e.g.:
    //   bms.hw().clock_hz = 1000000;
    //   bms.hw().thread_safe = true;           // several tasks use the chain
    //   bms.hw().log_level = L9963E_LOG_INFO;  // library messages via ESP_LOG
    const L9963E::Status st = bms.begin();
    if (st == L9963E_OK) {
        OUT("chain ready: %u devices, link %s, inter-frame %lu us\n", bms.chain().size(), linkStrategy(bms.hw()),
            (unsigned long)bms.chain().timing().inter_frame_us);
        return true;
    }
    if (!bms.ready()) {
        OUT("ESP32 init failed: %s (esp_err %d)\n", L9963E::toString(st), (int)bms.hwError());
        return false;
    }
    const l9963e_error_info_t e = bms.chain().lastError();
    OUT("chain start failed: %s (device %u, address 0x%02X), found mask 0x%08lX\n", L9963E::toString(st), e.dev,
        e.addr, (unsigned long)bms.chain().foundMask());
    return false;
}

static void printDevice(uint8_t d)
{
    L9963E::Device dev = bms.device(d);

    l9963e_cells_t cells;
    if (dev.readCells(cells) != L9963E_OK) {
        OUT("dev %u: reading cells failed\n", d);
        return;
    }
    OUT("dev %u: sum %6.3f V | cells [V]:", d, cells.vsum_uv / 1e6);
    for (unsigned c = 0; c < L9963E_CELLS; c++) {
        if (CHAIN_CELL_MASK & (1u << c)) {
            OUT(" %5.3f", cells.uv[c] / 1e6);
        }
    }
    OUT("\n");

    l9963e_gpios_t gpios;
    if (dev.readGpios(gpios) == L9963E_OK) {
        OUT("       chip %.1f degC, VTREF %.3f V\n", gpios.chip_temp_mdegc / 1000.0, gpios.vtref_uv / 1e6);
    }

    l9963e_faults_t f;
    if (dev.faults(f) == L9963E_OK && (f.cell_uv || f.cell_ov || f.gpio_ot || f.gpio_ut || f.comm_timeout)) {
        OUT("       faults: cell UV 0x%04X OV 0x%04X, GPIO OT 0x%02X UT 0x%02X%s\n", f.cell_uv, f.cell_ov, f.gpio_ot,
            f.gpio_ut, f.comm_timeout ? ", comm timeout" : "");
    }
}

static bool running = false;
static unsigned failures = 0;

static void measure()
{
    const L9963E::Status st = bms.convert(true); // cells + GPIOs/VTREF/chip temperature
    if (st != L9963E_OK) {
        OUT("conversion failed: %s\n", L9963E::toString(st));
        if (++failures >= 3) { // cable pulled, stack without supply, ...: start again
            OUT("3 failures in a row: restarting the chain\n");
            running = false;
            failures = 0;
        }
        return;
    }
    failures = 0;
    for (uint8_t d = 1; d <= CHAIN_N_DEVICES; d++) {
        printDevice(d);
    }
    const l9963e_stats_t &s = bms.stats();
    OUT("link: %lu frames, crc %lu, echo %lu, timeout %lu, rolling %lu, retries %lu | FAULT line %s\n\n",
        (unsigned long)s.frames, (unsigned long)s.crc, (unsigned long)s.echo, (unsigned long)s.timeout,
        (unsigned long)s.rolling, (unsigned long)s.retries, bms.faultLine() ? "ACTIVE" : "ok");
}

static void step()
{
    if (!running) {
        running = start();
        return;
    }
    measure();
}

#ifdef ARDUINO
void setup() { app_serial_begin(); }

void loop()
{
    step();
    app_sleep_ms(running ? 1000 : 2000);
}
#else
extern "C" void app_main(void)
{
    for (;;) {
        step();
        app_sleep_ms(running ? 1000 : 2000);
    }
}
#endif
