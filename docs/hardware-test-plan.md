# Hardware-Testplan: L9963E-Library am ESP32

Ziel: Nachweisen, dass `l9963e-lib` + `l9963e-esp32` auf einem echten ESP32 mit L9963T und
L9963E-Kette funktionieren: Start, Messen, alle drei Pin-Strategien, Geschwindigkeitswechsel,
Diagnose, Balancing, die 14 HIL-Tests der Library, Dauerlauf, Störfälle und der Dual Access Ring
(T10, zweiter L9963T oben an der Kette).

Der Ablauf ist so gebaut, dass Claude (oder jeder andere) die Schritte **T1–T6 und T8** vom PC aus
allein ausführen und auswerten kann, sobald das Board per USB am Rechner hängt: flashen mit
PlatformIO, auswerten mit `tools/run.py`. Ein Mensch wird nur gebraucht für Aufbau, Verkabelung,
optische Kontrollen (Balancing), Kabel ziehen (T7) und Oszilloskop (T9).

## Aufbau

| Teil | Hinweis |
|---|---|
| ESP32-S3-DevKitC-1 | per USB am **UART**-Port (nicht „USB“), dann gilt die Pinbelegung unten |
| L9963T-Transceiver | eigene Platine oder Evaluationsboard; **I/O-Versorgung der L9963T auf 3,3 V** (der ESP32 ist nicht 5-V-tolerant), NSLAVE auf low (Slave-Modus) |
| 1–n L9963E-Slaves | mit Zellen oder Zellsimulator, Zellen im Bereich `CHAIN_CELL_MIN_MV..MAX_MV` |
| isoSPI-Kabel | L9963T → Device 1 → Device 2 … |
| gemeinsame Masse | ESP32-GND = L9963T-GND |
| optional | Multimeter (Zellspannung), Oszilloskop (T9), NTCs an GPIO3..9 |

Verdrahtung (Vorgabe in `include/board_pins.h`, bei anderer Belegung dort ändern):

| ESP32-S3 | Richtung | L9963T / Kette |
|---|---|---|
| GPIO12 | → | SCK |
| GPIO11 | → | SDI |
| GPIO13 | ← | SDO |
| GPIO10 | → | NCS |
| GPIO4 | → | TXEN |
| GPIO5 | ← | BNE |
| GPIO6 | → | ISOFREQ |
| GPIO7 | → | DIS |
| GPIO15 | ← | FAULT (FAULTL von Device 1, 1 = Fehler; invertiert → `fault_active_low`) |
| – | Strap | TXAMP (in `board_pins.h` als `HARDWIRED`) |

Fest verdrahtete Pins in `board_pins.h` auf `L9963E::HARDWIRED` setzen; die Library passt sich an.

**Mit dem ST-Board AEK-COM-ISOSPI1 als L9963T** (Prüfstand 2026-12-01):

- VIO an CN3 auf **3,3 V** (vom ESP32-3V3; die Beschriftung sagt „5 V“), VDD auf 5 V.
- **JP1 (NSLAVE) auf GND, dann Versorgung aus und wieder an:** NSLAVE wird nur beim Einschalten
  gelesen. Startet der L9963T als Master, treibt er NCS selbst auf high und sendet nichts. Die
  NSLAVE-LED zeigt den Jumper, nicht den gelesenen Wert.
- JP3–JP6 (TXEN, ISOFREQ, BNE, DIS) abziehen, wenn der ESP32 diese Pins über CN2 steuert.
- JP2 (TXAMP) auf GND wie am AMS-Master.
- isoSPI liegt am USB-A-Stecker auf den mittleren Pins 2 und 3, zum Port L (ISOLp/ISOLm) des Slaves.
- Die Pins DIS, BNE, TXEN und SDO haben auf dem Board 10k nach GND: ein Test mit den internen
  Pull-ups des ESP32 liest dort immer LOW und sagt nichts über die Versorgung.
- Geht das DevKit nicht von selbst in den Download-Modus (esptool „Wrong boot mode“): BOOT halten,
  RESET drücken, BOOT loslassen und mit `board_upload.before_reset = no_reset` flashen (sonst wirft
  der Reset vor dem Upload den Chip wieder aus dem Download-Modus).

