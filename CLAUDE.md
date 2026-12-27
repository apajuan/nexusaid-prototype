# NexusAid hub: notes for Claude Code

NexusAid is a portable diabetes kit for a Grade 12 capstone project. This
repository holds the hub: firmware, PC simulator, tests, wiring and flashing
guides. Apa is the group's consultant and writes the software.

Start with `README.md` (folders and commands), then `docs/GAPS.md` (every
decision and why). `docs/HISTORY.md` has what was tried on the real board.

## Current state (27 Dec 2026)

- Version 0.2.9. Screen, touch and menus were seen working on the real board
  in v0.2.x. v0.2.8 and v0.2.9 have not been run on it yet.
- Not tried on real hardware: sensors, buzzer, battery parts, TF card, and
  Bluetooth with the real meter.

Open items, in order:

1. Flash v0.2.9 and scroll the Settings page for 10 seconds. Is the flicker
   gone? If yes, two drawing threads can be tried again for speed.
2. Pair the real Accu-Chek Instant and check that readings arrive by
   themselves.
3. Work through `docs/BENCH_DAY.md` as the parts arrive, and replace the
   values marked `[est]` in `hardware/design.toml` with measured ones.
4. The group still has to rewrite testing plan section 2.3 and test AS1 (no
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
- The backlight is on or off only. It cannot dim.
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

- To update a board and keep dose times, alarm limits and meter pairing,
  write only the app at 0x10000 (the `_update.bin` file in `release/`).
- A full image at 0x0 clears those settings. Say so before giving that command.
- Never run `erase-flash` or anything with `efuse` or `burn` unless Apa asked
  for it. `erase-flash` also deletes the log.
- A new release needs the version in `firmware/app/version.h`, both .bin
  files in `release/`, and the names in `docs/FLASHING.md`.
- `scripts/build_hub_cmake.sh` was made for a cloud machine that could not
  download the libraries. `pio run -e hub` is the normal way.
  The files in `release/` came from the script. A `pio` build was checked on
  27 Dec 2026 (it builds), but has not been run on the board.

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
