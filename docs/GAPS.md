# Gaps and how the firmware fills them

The handoff review (15 Dec 2026) found six places where the requirements and
the old simulator did not say what the hub should do. This page lists each
gap, what the firmware now does, why, and where it is tested.

It also lists the decisions Apa made on 15 Dec 2026, the extra choices made
while building, and the wiring changes that came out of the circuit
simulations.

Tags used in `firmware/app/config_defaults.h`:
`[req]` from the requirements, `[decision N]` decided by Apa, `[gap N]` or
`[gap]` chosen while building. Every one of these values can be changed in
that one file.

## The six gaps

### Gap 1. When does a missed dose alarm end?

- **Problem.** The requirements say when the alarm starts (30 min after the
  dose time) but not when it stops if no injection is recorded.
- **What the hub does.** The alarm (banner and missed mark) stays until the
  injection is recorded or the next dose window opens (60 min before the next
  dose). For the last dose of the day, the next window is the first dose of the
  next day.
- **Sound (Apa, 20 Dec 2026, decision 10).** For the first 5 min the hub beeps
  every 10 s. After that it is quiet, except for a 15 s alarm every 30 min,
  counted from when the alarm started (so at dose time + 60 min, + 90 min, and
  so on). A counted tap clears it at any time. Silence still pauses it for
  30 min.
- **Why.** Once the next window opens, an injection counts for the next dose,
  so the old alarm could no longer be cleared by a tap. Sounding the whole
  time until then would be hours of beeping.
- **Tests.** Unit tests "Gap 1" and "Gap 1 sound" in
  `firmware/test/test_schedule.cpp`. Scenario `gaps.txt`, parts 1 and 2.
  Every value is in `config_defaults.h` (`kMissedLoudMin`,
  `kMissedBurstEveryMin`, `kMissedBurstSec`).

### Gap 2. Midnight

- **Problem.** The old logic worked inside one calendar day. A tap between
  midnight and the first window counted for no dose, and a late last dose
  (for example 11:45 PM) got only 15 minutes of window.
- **What the hub does.** The schedule is a circle of 24 hours. Each dose
  window runs from 60 min before its dose to 60 min before the next dose,
  across midnight if needed. The 2 h minimum gap between doses is also
  checked across midnight (last dose to first dose).
- **Sound at night (Apa, 20 Dec 2026, decision 11).** The window stays
  circular, but the last dose's 30 min reminders stop at midnight. Its banner
  and missed mark stay until the window closes or a counted tap clears them.
- **Why.** People inject late. A 10 PM dose taken at 12:20 AM must still
  count, and its missed alarm must not vanish at midnight. But the kit should
  not beep through the night.
- **Tests.** Unit tests U3, "Gap 2" and "Gap 2 (decision 11)" in
  `test_schedule.cpp`; scenario `gaps.txt`, part 3.

### Gap 3. What Silence does

- **Problem.** Not said whether Silence stops only the top alarm or all of
  them.
- **What the hub does.** Silence pauses every alarm that is sounding at that
  moment (15 min for high alarms, 30 min for the others, R4.6.4). An alarm
  that starts during the pause still sounds at once. A paused alarm that is
  still true when the pause ends sounds again.
- **Why.** One press should bring quiet. But a new problem, such as low
  glucose arriving while a dose alarm is paused, must never be hidden by an
  older press.
- **Tests.** U10 and U10b in `test_alarms.cpp`; scenario `gaps.txt`, part 3.

### Gap 4. Limits on the glucose alarm settings

- **Problem.** No range for the low and high settings (the old simulator
  allowed low from 50 to 100).
- **What the hub does.** Low limit 55 to 100 mg/dL in steps of 5 (default
  70). High limit 180 to 400 mg/dL in steps of 10 (default 250).
- **Why.** 54 mg/dL is the level 2 (serious) low line used by the American
  Diabetes Association, so the lowest setting of 55 still alarms at 54. 180
  is the usual "above target" line, so the high alarm cannot be set inside
  the normal range.
- **Tests.** "Glucose status labels and limits (gap 4)" in
  `test_glucose.cpp`; scenario `gaps.txt`, part 4.

### Gap 5. Storage when there is no SD card

- **Problem.** The old simulator kept records in memory, so a power cut lost
  them. R5.3 asks for internal flash.