Fehlersuche, wenn kein Device antwortet: LEDs am AEK-Board je Steuerpin prüfen, dann mit dem
Oszilloskop isoSPI an TP2/TP3 (keine Pulse = der L9963T sendet nicht), dann NCS/SCK/SDI an CN1.
Kette in `platformio.ini` (`[env]`): `CHAIN_N_DEVICES`, `CHAIN_CELL_MASK`, `CHAIN_CELL_MIN_MV/MAX_MV`.

**Sicherheit:** nur Niedervolt-Aufbau (Zellsimulator oder einzelne Module). Balancing (T4, T5)
erwärmt die Balancing-Widerstände; nichts Brennbares in der Nähe.

## Werkzeuge

Alle Befehle im Ordner dieses Projekts. `pio` = `~/.platformio/penv/Scripts/pio`,
`py` = `~/.platformio/penv/Scripts/python` (hat pyserial).

```sh
pio device list                                  # COM-Port finden
pio run -e <app> -t upload --upload-port COMx    # App flashen
py tools/run.py --port COMx <bringup|hil|console|monitor> ...
```

`tools/run.py` loggt jeden Lauf roh nach `logs/` und endet mit Exit-Code 0 = bestanden.

| App (Env) | Zweck |
|---|---|
| `bringup` | Inbetriebnahme in 12 Schritten, jeder mit PASS/FAIL und Hinweis, was zu prüfen ist |
| `console` | Befehle über die serielle Schnittstelle: `cells`, `bal`, `reg`, `fast`, `link`, `bench`, … (`help`) |
| `hil` | die 14 HIL-Tests von l9963e-lib (`test/hil/test_hil.c`), ~2,5 min |
| `monitor` | Alltagsbeispiel und Dauerlauf: jede Sekunde Zellen, Temperaturen, Fehler, Link-Statistik |
| `monitor-idf` | dasselbe unter ESP-IDF |

## Ablauf

### T0 Vorbereitung (Mensch)

1. Aufbau nach Tabelle, Stack versorgen, ESP32 per USB (UART-Port) an den PC.
2. `board_pins.h` und `CHAIN_*` an den Aufbau anpassen; Commit oder lokal lassen.
3. `pio device list` zeigt den Port (CP210x/CH34x).

### T1 Bring-up (automatisch)

```sh
pio run -e bringup -t upload --upload-port COMx
py tools/run.py --port COMx bringup
```

Bestanden: `BRINGUP RESULT: PASS`. Die 12 Schritte:

| # | Schritt | Bestanden wenn |
|---|---|---|
| 1 | ESP32-Port: SPI-Bus, GPIOs | `l9963e_esp32_init` = ESP_OK |
| 2 | Kettenstart: Wecken, Adressieren, Konfigurieren + Rücklesen | alle Devices antworten, Rücklesen ok; sonst Meldung, welches Device als erstes fehlt |
| 3 | Chip-IDs | `DEV_GEN_CFG.CHIP_ID` = Position in der Kette |
| 4 | Zellspannungen | alle Zellen der Maske im Bereich |
| 5 | VTREF, Chiptemperatur | VTREF 4,6–5,2 V, −20…100 °C |
| 6 | Hardware-Selbsttest (HWSC) | keine BIST-Fehlerbits |
| 7 | Open Wire | keine offene Zelle in der Maske |
| 8 | 200 Lesezugriffe slow | 0 Kommunikationsfehler, Zeit pro Zugriff notiert |
| 9 | slow → fast → slow | 0 Fehler bei 200 Zugriffen fast (SKIP ohne ISOFREQ-Pin) |
| 10 | Fehler nach Löschen | kein Zell-UV/OV, kein Comm-Timeout |
| 11 | FAULT-Eingang | Ruhepegel (SKIP ohne FAULT-Pin) |
| 12 | Sleep und Neustart | Kette schläft und startet wieder |

Bei FAIL: Hinweis unter dem Schritt befolgen, beheben, mit `r` (oder neuem Lauf) wiederholen.
Erst weiter, wenn T1 komplett PASS ist.

