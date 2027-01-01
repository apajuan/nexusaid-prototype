# Virtual bench results

Written by `hardware/bench/run_bench.py`. Do not edit by hand.

The real hub drivers (`firmware/hal/esp/esp_i2c.cpp`, `esp_sensors.cpp`, `esp_outputs.cpp`, `esp_storage.cpp`) run against a model of every part, wired exactly as `hardware/design.toml` says. See `hardware/bench/README.md` for what is modelled and what is not.

## The real wiring

## Power-up

- PASS: switch on: the hub gets 5 V through the USB-C lead and starts
- PASS: RTC has power and ground in the lid
- PASS: SHT4X has power and ground through the hinge cable
- PASS: INA219 has power and ground through the hinge cable
- PASS: switch off: the hub goes dark

## Buzzer at power-up (before the firmware drives the buzzer pin)

- PASS: GPIO6 reaches a transistor stage
- PASS: with GPIO6's weak pull-up on, the base sits at 0.59 V (transistor stays off below 0.6 V)

## Firmware bring-up (same calls and pins as main/main.cpp)

- PASS: sensor I2C bus on GPIO8 (SDA) and GPIO9 (SCL), 100 kHz
- PASS: bus idles at 3.30 V with 1153 ohm of pull-up in total
- PASS: rise time 103 ns with 105 pF on the line (100 kHz limit 1000 ns)
- PASS: the ESP32 sinks 2.81 mA to pull a line low (I2C limit 3 mA)
- PASS: I2C scan finds 0x23 0x24 0x26 0x38 0x40 0x44 0x57 0x5D 0x68 (expected 0x23 0x24 0x26 0x38 0x40 0x44 0x57 0x5D 0x68)
- PASS: buzzer output set up on GPIO6

## DS3231 clock (driver: Ds3231)

- PASS: a new module answers a time read
- PASS: a new module reports 'lost power' (OSF), so the hub asks for the time
- PASS: setting 2026-12-20 21:30:00 is acknowledged
- PASS: 61 s later it reads 21:31:01 and the lost-power flag is clear
- PASS: after an hour unplugged (coin cell) it reads 22:31

## Temperature sensor through the hinge cable (driver: ShtSensor)

- PASS: pen holder at 5.0 C: firmware reads 5.00 C
- PASS: humidity 50 %: firmware reads 50.0 %
- PASS: pen holder at 2.0 C: firmware reads 2.00 C
- PASS: humidity 50 %: firmware reads 50.0 %
- PASS: pen holder at 8.0 C: firmware reads 8.00 C
- PASS: humidity 50 %: firmware reads 50.0 %
- PASS: pen holder at 30.0 C: firmware reads 30.00 C
- PASS: humidity 50 %: firmware reads 50.0 %
- PASS: pen holder at -2.0 C: firmware reads -2.00 C
- PASS: humidity 50 %: firmware reads 50.0 %
- PASS: the firmware found out by itself: SHT4x at 0x44

## INA219 battery current and voltage (driver: Ina219)

- PASS: screen_on, pack at 3.7 V: cell current 814 mA, firmware reads 814 mA (+ means discharging)
- PASS: screen_on, pack at 3.7 V: firmware reads the pack at 3.504 V
- PASS: screen_dim, pack at 3.7 V: cell current 814 mA, firmware reads 814 mA (+ means discharging)
- PASS: screen_dim, pack at 3.7 V: firmware reads the pack at 3.504 V
- PASS: screen_off, pack at 3.3 V: cell current 299 mA, firmware reads 299 mA (+ means discharging)
- PASS: screen_off, pack at 3.3 V: firmware reads the pack at 3.228 V
- PASS: charger plugged into the blue board, hub left on: cell current 773 mA, firmware reads 773 mA (+ means discharging)
- PASS: charger plugged into the blue board, hub left on: firmware reads the pack at 3.716 V

## Hinge cable unplugged and plugged back

- PASS: with the 6-pin cable out, temperature and INA219 reads fail (no crash, no stale value)
- PASS: the clock in the lid still answers
- PASS: plugged back: reads resume (4.00 C, 814 mA)

## Active buzzer (driver: BuzzerSound on the Sensor AD plug)

- PASS: driver stage complete: the GPIO gives 2.6 mA, the transistor switches 33 mA [est], the buzzer gets 3.1 V
- PASS: high alarm: 5 beep(s) with the right timing, then silence
- PASS: medium alarm: 3 beep(s) with the right timing, then silence
- PASS: low alarm: 1 beep(s) with the right timing, then silence
- PASS: a high alarm cuts into a low beep and plays in full
- PASS: stop ends a beep at once, and it stays off

## microSD card (driver: SdCard, the board's own TF slot)

- PASS: card mounts over SPI on MOSI GPIO11, SCK GPIO12, MISO GPIO13, nothing of ours on those pins

## Pins: firmware and wiring agree

