# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

# NexusAid hub: notes for Claude Code

NexusAid is a portable diabetes kit for a Grade 12 capstone project. This
repository holds the hub: firmware, PC simulator, tests, wiring and flashing
guides. Apa is the group's consultant and writes the software.

Start with `README.md` (folders and commands), then `docs/GAPS.md` (every
decision and why). `docs/HISTORY.md` has what was tried on the real board.

## Current state (1 Jan 2027)

- Version 0.2.13. Screen, touch and menus work on the real board. The flicker
  while scrolling is fixed (seen on the board). Scrolling is steady but slow,
  7 to 10 pictures per second.
- The TF card is found at start-up and `status` says ok. Reading a log back
  from it has not been checked.
- Not tried on real hardware: sensors, buzzer, battery parts, and Bluetooth
  with the real meter.

Open items, in order:

1. Pair the real Accu-Chek Instant and check that readings arrive by
   themselves.
2. Work through `docs/BENCH_DAY.md` as the parts arrive, and replace the
   values marked `[est]` in `hardware/design.toml` with measured ones.
3. The group still has to rewrite testing plan section 2.3 and test AS1 (no
   SMS, test mode switch). That is paper work, not firmware.

## Hardware facts that are easy to get wrong

- The board is a Waveshare ESP32-S3-Touch-LCD-7 Rev1.2, 800 x 480. The
  original handoff names a ZX7D00CE01. That is wrong. Never flash
  `release/nexusaid_hub_v0.1.1.bin` on the Waveshare board.
- The meter is an Accu-Chek Instant. Older notes say Contour Next One.
- The flash must be in DIO mode. A QIO image restarts forever at
  `ets_loader.c 78`.
- The board has no GPIO header, only plugs. The sensors share the I2C plug
  (GPIO8 and 9, 100 kHz) with the touch chip. The buzzer is on GPIO6 (Sensor
  AD plug). GPIO4 in old notes is out of date.
- The buzzer is an active one: it makes its own tone and can only be switched
  on and off. The alarm levels differ by rhythm (`app/sound_patterns.h`), and
  a timer does the beeps, not the main loop. Old notes say passive piezo.
- The temperature sensor is an SHT4x (0x44, 0x45 or 0x46), not the SHT31 in old
  notes. Never send it SHT31 commands: 0x24 turns its heater on. `ShtSensor`
  in `hal/esp/esp_sensors.cpp` checks which chip is there first. 3V3 goes to its VIN pin, not 3Vo.
- The backlight is on or off only. It cannot dim.
- `kLcdVsyncFront` is 28 on purpose, not Waveshare's 4. A shorter pause brings
  the flicker back. More drawing load may too (`docs/HISTORY.md`).
- The hub gets 5 V from a separate USB-C lead. The hinge cable carries no
  5 V. Unplug that lead before plugging in the PC.
- Pins live in `firmware/hal/board_waveshare_lcd7.h`. Parts and wires live in
  `hardware/design.toml`. Change both together. `docs/PINMAP.md` and
  `docs/WIRING.md` are written by `hardware/check_design.py`, so do not edit
  them by hand.

## Build, test, flash

The setup for Arch Linux is in `README.md`. From the top folder:

```sh
scripts/check.sh --quick     # tests only, no ESP32 builds
scripts/check.sh             # everything, do this before a flash
```

From `firmware/`: `pio run -e hub` builds the hub. The first build downloads
ESP-IDF and takes several minutes.

One unit test, by name (doctest, `*` is a wildcard, `-ltc` lists them), from
`firmware/`:

```sh
pio run -e native_test -s && .pio/build/native_test/program -tc="Gap 1*"
```

One simulator scenario, from `firmware/`:

```sh
pio run -e sim -s && .pio/build/sim/program --headless --fresh --script sim/scenarios/gaps.txt
```

Without PlatformIO, the unit tests also build with CMake, from the top folder
(this build has the address sanitizer on):

```sh
cmake -S firmware/host -B build/host -DNEXUS_BUILD_SIM=OFF && cmake --build build/host -j 4 && build/host/nexus_tests
```

After a change to `hardware/design.toml`, from the top folder:

```sh
python3 hardware/check_design.py --docs docs    # checks, and rewrites PINMAP and WIRING
python3 hardware/bench/run_bench.py             # real drivers on the virtual wiring, rewrites its RESULTS.md
```

- To update a board and keep dose times, alarm limits and meter pairing,
  write only the app at 0x10000 (the `_update.bin` file in `release/`).
- A full image at 0x0 clears those settings. Say so before giving that command.
- Never run `erase-flash` or anything with `efuse` or `burn` unless Apa asked
  for it. `erase-flash` also deletes the log.