### T2 Pin-Strategien (automatisch, App `console`)

```sh
pio run -e console -t upload --upload-port COMx
py tools/run.py --port COMx console --reset start "link bne" "bench 2000" "link txen" "bench 2000" "link none" "bench 2000" "link bne"
```

Bestanden: jede `bench`-Zeile `failed 0, crc 0 echo 0 timeout 0 rolling 0`, jeder Befehl `OK`.
Notieren: µs pro Zugriff je Strategie (erwartet: BNE am schnellsten, „none“ am langsamsten).
Das prüft die „fest verdrahtet“-Konfiguration ohne Umbau: nicht genutzte Pins bleiben auf ihrem
letzten Pegel stehen wie ein Strap.

### T3 Geschwindigkeit und SPI-Takt (automatisch)

```sh
py tools/run.py --port COMx console "fast" "bench 5000" "slow" "clock 1000000" "bench 2000" "clock 4000000" "bench 2000" "clock 2000000"
```

Bestanden: 0 Fehler in allen `bench`-Läufen. Notieren: µs pro Zugriff fast vs. slow.

### T4 Funktionen einzeln (automatisch + Mensch für Sichtprüfung)

```sh
py tools/run.py --port COMx console "cells" "gpios" "faults" "openwire 1" "hwsc 1" "reg 1 0x01" "balinfo 1"
```

| Prüfung | Bestanden wenn |
|---|---|
| `cells` gegen Multimeter an 2–3 Zellen | Abweichung < 10 mV |
| `gpios` | VTREF ≈ 4,9 V; NTC-Werte plausibel (Raumtemperatur), falls bestückt |
| `faults`, `openwire`, `hwsc` | keine Fehlerbits |
| `bal 1 0x1` → **Mensch**: nur Zelle 1 von Device 1 balanciert (LED / Widerstand warm), dann `balinfo 1`, `bal 1 0` | genau diese Zelle, `state 2` (ongoing), nach `bal 1 0` aus |

### T5 HIL-Suite der Library (automatisch, 2 Fragen an den Menschen)

```sh
pio run -e hil -t upload --upload-port COMx
py tools/run.py --port COMx hil --answers-file logs/answer.txt
```

Bei `>>> seen? [y/n]` (Balancing Zelle 1; Silent Balancing Zelle 2 im Schlaf) schaut der Mensch
auf den Aufbau; die Antwort kommt ins Terminal oder als `y`/`n` in `logs/answer.txt`.
Bestanden: `14 Tests 0 Failures` und `HIL RESULT: PASS`. Die Fault-Line-Tests brauchen FAULTL von
Device 1 am FAULT-Eingang und FAULTL→FAULTH zwischen den Devices; ohne diese Verdrahtung
scheitern sie erwartungsgemäß (im Ergebnis vermerken). Was jeder Test beweist: l9963e-lib
`test/hil/README.md`.

### T6 Dauerlauf (automatisch)

```sh
pio run -e monitor -t upload --upload-port COMx
py tools/run.py --port COMx monitor --seconds 1800
```

Bestanden: ein Start, danach 30 min lang jede Sekunde Messwerte, `crc 0, echo 0, timeout 0,
rolling 0`, FAULT-Line ok. Notieren: `frames` am Ende.

### T7 Störfälle (Mensch, Monitor läuft weiter)

```sh
py tools/run.py --port COMx monitor --seconds 600
```

| Aktion | Erwartet |
|---|---|
| isoSPI-Kabel zwischen Device 1 und 2 ziehen | `conversion failed`, nach 3 Fehlern `restarting the chain`, `chain start failed … found mask 0x1` |
| Kabel wieder stecken | nächster Start klappt, Messwerte wieder da |
| Stack-Versorgung aus / ein | wie oben; ESP32 bleibt stabil (kein Reset, kein Watchdog) |
| ESP32-Reset (EN-Taster) | Kette startet neu, auch wenn sie vorher fast lief |

Der Lauf meldet hier erwartungsgemäß Exit 1 (Fehlerzeilen); entscheidend ist das Verhalten.

### T10 Dual Access Ring (Mensch zieht Kabel, App `ring`)