- PASS: every pin the firmware drives (other than the TF slot) is wired
- PASS: every wired pin is used by the firmware

49 of 49 bench checks pass

## Other sensors that also work

The same firmware, with another sensor in the same place. Each one goes through every check above.

| Sensor | Bench |
| --- | --- |
| SHT4x with address 0x45 | all checks pass |
| SHT4x with address 0x46 | all checks pass |
| SHT31 instead of the SHT4x | all checks pass |

## Planted wiring mistakes

**26 of 26 caught.** Each row is the real design with one mistake put in on purpose. The bench must fail on every one; the last column says whether the older rule check (`check_design.py`) also catches it.

| Mistake | Bench | First thing the bench reports | Rule check |
| --- | --- | --- | --- |
| SDA and SCL swapped in the 6-pin hinge plug | caught | SHT4X: SDA and SCL are crossed | caught |
| 3V3 wire left out of the hinge cable | caught | failed: SHT4X has power and ground through the hinge cable | caught |
| SHT4x GND not connected | caught | failed: SHT4X has power and ground through the hinge cable | caught |
| SHT4x and INA219 fed from 5 V instead of 3V3 | caught | GPIO8 is pulled up to 5.1 V by SHT4X's own pull-up (ESP32-S3 limit 3.6 V) | caught |
| DS3231 fed from the hub's 5 V | caught | GPIO8 is pulled up to 5.1 V by RTC's own pull-up (ESP32-S3 limit 3.6 V) | caught |
| SHT4x VIN and GND swapped | caught | failed: SHT4X has power and ground through the hinge cable | caught |
| 3V3 on the SHT4x board's 3Vo pin instead of VIN | caught | failed: SHT4X has power and ground through the hinge cable | caught |
| INA219 VIN+ and VIN- swapped | caught | failed: screen_on, pack at 3.7 V: cell current 814 mA, firmware reads -814 mA (+ means discharging) | caught |
| INA219 VIN- on the same side of the shunt as VIN+ | caught | failed: screen_on, pack at 3.7 V: cell current 814 mA, firmware reads 0 mA (+ means discharging) | missed |
| Buzzer transistor base pull-down left out | caught | Buzzer sounds at power-up: base sits at 3.30 V while GPIO6 is not driven (needs a stronger pull-down) | caught |
| Buzzer pull-down 100k instead of 10k | caught | Buzzer sounds at power-up: base sits at 2.26 V while GPIO6 is not driven (needs a stronger pull-down) | missed |
| Buzzer red and black wires swapped | caught | GPIO6 is on but nothing sounds: BZ1 is in backwards: its red wire must go to the supply, its black wire to the transistor | caught |
| A passive piezo fitted instead of the active buzzer | caught | GPIO6 is on but nothing sounds: BZ1 is a passive piezo: it only clicks when switched on and off | caught |
| 10 uF capacitor at the buzzer left out | caught | GPIO6 is on but nothing sounds: only 0.1 uF from the buzzer supply to ground (the design has 10 uF) | caught |
| 2N5551 put in backwards (collector and emitter swapped) | caught | GPIO6 is on but nothing sounds: Q1 emitter is not on ground | caught |
| Buzzer on the UART2 plug (GPIO43) instead of Sensor AD (GPIO6) | caught | failed: GPIO6 reaches a transistor stage | caught |
| I2C plug VCC pads left on 5V | caught | Short circuit: HUB I2C_VCC pin (5.0 V) meets another supply (3.3 V) | caught |
| Sensor wires on the UART2 plug instead of the I2C plug | caught | failed: I2C scan finds 0x23 0x24 0x26 0x38 0x5D (expected 0x23 0x24 0x26 0x38 0x40 0x44 0x57 0x5D 0x68) | caught |
| Buzzer wire on a TF slot pin (GPIO12) | caught | GPIO12 belongs to the TF slot but something is wired to it | caught |
| Rocker switch wired from 5 V to ground | caught | Short circuit: PWR 5 V output is wired straight to ground | caught |
| IP5306 BAT+ wired before the shunt (INA219 bypassed) | caught | failed: screen_on, pack at 3.7 V: cell current 814 mA, firmware reads 0 mA (+ means discharging) | caught |
| Cell minus wired to GND instead of B- on the blue board | caught | Protection bypassed: cell minus is not on PROT B- | caught |
| Cell minus, B- and GND all joined (protection bypassed) | caught | Protection bypassed: PROT B- and OUT- are joined by a wire | caught |
| B- and OUT- swapped on the blue board | caught | Protection bypassed: cell minus is not on PROT B- | caught |
| USB-C power lead to the hub missing | caught | failed: switch on: the hub gets 5 V through the USB-C lead and starts | caught |
| Extra 1k pull-ups added on SDA and SCL | caught | I2C bus on GPIO8/9: SDA pull-ups too strong: 5.1 mA to pull low (I2C limit 3 mA) | caught |