- **What the hub does.** Every record is written to internal flash first
  (LittleFS on the 16 MB chip, 8 MB partition), then copied to the SD card.
  A small pointer remembers how much has been copied. When a card is put in,
  or a different card, it gets everything it is missing. The flash log
  rotates at a size limit without breaking the card copy.
- **Why.** LittleFS survives a power cut at any moment. The circuit
  simulation shows the ESP32 has only about 0.2 ms between losing 5 V and
  shutting down, which is far too short to finish an SD card write. So the
  card can never be the only copy.
- **Tests.** U15, U16, U16b, U16c and "Export log" in `test_storage.cpp`;
  scenario `gaps.txt`, part 5.

### Gap 6. Clock changes

- **Problem.** The old simulator capped silences to 30 min after a clock
  change. R4.6.7 asks for a monotonic timer.
- **What the hub does.** Every duration (silence, undo window, repeat beeps,
  reading age, test mode timeout, temperature confirm) uses a clock that only
  counts up from boot and does not move when the time is set. Wall time is
  used only for dose times and log lines.
- **Why.** Setting the clock forward or back can then never end a silence
  early, stretch the 10 s undo, or make an old reading look new.
- **Tests.** U5b, U11 and U11b; scenario `gaps.txt`, part 6.

## Decisions Apa made (15, 20 and 24 Dec 2026)

| # | Item | What the firmware does |
| --- | --- | --- |
| 1 | Low glucose test with control solution | Settings has a Test mode switch. In test mode, control readings can raise glucose alarms, and those are marked test mode in the log. Test mode turns itself off after 60 min. |
| 2 | Which clock sets a reading's age | The 2 h age is counted from when the hub received the reading. The meter's own time is still saved. |
| 3, 4 | 5 V to the hub, and flashing | 5 V comes through a separate USB-C lead into the hub's USB-C port. The 6-pin hinge cable is 3V3, GND, SDA, GND, SCL, spare. To flash, unplug the lead and plug in the PC. |
| 5 | Low battery level | 20% (clears at 23% so it does not flicker). |
| 6 | Log names | R5.2 names. The raw glucose number is always logged; LO and HI appear on screen only. |
| 7 | SMS | None in the firmware. |
| 8 | 4 C caution | Low level, one beep, below Dose due and above Battery low. On below 4 C, clears above 4.5 C. Can be turned off in Settings. |
| 9 | Alarm buzzer | Active buzzer on GPIO6 (Sensor AD plug) through a 2N5551, switched on and off (Apa, 1 Jan 2027: the bought buzzer makes its own tone, so the firmware fits the buzzer). High: 3 + 2 fast beeps. Medium: 3 beeps. Low: 1 long beep. How often each level sounds did not change. Until v0.2.10 it was a passive piezo with three pitches. |
| 10 | Missed dose sound (gap 1, 20 Dec) | Beep every 10 s for the first 5 min, then a 15 s alarm every 30 min until the next dose window opens. |
| 11 | Midnight (gap 2, 20 Dec) | Circular windows kept. The last dose's 30 min reminders stop at midnight; banner and missed mark stay. |
| 12 | Low reading with an old time on it (24 Dec) | If the newest reading is low, it alarms even when the meter dates it more than 2 hours ago, because the meter's clock may be wrong. A high reading with an old time only gives a notice. |

The testing plan text (section 2.3 and AS1) still needs rewriting by the
group. That is paper work, not firmware.

## Extra choices made while building

These were not asked for. Each one closes a hole found while writing tests.

1. **A high reading that is already old when it arrives gives no alarm**,
   only a notice. Lows do alarm since v0.2.9 (decision 12). While the meter
   is still sending its history the hub waits for the last record, so old
   lows further back in the list stay quiet.
2. **Control readings taken before test mode was switched on never alarm**,
   even if they arrive after.
3. **Test mode turns itself off after 60 min**, so it cannot be left on by
   mistake.
4. **Temperature alarms need 3 reads in a row (30 s)** before they sound, and
   3 failed reads in a row show "Sensor error". One bad read cannot start an
   alarm.
5. **The sensors share the board's I2C bus** (GPIO8 and 9, the "I2C" plug)
   with the touch chip and the CH422G expander, at 100 kHz. Apa chose this
   on 21 Dec 2026 when the Waveshare board turned out to have no free GPIO
   header. A shorted hinge cable can freeze touch until the bus is reset.
