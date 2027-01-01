# Bench day

The order of work on the day the parts arrive. Do the steps in order; each
one only adds one new thing, so a fault is easy to find. Write the result on
the line under each step.

Everything here was already tested without the hardware (unit tests,
simulator, wiring checks, circuit simulations; see `README.md`). These steps
check only what needs the real parts. Values marked [est] in
`hardware/design.toml` and `hardware/spice/RESULTS.md` are the ones to
measure.

You need: the hub, a USB-C cable to the PC, a multimeter, the sensor
modules, the hinge cable, the one-cell battery part (finished by the technician, `docs/BATTERY_CHECKLIST.md`), a phone
with a sound meter app, and the Accu-Chek Instant with control solution.

## Before you start

- Remove the 200 ohm resistor on the DS3231 module (next to the small diode,
  usually marked 201). It charges the CR2032, which is unsafe. See
  `docs/GAPS.md`.
- Check that the buzzer base pull-down is 10k, not 100k.
- The battery part is wired and signed off with `docs/BATTERY_CHECKLIST.md`.
- USB-C power lead: at the base end only the 5 V and GND wires are used.
  Find them with a meter, because the colours differ between brands.

## 1. Bare board on USB only

Plug only the PC cable into the hub. No sensors. Flash (`docs/FLASHING.md`).
Hold a finger on the screen while it starts to enter the self-test, or type
`selftest` on the serial port.

- Port name: `/dev/ttyACM0` from the port marked "USB" (native USB), and
  `/dev/ttyUSB0` or `/dev/ttyACM1` from the port marked "UART1"? ______
- Screen shows colour bars with the right colours and a sharp 1-pixel grid? ______
  If colours are swapped or the picture shifts, the panel timings in the
  board file are estimates [est]; try `kLcdPclkActiveNeg` the other way first.
- I2C scan finds GT911 (0x5D) and the CH422G (0x23, 0x24, 0x26, 0x38)? ______
- Self-test step 10: does the screen go dark for 3 seconds and come back?
  ______ (On or off only; this board cannot dim.)
- On the Glucose page, scroll the list of readings up and down for 10 seconds
  (it needs 6 or more readings). Any flicker? ______
  (v0.2.8 changed how the picture is swapped; see `docs/RECHECK_v0.2.8.md`.)
- Card in the board's TF slot: self-test SD step PASS? ______ (SPI pins
  11/12/13 come from Waveshare's 4.3B board; if this fails, check the
  7 inch schematic and fix `kSdMosi`, `kSdSck`, `kSdMiso`.)
- "I2C 3V3 5V" pads beside the I2C plug: which way are they set? ______
  Apa's photo shows them on 3V3, but measure it anyway. Meter between the I2C plug's VCC and GND: 3.3 V? ______
- Meter from the Sensor AD plug's AD pin to GND: 0 V when silent, and close
  to 3.3 V during the long beep (`sound low` on the serial port)? ______ If it
  stays at 0 V or sits in between, the AD pin has a divider or filter on the
  board, and the buzzer needs another pin.
- Board's own SDA/SCL pull-ups (power off, meter from SDA to VCC on the
  I2C plug): ______ ohm. The design assumes 2.2k [est]; it may be 4.7k,
  which is also fine. If it is lower than
  2k, cut the pull-ups on the DS3231 module (4.7k network) so the bus stays
  under 3 mA; re-run `python3 hardware/check_design.py` with the number.
- Power-up with the buzzer driver fitted: does the buzzer stay silent, also while
  flashing? ______

## 2. Sensors one at a time

Turn off before each change. After each one, run `i2cscan`.

| Add | Expect on the sensor bus | Seen |
| --- | --- | --- |
| DS3231 module (lid) | 0x68 and 0x57 | ______ |
| Hinge cable, then SHT4x (base) | 0x44 (0x45 or 0x46 is also fine) | ______ |
| INA219 (base) | 0x40 | ______ |

- Set the clock: `time set YYYY-MM-DD HH:MM:SS`. Turn off for a minute, turn
  on: time kept? ______
- Self-test temperature reading close to a room thermometer? ______
- Self-test INA219 voltage close to the multimeter on the pack? ______

## 3. Current from the battery

Run from the cell through the switch. Read the current with
`status` on the serial port (INA219), or a multimeter in the 5 V lead.

| State | Pack current (mA) | 5 V current (mA) [est 5 V] |
| --- | --- | --- |
| Screen on | ______ | ______ [520] |
| Screen off | ______ | ______ [170] |
| Alarm sounding | ______ | ______ |

- Screen off draw must stay well above the IP5306 cut-off of 45 mA (at 5 V).
  Margin: ______ mA. If it is below about 90 mA, stop: the IP5306 may turn
  the 5 V off. Talk to Apa before going on.
