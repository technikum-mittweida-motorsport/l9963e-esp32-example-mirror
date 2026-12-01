# l9963e-esp32-example

PlatformIO project: an ESP32 reads an L9963E chain through an L9963T isoSPI transceiver.
Start here for a new project, or copy the three steps below into an existing one.

Once per second it prints per device the cell voltages, stack voltage, chip temperature,
fault summary, and the link statistics and FAULT line (format, values made up):

```
chain ready: 2 devices, link BNE (event driven), inter-frame 46 us
dev 1: sum 51.024 V | cells [V]: 3.645 3.644 3.646 ...
       chip 27.4 degC, VTREF 4.912 V
link: 1530 frames, crc 0, echo 0, timeout 0, rolling 0, retries 0 | FAULT line ok
```

## Apps

One project, several apps (`src/<app>/main.cpp`), one PlatformIO environment each:

| Environment | App |
|---|---|
| `monitor` (default) | the everyday example: cell voltages, temperatures, faults, link statistics every second; restarts the chain after 3 failed conversions |
| `monitor-esp32dev` | the same on an ESP32 (WROOM) |
| `monitor-idf` | the same with framework ESP-IDF |
| `bringup` | first start of a new board: 12 steps, each PASS/FAIL with what to check |
| `console` | commands over the serial monitor: `start`, `cells`, `gpios`, `faults`, `bal`, `openwire`, `hwsc`, `reg`, `fast`/`slow`, `link bne/txen/none`, `clock`, `bench`, ... (`help`) |
| `hil` | the 14 hardware-in-the-loop tests of l9963e-lib (`test/hil`), compiled from the library checkout by `scripts/hil_sources.py` |
| `ring` | dual access ring: a second L9963T at the top of the chain. Ring check + cells every second, `EVENT` lines when a cable opens or closes; key `t` runs a guided cable test (unplug / plug every cable, PASS/FAIL per step) |

```sh
pio run -e bringup -t upload -t monitor
```

`tools/run.py` (run with `~/.platformio/penv/Scripts/python`) drives the apps from the PC and
returns exit code 0 on success: `bringup`, `hil` (relays the two operator questions),
`console "cells" "bench 1000" ...`, `monitor --seconds 1800`, `ring` (guided cable test,
relays the unplug / plug requests). Logs go to `logs/`.
The complete bench procedure: [docs/hardware-test-plan.md](docs/hardware-test-plan.md).

The libraries are private repositories on the HS Mittweida GitLab. PlatformIO clones them
with your git, so `git clone https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-lib.git`
has to work on your machine first (Git Credential Manager or `glab auth login`).

## Files to adapt

| File | What |
|---|---|
| [`include/board_pins.h`](include/board_pins.h) | SPI and L9963T pins; `L9963E::HARDWIRED` for pins strapped on the board; `RING_PIN_*` for the top L9963T of a dual ring |
| [`platformio.ini`](platformio.ini) `[env]` | the chain: `CHAIN_N_DEVICES`, `CHAIN_CELL_MASK`, plausible cell range |
| [`include/app_common.h`](include/app_common.h) | library configuration shared by all apps (`chainConfig()`) |
| [`include/l9963e_user_cfg.h`](include/l9963e_user_cfg.h) | compile-time options of the library (max. devices, register names, NVM) |

## In your own project

1. `platformio.ini`:

   ```ini
   lib_deps =
       https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-esp32.git#v0.2.0
   ; only if you use include/l9963e_user_cfg.h:
   build_flags =
       -I include
       -DL9963E_USER_CFG_FILE=\"l9963e_user_cfg.h\"
   ```

2. Pins and chain object:

   ```cpp
   #include <L9963E_ESP32.hpp>

   L9963E::Esp32Pins pins() {
       L9963E::Esp32Pins p(12, 11, 13, 10);   // SCK, MOSI, MISO, CS
       p.txen = 4; p.bne = 5;                 // the rest stays HARDWIRED
       return p;
   }
   L9963E::Esp32Chain bms(pins(), L9963E::Config().devices(2).cells(0x3FFF));
   ```

3. `bms.begin()` in `setup()`, then `bms.convert()` and `bms.device(n).readCells(...)`,
   `faults(...)`, `balance(mask)`, ... everything of `L9963E::Chain`.

## Dual access ring

A second L9963T on the ISOH port of the last device makes the chain survive one open isoSPI
cable (l9963e-lib `docs/ring.md`). Both transceivers share SCK/MOSI/MISO (the L9963T drives SDO
only while its NCS is low); the top one has its own NCS and control pins:

| ESP32-S3 | top L9963T | ESP32 (esp32dev) |
|---|---|---|
| GPIO12 / 11 / 13 | SCK / SDI / SDO (shared with the bottom L9963T) | 18 / 23 / 19 |
| GPIO9 | NCS | 4 |
| GPIO14 | TXEN | 33 |
| GPIO16 | BNE | 35 |
| GPIO17 | ISOFREQ | 13 |
| GPIO18 | DIS | 14 |

```cpp
L9963E::Esp32RingPins top(9);   // NCS of the top L9963T
top.txen = 14; top.bne = 16; top.isofreq = 17; top.dis = 18;
bms.ring(top);                  // before begin(): Config::dualRing() is switched on
bms.begin();                    // addressing from the bottom, then a ring check

l9963e_ring_status_t rs;        // cyclically, e.g. once per second:
bms.ringCheck(rs);              // rs.intact, rs.open_after (which cable), rs.lost_mask
```

Measurements keep working when a cable opens (the library re-routes the devices above it
through the top transceiver). The first conversion after the break may report the devices
above it as not fresh (`cells.ready == 0`): the start broadcast did not reach them. After a
power-up with an open cable the devices above it cannot be numbered - the start fails as
without ring.

Port options, pin strategies and the first hardware test:
[l9963e-esp32 README](https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-esp32).
Library documentation: l9963e-lib `docs/`.

## ESP-IDF

`CMakeLists.txt` and `src/CMakeLists.txt` are only used by `monitor-idf` (they build
`src/monitor`). The apps contain both `setup()/loop()` (Arduino) and `app_main()` (ESP-IDF).
If `~/.platformio` lies inside a git repository without commits (e.g. an empty repository in the
user folder), the ESP-IDF CMake step fails while reading the git version (`git-data/head-ref`).
Build with `GIT_CEILING_DIRECTORIES` set to that folder, in PowerShell
`$env:GIT_CEILING_DIRECTORIES="C:\Users\<you>"`.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE) and [LICENSE-TMM.md](LICENSE-TMM.md).
Written by Moritz Kockert for Formula Student Team TMM.
