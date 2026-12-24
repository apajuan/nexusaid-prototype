# Full recheck, 24 Dec 2026 (v0.2.8)

Everything was read again from the start: firmware, pin file, wiring list,
diagram, circuit simulation and guides. The old tests all passed on v0.2.7,
but they did not cover the problems below. Each fix marked "test" now has
its own test.

## Problems found and fixed

| # | What was wrong in v0.2.7 | What you would have seen | Checked by |
| --- | --- | --- | --- |
| 1 | The hub waited for the wrong signal before drawing the next picture. In about 1 of 10 frames [estimate] it drew into the picture still on screen. | Flicker while scrolling. Much worse with two drawing cores (v0.2.3 to v0.2.6). | Read against the ESP-IDF 6.1.1 driver. Must be seen on the board. |
| 2 | The whole log was loaded into memory at power-on. | After roughly three months [estimate] the hub would run out of memory and restart over and over. | test |
| 3 | The meter's record number was saved before the reading itself. | A power cut at that moment lost the reading for good. | test |
| 4 | "Forget meter" and pairing the same meter again. | Every old reading was saved a second time. | test |
| 5 | Meter memory cleared. | Only the newest reading came in; tests done just before it were skipped. | test |
| 6 | After pairing, the hub looked for the meter by name. A meter that sends its name only when asked would not be found. | Pairing works, but later readings never arrive by themselves. | Builds; needs the real meter |
| 7 | A long first sync was handled in one go. | Frozen screen, or a restart in the middle. | Builds; needs the real meter |
| 8 | If the clock chip did not answer at power-on, it was asked again only after an hour. | Up to an hour with no dose reminders. Now asked every 10 s. | test |
| 9 | The chip that switches the screen light was tried only once. | One bad contact at power-on: dark screen until the next restart. | Builds |
| 10 | Touch chip not answering during a tap. | The hub thinks a finger is still down and never turns the screen off. | Builds |
| 11 | Self-test, touch step: the crosses were drawn 20 px away from where the tap was expected. | A good touch panel fails the test. | test |
| 12 | Self-test, light step: it stepped through brightness levels this board does not have, and leaving at 0 % kept the screen dark, also during alarms. | A dark hub until power-off. | test |
| 13 | Parts of the screen were redrawn 4 times a second with nothing changed. | Wasted drawing time. | test |
| 14 | The number pad stayed open when pairing stopped. | No message about what went wrong. | test |
| 15 | The full .bin file clears the saved settings. | Dose times silently back to 7 AM, 12 PM and 8 PM after an update. There is now an update file that keeps them. | Image compared byte by byte |
| 16 | The version shown in Settings was still 0.1.1. | You could not tell which firmware was on the board. | Seen in the image |

## Changed after the recheck (v0.2.9)

- A low reading now sounds the alarm even if the meter dates it more than
  2 hours ago (Apa, 24 Dec 2026, decision 12).
- In v0.2.8, a first sync with many old readings could write one notice line
  in the log for each of them. The hub now waits for the end of the sync.

## Wiring: no wrong wire found

- Every GPIO, plug and I2C address was compared with the pin file, with
  Waveshare's board support files and with the labels on Apa's board photo.
- The parts in the power path (cells, fuse, INA219, IP5306, switch) are in
  the right order, and the INA219 is the right way round.
- The 2N5551 leg order in the drawing is right (flat side facing you: E B C).
- In the photo, the I2C plug's voltage pads are on the 3V3 side. Still
  measure 3.3 V on that plug before connecting a sensor.

Added to the drawing and the guides, because they were missing:

- Join the three cells only when they read within 0.05 V of each other.
- The base end of the USB-C lead is cut, and only 5 V and GND are used. It
  never goes into the IP5306 board's own USB-C port.
- Bench day: does the kit start by itself after 2 minutes switched off? Some
  IP5306 boards need a button press.
- Bench day step 7 gave the wrong expected resistance for the I2C lines
  (2.4k). The right values are 1.1k to 1.6k.

## Still not known until the parts are on the bench

- Whether fix 1 removes the flicker. v0.2.8 still draws with one core.
- Bluetooth with the real Accu-Chek Instant.
- TF slot pins (taken from Waveshare's 4.3B board).
- The board's own I2C pull-up value, and how much current the hub draws.
