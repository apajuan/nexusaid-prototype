# Touch test: first flash on the Waveshare 7" board

This puts a small test program on the board. It draws a dot wherever you
touch the screen. It checks the screen, the touch chip and our pin file, and
nothing else. You only need the board and a USB-C data cable. Nothing else
gets plugged in.

File to flash: `release/nexusaid_touch_test_v2.bin` (269 KB).
SHA-256: `e067153d54cd0295073eccae82e70248bd1cbf361eb8c9d183162e7ac8938a90`

v1 of this file was built for QIO flash mode and does not boot on this board
(the log stops at `ets_loader.c 78` and restarts over and over). v2 uses DIO.
If v1 is on your board, flash v2 over it. If esptool cannot connect while the
board is restarting, use download mode first (step 9).

Total time: about 15 minutes, most of it waiting for the backup.

## Can this brick the board?

No, as long as you only use the commands on this page.

- The part of the ESP32-S3 that accepts new firmware (the ROM bootloader) is
  built into the chip. It cannot be erased or overwritten. Holding BOOT while
  the board starts always gets you back to it, whatever program is on the
  flash.
- The only settings that are permanent are the chip's eFuses (secure boot,
  flash encryption, some pin settings). Nothing on this page touches them.
  Never run a command with `efuse` or `burn` in it.
- Step 5 copies the whole 16 MB flash to your PC before anything is changed.
  With that file you can put the board back exactly as it came.

The worst likely outcome is a black screen, and that is fixed by flashing
again or restoring the backup.

## 1. Install esptool (once)

```sh
sudo pacman -S esptool
esptool version
```

It should print `esptool v5` or newer. The older `esptool.py` with
underscores (`write_flash`) also works; swap `-` for `_` in the commands.

## 2. Serial port permission (once)

```sh
sudo usermod -aG uucp $USER
```

Log out and back in. `groups` should now list `uucp`.

## 3. Plug in the board

1. Use the USB-C port labelled **USB** (not the one labelled UART).
2. Use a cable that carries data. Some phone charging cables do not.
3. Find the port:

```sh
ls /dev/ttyACM*
```

It is usually `/dev/ttyACM0`. If you are not sure, unplug, run the command,
plug in, run it again. The new name is the board. The commands below use
`/dev/ttyACM0`; change it if yours is different.

## 4. Check the board answers

```sh
esptool --port /dev/ttyACM0 flash-id
```

Good result: it says `Chip type: ESP32-S3`, and `Detected flash size: 16MB`.
Write down the flash size. If it says something other than 16MB, stop and
send the output.

If it says it cannot connect, put the board in download mode (step 9) and try
again.

Then check that the factory left the chip unlocked:

```sh
esptool --port /dev/ttyACM0 get-security-info
```

Look for `Secure Boot: Disabled` and `Flash Encryption: Disabled` (wording may
differ a little). If either says enabled, stop and send the output. Do not
flash.

## 5. Back up the factory flash

This copies all 16 MB to a file. Keep it forever.

```sh
mkdir -p ~/nexusaid-backup && cd ~/nexusaid-backup
esptool --port /dev/ttyACM0 read-flash 0 0x1000000 waveshare_lcd7_factory.bin
```

It takes a few minutes. When it ends, the file must be exactly 16777216 bytes:

```sh
ls -l waveshare_lcd7_factory.bin
```

Now check the copy against the board, byte for byte:

```sh
esptool --port /dev/ttyACM0 verify-flash 0 waveshare_lcd7_factory.bin
```

It must end with `Verification successful` (or `digest matched`). If not, run
the backup again.

Save a checksum and copy the file somewhere else too (USB stick, Google
Drive):

```sh
sha256sum waveshare_lcd7_factory.bin > waveshare_lcd7_factory.bin.sha256
```

## 6. Flash the touch test

From the repository folder:

```sh
sha256sum release/nexusaid_touch_test_v2.bin
esptool --port /dev/ttyACM0 write-flash 0x0 release/nexusaid_touch_test_v2.bin
```

The checksum should match the one at the top of this page. esptool checks
the data after writing (`Hash of data verified`) and restarts the board. If
the screen stays the same, press **RESET** once.

Do not use `erase-flash`. It is not needed.

## 7. What you should see

| What | Means |
|---|---|
| Green border round the screen | Touch chip found |
| Red border | Screen works, touch chip did not answer |
| 8 colour bars at the top: red, green, blue, white, yellow, cyan, magenta, grey | Colour wiring right |
| A small white square in each of the 4 corners | Picture not shifted |
| Square at top right blinking once a second | Program running |
| A dot where your finger is | Touch works and lines up |
| Numbers at bottom right | Last touch, x (0-799) then y (0-479) |
| Grey box with X, bottom left | Touch it to clear the dots |

Try these and note what happens:

1. Touch each corner. The dot should appear under your finger, not mirrored.
   Top left should read about `0000 0000`, bottom right about `0799 0479`.
2. Draw a slow line across the screen. It should follow your finger.
3. Put two fingers down. Each one gets its own colour.

Take a photo of the screen and send it, plus anything that looks wrong.

## 8. Read the log (optional but useful)

The test prints everything it finds on the same USB port:

```sh
python -m serial.tools.miniterm /dev/ttyACM0 115200
```

Press RESET to see it from the start. Quit with `Ctrl+]`. Lines to look for:

- `I2C device at 0x..` for each chip on the bus (expect 0x5D for touch, and
  the expander's addresses such as 0x24 and 0x38)
- `touch chip '911' at 0x5D, says screen is 800 x 480`
- `finger 0: x=.. y=..` each time you touch

Copy the whole log and send it. It tells us a lot even if the screen stays
black.

## 9. Download mode by hand

Use this if esptool says it cannot connect, or the port disappears.

1. Hold **BOOT**.
2. Press and release **RESET**.
3. Let go of **BOOT**.
4. Run `ls /dev/ttyACM*` again (the name can change) and retry the command.
5. After flashing, press **RESET** to start the new program.

If the port does not show up at all, unplug the cable, hold BOOT, plug the
cable back in, then let go of BOOT. This always works, because it starts the
chip's built-in bootloader before any program on the flash runs.

## 10. Put the factory firmware back

Any time you want the board as it came:

```sh
cd ~/nexusaid-backup
sha256sum -c waveshare_lcd7_factory.bin.sha256
esptool --port /dev/ttyACM0 write-flash 0x0 waveshare_lcd7_factory.bin
```

This writes the full 16 MB back, so it takes a few minutes. Press RESET when
it finishes.

## Browser instead of the command line

`release/flash.html` can flash the touch test from Chrome or Chromium (not
Firefox). It cannot make the backup, so do steps 1 to 5 first anyway.

```sh
cd release
python3 -m http.server 8000
```

Open `http://localhost:8000/flash.html`, press Connect under "Touch test" and
pick `ttyACM0`. Do not tick "Erase device".

## Building it yourself

```sh
cd firmware
pio run -e touch_test -t upload --upload-port /dev/ttyACM0
```

Source: `firmware/touch_test/touch_test.cpp`. Pins come from
`firmware/hal/board_waveshare_lcd7.h`, the same file the hub uses. If touches
land mirrored or swapped, change `kTouchSwapXY`, `kTouchMirrorX` or
`kTouchMirrorY` there.