- Cell current with the screen on (est 870 mA, stop above 1500 mA): ______
- Voltage at the cell's tabs minus the voltage the hub shows, divided by the
  cell current: ______ ohm (est 0.2, without the cell's own resistance). Add
  0.05 and put it in `kPackPathOhms`. Battery % depends on it.
- Put the measured values into `current_5v_ma` in `hardware/design.toml` and
  run `python3 hardware/spice/sim.py` for a new runtime estimate.

## 4. Pair the Accu-Chek Instant

The group bought the Accu-Chek Instant (21 Dec 2026). It pairs with one
device at a time. Pairing it to the hub unpairs it from any phone app
(mySugr), and the other way round.

Settings > Glucose meter > Pair meter. On the meter: turn it off, then hold
the bottom button until the Bluetooth symbol flashes (Roche quick reference
guide). The hub lists it as "Accu-Chek, serial ..." (it advertises as
"meter+<serial>"). Tap it, then type the 6-digit PIN printed on the label
on the back of the meter. The Instant does not show the PIN on its screen.

- Paired? ______
- A blood test (finger prick, with consent) arrives on the hub? Time from
  result to hub: ______ s
- A control solution test arrives and is marked Control? ______
  The hub treats a record as control if the meter marks it as type
  "control solution" or location "control solution". Tidepool's uploader
  also skips Accu-Chek records of type 4 ("unlisted values"). The hub does
  not skip those yet. If a control test shows up as a normal reading, or
  does not arrive at all, write down what the hub log shows and tell Apa.
  If control results do not arrive over Bluetooth, testing plan 1.1 needs
  finger-prick tests.
- Turn Test mode on, do a control test: alarm and "test mode" in the log? ______
- The Instant reads down to about 10 mg/dL (Tidepool notes). The hub still
  shows "LO" under 20 (R4.1.8) and logs the real number.

## 5. Touch corners

Self-test step 6: tap the four corners and the centre.

- Raw and mapped points within about 10 px of each target? ______
  If not, change `kTouchSwapXY`, `kTouchMirrorX` or `kTouchMirrorY` in the
  board file.

## 6. Alarm loudness

Self-test step 8 plays each level. Measure with a phone sound meter at 2 m.

| Level | Lid open (dB) | Lid shut (dB) | Heard it? |
| --- | --- | --- | --- |
| High (3 + 2 fast beeps) | ______ | ______ | ______ |
| Medium (3 beeps) | ______ | ______ | ______ |
| Low (1 long beep) | ______ | ______ | ______ |

The buzzer runs from 3.3 V (no 5 V in the lid) and makes its own tone, so the
firmware cannot make it louder. If it is too quiet, check that the case has a
hole over the buzzer. If beeps run together, make the gaps longer in
`firmware/app/sound_patterns.h`.

Measure the current of a steady beep with a multimeter in the red wire:
______ mA [est 30]. Put it in `on_ma` in `hardware/design.toml`.

## 7. I2C pull-ups and bus speed

Power off. Measure resistance from SDA to 3V3, then SCL to 3V3, at the hub end
with the hinge cable and all modules plugged in.

The pull-ups of the board and of the three modules all add up in parallel.

- SDA to 3V3: ______ ohm. SCL to 3V3: ______ ohm. Expect about 1.1k if the
  board has 2.2k, or 1.6k if it has 4.7k. Below 1.1k is too strong: remove
  the pull-ups on the DS3231 module.
- In the hinge cable, is GND (pin 4) between SDA (pin 3) and SCL (pin 5)? ______
- `i2cscan` 20 times in a row, all parts found each time? ______

## 8. Charger plug and unplug

Normal use is hub off, then charge through the blue board's Micro-USB port.
This test checks that a mistake does no harm: with the hub running from the
cell, plug the charger into the Micro-USB port, wait 10 s, unplug it. Do this
5 times.

- Did the hub restart? ______ (A restart is acceptable; check that it comes
  back on its own with the right time and no lost records.)
- The hub does not show a charging mark. The INA219 sits after the charger and
  sees only what the hub uses. A charging mark means the charger is in the
  black board's USB-C port: unplug it and cover that port.
- Switch the kit off, wait 2 minutes, switch it on again. Does it start by
  itself? ______ With no load the black board turns its 5 V off after about
  32 s. Some need a press on a button (pad K) to start again. If yours does,
  write it down: the button must then stay reachable.

## 9. 24 hour run

One cell lasts about 9 hours with the screen off (est), so run this test with
the hub's USB port on a phone charger and the kit's own lead unplugged.

Set a real schedule, leave the kit running for 24 h with the SD card in. Do
some taps, readings and an alarm.

- Copy `events.csv` from the card and run
  `python3 tools/nexus_log.py events.csv --out results/`.
- Any missing record numbers? ______
- Anything odd in `summary.txt`: ______

## After bench day

- Mark pins and values "confirmed on board" in `firmware/hal/board_waveshare_lcd7.h`
  and `hardware/design.toml`, then `python3 hardware/check_design.py --docs docs`.
- Run `scripts/check.sh` and flash the final build.
