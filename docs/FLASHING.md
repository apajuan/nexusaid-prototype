# Flashing the hub (Arch Linux)

There are two files for the hub board (Waveshare ESP32-S3-Touch-LCD-7
Rev1.2), both in `release/`:

| File | Address | Use it when | What it keeps |
| --- | --- | --- | --- |
| `nexusaid_hub_waveshare_v0.2.13_update.bin` | 0x10000 | the board already runs v0.2.0 or newer | everything: log, dose times, alarm limits, meter pairing |
| `nexusaid_hub_waveshare_v0.2.13.bin` | 0x0 | new board, or the update does not start | the log only. Dose times and alarm limits go back to the defaults and the meter must be paired again |

After using the full file, always check the dose times on the Schedule page.

## 1. Install the flasher (once)

Pick one:

```sh
sudo pacman -S python-pipx
pipx install esptool          # small, flashing only
```

or the full build tools:

```sh
pipx install platformio==6.2.0
```

## 2. Serial port permission (once)

On Arch the serial ports belong to the `uucp` group.

```sh
sudo usermod -aG uucp $USER
```

Log out and back in (or reboot). Check with `groups`; it should list `uucp`.

## 3. Connect the hub

1. Turn the kit off.
2. Unplug the USB-C power lead from the hub (decision 3: only one 5 V source
   at a time).
3. Plug the PC cable into the hub's USB-C port.

## 4. Find the port

```sh
ls /dev/ttyACM* /dev/ttyUSB* 2>/dev/null
```

- `/dev/ttyACM0`: the board's USB-C goes straight to the ESP32-S3 (native USB).
- `/dev/ttyUSB0`: the board has a USB-serial chip (CH340 or CP2102).

If both or neither show, unplug the cable, run the command, plug it in and
run it again. The new name is the hub.

## 5. Flash

With esptool:

For the Waveshare ESP32-S3-Touch-LCD-7 Rev1.2 (the real board):

```sh
# update a board that already runs the hub firmware
esptool --chip esp32s3 --port /dev/ttyACM0 --baud 460800 \
  write-flash 0x10000 release/nexusaid_hub_waveshare_v0.2.13_update.bin
```

```sh
# new board, or after the touch test
esptool --chip esp32s3 --port /dev/ttyACM0 erase-flash
esptool --chip esp32s3 --port /dev/ttyACM0 --baud 460800 \
  write-flash 0x0 release/nexusaid_hub_waveshare_v0.2.13.bin
```

The erase clears everything, also the log. Only do it the first time.
To go back to v0.2.7, write `release/nexusaid_hub_waveshare_v0.2.7.bin` at 0x0.
`release/nexusaid_hub_v0.1.1.bin` is for the old ZX7D00CE01 board. Do not
put it on the Waveshare board.

To build the .bin yourself: `scripts/build_hub_cmake.sh` (see the notes in
the script).

(Older esptool 4.x spells it `write_flash`.)

Or build and flash from source with PlatformIO:

```sh
cd firmware
pio run -e hub -t upload --upload-port /dev/ttyACM0
```

## 6. If it will not connect: download mode by hand

1. Hold the **BOOT** button.
2. Press and release **RESET** (RST).
3. Let go of **BOOT**.
4. Run the flash command again. With native USB the port may change name;
   check step 4 again.
5. When it finishes, press **RESET** once to start the new firmware.

## 7. Serial monitor

```sh
pio device monitor -p /dev/ttyACM0 -b 115200
```

or, without PlatformIO:

```sh
python -m serial.tools.miniterm /dev/ttyACM0 115200
```

Type `help` for the commands. Useful ones: `version`, `selftest`, `i2cscan`,
`time set 2026-12-20 08:00:00`, `log tail`.

On boot the hub prints its version and build date, and shows them on the
screen and in Settings > Records and about.

## Flash from the browser instead

`release/flash.html` uses ESP Web Tools, so nothing needs installing.

```sh
cd release
python3 -m http.server 8000
```

Open `http://localhost:8000/flash.html` in Chromium or Chrome (not Firefox),
press Connect and pick the port. Do not tick "Erase device" when updating:
that deletes the log in flash.

## Fake meter (spare ESP32 board)

```sh
esptool --chip esp32 --port /dev/ttyUSB0 --baud 921600 \
  write-flash 0x0 release/nexusaid_fake_meter_v0.1.0.bin
pio device monitor -p /dev/ttyUSB0 -b 115200
```

The PIN to type on the hub is printed on the serial port (default 123456).
Commands: `add 85`, `addctrl 110`, `list`, `clear`, `adv on`, `adv off`,
`help`.