- A new release needs the version in `firmware/app/version.h`, both .bin
  files in `release/`, and the names in `docs/FLASHING.md`. The browser
  flasher also needs `release/parts/nexusaid_hub.bin` (same file as
  `_update.bin`) and the version in `release/manifest_hub.json`. `README.md`
  names the version too.
- `scripts/build_hub_cmake.sh` was made for a cloud machine that could not
  download the libraries. `pio run -e hub` is the normal way.
  The release files up to v0.2.10 came from the script. v0.2.11 and later
  are `pio` builds.

## How the code fits together

The same `app/`, `ui/` and `hal/runtime.cpp` run on the board and in the
simulator. Only the drivers differ (`hal/esp/` or `hal/sim/`).

- `app/hub.*` (`Hub`) holds all state and rules. It never calls hardware. It
  gets inputs (`on_temperature`, `on_glucose`, `tick`) and hands back a list of
  `Request`s (play a sound, set the clock, pair the meter).
- `hal/runtime.*` (`Runtime`) is the glue. Each `step()` reads the clock and
  sensors, calls `Hub::tick`, runs the requests and copies the log to the card.
  `app/` must not include `hal.h`. New hardware needs an interface in
  `hal/hal.h`, a real and a fake driver, and a field in `Platform`.
- `ui/` reads `Hub` getters and calls `Hub` actions. `ui::refresh()` runs 4
  times a second.
- The look lives in `ui/ui_common.*`: colours, tiles, buttons, text placed by its
  baseline. Everything `refresh()` calls must change only what is different
  (`set_text`, `set_color`, `set_hidden`), or the whole screen is redrawn 4 times
  a second. `expect idle_redraw` in the scenarios checks that. Fonts and icons
  come from `ui/fonts/src/make_fonts.py`; a new letter or icon must be added
  there. `sim/scenarios/views.txt` makes a picture of every page and pop-up.
- LVGL's memory comes from PSRAM on the board (`hal/esp/esp_display.cpp`), to keep
  internal RAM for Bluetooth. Check `ram` in the `perf:` line after adding screens.
- One task does all of this, so there are no locks. Bluetooth and console
  tasks only queue work for it (`firmware/main/main.cpp`). A slow call there
  freezes the screen and can trip the watchdog.
- Alarms are worked out again on every tick. `Hub::conditions()` lists what is
  true now, and `AlarmManager` decides order, sound and silence.
- The event log is the database. At boot `Hub::replay()` reads `events.csv`
  from flash to rebuild readings, injections and the meter's last record
  number. Settings are in NVS. So a change to a log line can break three
  things: `replay()`, `tools/nexus_log.py`, and logs already on the board.

Tests:

- Unit tests use `Rig` in `firmware/test/fixture.h`: a `Hub` on storage in
  memory, with a clock the test moves (`advance`, `reboot`, `set_clock`).
- Scenario files drive the real screens. The commands (`start`, `advance`,
  `press <object id>`, `expect ...`) are in `firmware/sim/sim_main.cpp`.
- The virtual bench compiles the I2C, sensor, output and storage drivers
  against small stand-ins in `hardware/bench/fake_idf/`. If one of those
  drivers uses a new ESP-IDF call, add it there too.
- `pio` lists its source folders in `platformio.ini`, and CMake in
  `firmware/main/` and `firmware/host/`. A new folder must go in all of them.

## Rules for the code

- Rules and logic go in `firmware/app/` as plain C++ with no ESP or LVGL
  calls, so they can be tested on a PC. Every default value is in
  `firmware/app/config_defaults.h`.
- Each fix or new behaviour gets a unit test or a simulator scenario.
- Records are written to internal flash first, then copied to the SD card.
- Durations use the monotonic clock. Wall time is only for dose times and log
  lines.
- Library versions are pinned. Do not raise one without asking.
- The alarm rules in `docs/GAPS.md` are Apa's decisions. Do not change alarm
  behaviour without asking, and add new decisions to that file.
- Silence pauses only the alarms that are sounding. A new alarm during the
  pause must still sound. A low reading alarms even with an old meter time.

## Working with Apa

- Plain language and short sentences. Give sources, and mark estimates.
- Give terminal commands as one line to copy and paste. Apa uses Arch Linux.
- Keep what the teachers asked for apart from technical choices.
- It is a student budget. Do not add parts without the reason and the price.
- Commit often. An earlier workspace was wiped and work was lost.
- This repository is public. Keep names, school details and health data out.

## Original handoff files

The requirements (R numbers in the code), testing plan, case model and old
simulator are not in this public repository because they name the school. If
Apa has unpacked them, they are in `handoff/` (ignored by git). Where they
disagree with `docs/GAPS.md`, `docs/GAPS.md` is right.