Aufbau: zweites AEK-COM-ISOSPI1 (oberer L9963T) an denselben SPI-Leitungen SCK/SDI/SDO, eigene
Pins `RING_PIN_*` aus `board_pins.h` (S3: NCS 9, TXEN 14, BNE 16, ISOFREQ 17, DIS 18), Jumper wie
beim unteren Board (NSLAVE auf GND, danach Versorgung aus/ein). Sein isoSPI-Ausgang geht an den
**Port H (ISOH)** des letzten Slaves. Kabel k = zwischen Device k und k+1, Kabel 0 = unterer
L9963T – Device 1, Kabel n = Device n – oberer L9963T.

```sh
pio run -e ring -t upload --upload-port COMx
py tools/run.py --port COMx ring          # fragt bei jedem Kabel: ziehen, dann wieder stecken
```

| Schritt | Erwartet |
|---|---|
| Start | `chain ready (dual ring)`, `ring: intact` |
| Kabel k ziehen | Messung läuft weiter (Failover), Check meldet `OPEN above device k`, über oben: Devices > k |
| Kabel k stecken | `ring: intact`, Routing wieder komplett unten |
| zwei Kabel ziehen (Konsole `ring`) | `lost` zeigt die Devices dazwischen |
| Oszilloskop | BNE des oberen L9963T steigt bei Verkehr über den unteren (Antworten in beide Richtungen, DS 4.2.3) |

Bestanden: `RINGTEST RESULT: PASS`. Wichtig: Der Ring ist bisher nur im Simulator getestet; das
Modell nimmt an, dass ein Device mit `isotx_en_h = 0` auf ISOH weder sendet noch empfängt.
Abweichungen (z. B. Antworten kommen oben nicht an) in l9963e-lib `docs/ring.md` festhalten.

### T8 ESP-IDF (automatisch)

```sh
pio run -e monitor-idf -t upload --upload-port COMx
py tools/run.py --port COMx monitor --seconds 120
```

Bestanden wie T6. Hinweis: Liegt `~/.platformio` in einem Git-Repo ohne Commit (z. B. ein leeres
Repo im Benutzerordner), bricht der ESP-IDF-CMake-Schritt beim Lesen der Git-Version ab
(`git-data/head-ref`). Dann mit `GIT_CEILING_DIRECTORIES` auf diesen Ordner bauen, in PowerShell
`$env:GIT_CEILING_DIRECTORIES="C:\Users\<name>"`.

### T9 Oszilloskop (Mensch, optional)

| Messung | Erwartet |
|---|---|
| NCS, SCK | ein 40-Bit-Frame pro NCS-Fenster, SPI-Modus 1, Takt wie `clock_hz` |
| Abstand zwischen Frames | ≥ `inter_frame_us` (Konsole `start` zeigt den Wert) |
| TXEN-Flanke → NCS low | ≥ 2 µs (`pin_setup_ns`, L9963T latcht TXEN bei NCS) |
| isoSPI-Leitungen | Bitrate 333 kbit/s slow bzw. 2,66 Mbit/s fast |

## Ergebnis festhalten

| Schritt | Datum | Ergebnis | Messwerte / Bemerkung | Log |
|---|---|---|---|---|
| T1 Bring-up | | | | |
| T2 Pin-Strategien | | | µs/Zugriff BNE / TXEN / none | |
| T3 Speed / SPI-Takt | | | µs/Zugriff fast / slow | |
| T4 Funktionen | | | Abweichung Multimeter | |
| T5 HIL-Suite | | | x/14, Fragen | |
| T6 Dauerlauf 30 min | | | frames, Fehler | |
| T7 Störfälle | | | | |
| T8 ESP-IDF | | | | |
| T9 Oszilloskop | | | | |
| T10 Dual Ring | | | Kabel 0..n, Failover, Rückweg | |

Danach: HW-Spalte in l9963e-lib `docs/test-matrix.md` um „ESP32“ ergänzen, Befunde ins
Agent-Gedächtnis (`agents`-Repo, Projekt `software/l9963e-esp32`), bei Bedarf neuer Tag von
`l9963e-esp32`.
