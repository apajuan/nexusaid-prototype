# NexusAid hub firmware

Firmware, tests, simulator and wiring checks for the NexusAid diabetes kit
hub: a 7 inch ESP32-S3 touch screen board (Waveshare ESP32-S3-Touch-LCD-7 Rev1.2, 800 x 480) that
collects glucose readings from an Accu-Chek Instant over Bluetooth, keeps the
insulin dose schedule, watches the insulin pocket temperature and sounds
alarms.

Version 0.2.13. The screen, touch and menus run on the real board (v0.2.x).
Sensors, buzzer, battery parts and the meter have not been tried on it yet;
`docs/BENCH_DAY.md` lists what to check. `docs/RECHECK_v0.2.8.md` lists the
problems found in the full recheck of 24 Dec 2026.

## What is where

| Folder | What |
| --- | --- |
| `firmware/app/` | All the rules: schedule, alarms, glucose, log. Plain C++, runs on the PC too. Every default is in `config_defaults.h`. |
| `firmware/ui/` | LVGL 9.5.0 screens (800 x 480). |
| `firmware/hal/` | Hardware drivers: `esp/` for the board, `sim/` fakes for the PC. Every pin and address is in `board_waveshare_lcd7.h`. |
| `firmware/main/` | ESP-IDF entry point for the hub and the fake meter. |
| `firmware/test/` | Unit tests (doctest), U1 to U16 and more. |
| `firmware/sim/` | PC simulator and scenario scripts for the testing plan. |
| `fake-meter/` | Fake glucose meter for a spare ESP32 board. |
| `tools/` | `nexus_log.py`: turns the log into the testing plan tables. |
| `hardware/` | Every part and wire (`design.toml`), wiring checks, circuit simulations. |
| `docs/` | Gaps and decisions, pin map, wiring, flashing, bench day. |
| `release/` | Ready-to-flash images and a browser flasher page. |

## Setup on Arch Linux

```sh
sudo pacman -S python-pipx sdl2-compat zlib ngspice
pipx install platformio==6.2.0
sudo usermod -aG uucp $USER     # serial ports; log out and in
```

(On older installs the SDL package is `sdl2`. ngspice is only for the
circuit simulations.)

All versions are pinned in `firmware/platformio.ini`: ESP-IDF 6.1.1 through
platform espressif32 9.0.0, LVGL 9.5.0, esp_littlefs 1.23.4, doctest 2.4.12.

## Build, test, simulate, flash

Run everything at once (do this before any flash):

```sh
scripts/check.sh            # all targets and tests
scripts/check.sh --quick    # skip the two ESP32 builds
```

One at a time, from `firmware/`:

```sh
pio run -e native_test -t exec       # unit tests
pio run -e sim -t exec               # simulator window, press H for keys
pio run -e hub                       # hub firmware
pio run -e hub -t upload             # flash it (see docs/FLASHING.md)
pio run -e fake_meter -t upload      # fake meter on a spare ESP32
```

The simulator also runs scenario files with checks, and takes screenshots:

```sh
.pio/build/sim/program --headless --fresh --script sim/scenarios/gaps.txt
.pio/build/sim/program --shots       # every screen to sim_out/
```

The hub screen also runs in a web browser (`release/web/`, built by
`scripts/build_web.sh` with Emscripten): the same screen and app code, with a
control panel for the fake meter, temperature, battery, SD card and clock.

```sh
cd release/web && python3 -m http.server 8000   # then open http://localhost:8000
```

Other tools, from the repo root:

```sh
python3 tools/nexus_log.py events.csv --out results/   # log to CSV tables
python3 hardware/check_design.py --docs docs           # wiring checks, rewrite PINMAP/WIRING
python3 hardware/spice/sim.py                          # circuit simulations
```

The same firmware also builds with plain ESP-IDF 6.1.1:

```sh
cd firmware && idf.py set-target esp32s3 && idf.py build
```

## Test results (0.2.13, 1 Jan 2027)

| Check | Result |
| --- | --- |
| Unit tests | 56 test cases, 38,991 checks, all pass |
| Simulator scenarios (testing plan 1.1 to 2.3, the six gaps, screens, recheck, every view, the last time) | 402 checks, all pass |
| Hub firmware | builds, 1.69 MB, 60% of the app partition free |
| Log tool | 8 tests pass |
| Wiring checks | 164 pass |
| Virtual bench (real drivers on the wiring) | 49 pass; 26 of 26 planted wiring mistakes are caught. Also passes with the SHT4x at 0x45 and 0x46, and with an SHT31 |
| Circuit simulations | 36 pass; see `hardware/spice/RESULTS.md` |

## Documents

- `docs/GAPS.md`: the six gaps, Apa's decisions, extra choices, wiring changes.
- `docs/PINMAP.md` and `docs/WIRING.md`: written from `hardware/design.toml`.
- `docs/FLASHING.md`: flashing on Arch Linux, or from the browser.
- `docs/RECHECK_v0.2.8.md`: what the full recheck found and fixed.
- `docs/HISTORY.md`: what was tried on the real board, and meter notes.
- `docs/TOUCH_TEST.md`: first flash on a new board, with a backup.
- `docs/BATTERY_CHECKLIST.md`: steps for the technician who wires the cell.
- `docs/BENCH_DAY.md`: what to do when the parts arrive.
- `hardware/spice/RESULTS.md`: circuit simulation results and the estimates used.

## Fake meter

The fake meter speaks the same Bluetooth Glucose Service as the Accu-Chek
Instant, so the whole reading path can be tested before the real meter is
paired. The real meter may behave a little differently (pairing steps,
timing, how it flags control solution), so it must still be tested on bench
day (step 4).

## Licences

- LVGL: MIT.
- Google Sans Flex font (all text on the screen, `firmware/ui/fonts/nx_*.c`):
  SIL Open Font License 1.1, in `firmware/ui/fonts/src/OFL.txt`.
- Material Symbols icons (`firmware/ui/fonts/nx_i*.c`): Apache License 2.0, in
  `firmware/ui/fonts/src/icons/LICENSE.txt`.
- doctest: MIT.
- esp_littlefs: MIT. ESP-IDF and NimBLE: Apache 2.0.
