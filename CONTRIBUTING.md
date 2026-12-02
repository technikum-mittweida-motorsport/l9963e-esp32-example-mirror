# Contributing to l9963e-esp32-example

This repository is the example project for the L9963E library on the ESP32 (apps `monitor`, `bringup`, `console`, `hil`, `ring`). The general rules (license of contributions, sign-off, safety-relevant
changes, commit style, conduct) are the same as for the library:
**[l9963e-lib CONTRIBUTING.md](https://gitlab.com/tm-motorsport/l9963e-lib/-/blob/main/CONTRIBUTING.md)**.
The short version and what is special here:

## Ways to help

- **Bug**: open an issue with the *Bug* template (board, framework, pins, chain, log).
- **Hardware report**: results from your bench are welcome as an issue; driver-level results
  go to the [l9963e-lib issues](https://gitlab.com/tm-motorsport/l9963e-lib/-/issues).
- **Code**: fork, branch off `main`, one topic per merge request, fill in the template.

## Checks

```sh
# every environment, as the CI does (plain `pio run` builds only `monitor`)
for e in monitor monitor-esp32dev monitor-idf bringup console hil ring; do pio run -e $e; done
```

## Rules for this repository

- One app per folder `src/<app>/` and one environment in `platformio.ini`; add new apps to the
  CI matrix in `.gitlab-ci.yml` and to the table in the README.
- Pins live in `include/board_pins.h`, library options in `include/l9963e_user_cfg.h`.
- Bench procedure changes go to `docs/hardware-test-plan.md`.
- Driver changes belong in [l9963e-lib](https://gitlab.com/tm-motorsport/l9963e-lib), port
  changes in [l9963e-esp32](https://gitlab.com/tm-motorsport/l9963e-esp32).

## License of contributions

GPL-3.0-or-later, inbound = outbound (see [LICENSE](LICENSE) and [LICENSE-TMM.md](LICENSE-TMM.md)).
Sign your commits off (`git commit -s`, [Developer Certificate of Origin](https://developercertificate.org/)).
New files start with the SPDX lines (`SPDX-FileCopyrightText: <year> <your name>`,
`SPDX-License-Identifier: GPL-3.0-or-later`); existing copyright lines stay.

## Contact

Issues and merge requests on [gitlab.com/tm-motorsport/l9963e-esp32-example](https://gitlab.com/tm-motorsport/l9963e-esp32-example).
Maintainer: Moritz Kockert, Formula Student Team TMM (Technikum Mittweida Motorsport).