6. **Dialog buttons ignore taps for 0.4 s after the dialog opens**, so the
   tap that opened it cannot also confirm it.
7. **Battery percent is smoothed** (60 s) and corrected for the voltage lost
   in the wires and shunt under load, so it does not jump when the screen
   turns on.
8. **"Clock not set" is its own low alarm.** Dose reminders cannot work
   without the time, so the hub says so instead of staying quiet.
9. **The last time is filled in, but not used** (Apa, 27 Dec 2026). Without the
   DS3231 the hub cannot know how long it was off. It saves the time every 10
   minutes and shows it on the Set time page after a power cut. The clock stays
   "not set", with no dose reminders, until someone presses Set clock.

10. **The temperature sensor is an SHT4x** (1 Jan 2027), because the group has
   one. The plan had an SHT31. Same four wires (3V3 goes to VIN, 3Vo stays
   free), same alarm limits. The hub asks
   the chip what it is before it measures: the SHT31's measure command turns on
   the SHT4x's heater, so v0.2.11 and older must not be used with it. The
   bought DS18B20 probe is not used.
11. **One cell instead of three** (Apa, 1 Jan 2027). The bought 3-slot holder is
   almost surely wired in series (up to 12.6 V), so it is not used. One genuine
   cell goes through a fuse and the bought blue Micro-USB board, which charges
   it at 1 A and protects it. The black 5V 2A board only makes the 5 V, with its
   USB-C port covered. The low battery alarm stays at 20%. Battery % needed a
   new resistance value: with the old one it would read about 15 to 20 points
   too low with the screen on. The hub has no charging mark with this wiring.

## Screen design (27 Dec 2026)

Apa picked the "tonal tiles" design out of several mockups and approved all
43 views before it was built. It follows a wall tablet: a menu on the left,
flat coloured tiles, big numbers. The alarm rules did not change. These
choices came with it:

| Choice | Why |
| --- | --- |
| On Home, "dose due" shows only in the dose tile, not also in an alarm bar. Other pages show the bar. "Set the time" works the same way. | The bar would say the same thing twice (Apa). |
| The dose tile has no Silence button when a dose is due. The mockup had one. | A dose due alarm beeps once, so there is nothing to silence. A missed dose does repeat, and its bar has Silence while it sounds. |
| The alarm bar sits at the top, under the time. The page below gets shorter. | The advice stays next to the numbers it is about. |
| The bar shows the most urgent alarm. "2 more" opens the list of all of them. | "+2" was not clear (Apa). |
| Next to "2 more" on Home, the bar has no Record button. | Home has Record injection in the dose tile, and the advice text needs the room. |
| The self-test page hides notices (missing sensor, no SD card), but no alarms. | It lists missing parts itself and needs the whole page. |
| "Last injection" and the "Option C" label are not on Home. | They are on Insulin and Schedule (Apa). |
| Settings is a menu with seven pages. | No long page to scroll. Scrolling is the slowest thing on this board. |
| Nothing moves: pages switch at once. | A motion test on the board comes first (`docs/HISTORY.md` has the flicker story). |

Every view is in `firmware/sim/scenarios/views.txt`.

## Wiring changes from the electrical checks

The wiring checks (`hardware/check_design.py`) and circuit simulations
(`hardware/spice/sim.py`) found three things to change. All are already in
`docs/WIRING.md`.

| Change | Why | Extra cost [estimate] |
| --- | --- | --- |
| Buzzer base pull-down is 10k, not 100k | If the buzzer GPIO's weak pull-up is on while the ESP32 starts, 100k lets the transistor turn on and the buzzer clicks. 10k keeps it off. | none |
| Remove the 200 ohm resistor next to the diode on the DS3231 module | That resistor and diode charge the coin cell. At 5 V it pushes 6 mA into the CR2032. Even at 3.3 V it charges a cell that has dropped below 3 V. CR2032 cells must not be charged. | none |
| Add 10 uF and 100 nF from 3V3 to GND next to the buzzer transistor | Each time the buzzer starts, the 3V3 rail would dip to 3.08 V. With the capacitors it stays at 3.3 V. | about P10 |

The Waveshare board has its own microSD (TF) slot, so no SD breakout or
pull-up resistors are needed.
