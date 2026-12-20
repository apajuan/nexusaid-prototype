# Wiring

Written by `hardware/check_design.py` from `hardware/design.toml`. Do not edit by hand.

Every sensor module runs from **3.3 V only**. Their pull-ups go to their own supply, so 5 V would put 5 V on the ESP32 pins (limit 3.6 V).

## Parts and where they go

| Part | What | Where |
| --- | --- | --- |
| HUB | ZX7D00CE01 7 inch ESP32-S3 display board (WT32-S3-WROVER-N16R8) | lid |
| RTC | DS3231 clock module (ZS-042) with AT24C32 EEPROM and CR2032 holder | lid |
| SHT31 | SHT31-D temperature and humidity module (GY-SHT31-D) | base, on the pen holder |
| INA219 | INA219 current and voltage module (GY-INA219), 0.1 ohm shunt | base, in the power path |
| SD | microSD breakout, 3.3 V, no level shifter, all lines brought out | lid |
| R_SDCMD | 10k pull-up, SD CMD | lid protoboard |
| R_SDD0 | 10k pull-up, SD D0 | lid protoboard |
| R_SDD1 | 10k pull-up, SD D1 (unused in 1-bit mode, must not float) | lid protoboard |
| R_SDD2 | 10k pull-up, SD D2 (unused in 1-bit mode, must not float) | lid protoboard |
| R_SDD3 | 10k pull-up, SD D3 (high at power-up selects SD mode, not SPI) | lid protoboard |
| R_BASE | 1k base resistor, piezo driver | lid protoboard |
| R_BPD | 10k base pull-down: keeps the buzzer silent while the ESP32 boots (spice: 100k is not enough if the pin's weak pull-up is on) | lid protoboard |
| Q1 | 2N5551 NPN transistor | lid protoboard |
| BZ1 | Passive piezo buzzer, 12 mm, 3-24 V, about 2.7-4 kHz resonance | lid protoboard |
| R_BZ | 1k across the piezo: empties its charge when the transistor turns off | lid protoboard |
| C_BZ1 | 10 uF ceramic or electrolytic, 3V3 to GND at the buzzer driver (spice: rail dips to 2.95 V without it) | lid protoboard |
| C_BZ2 | 100 nF ceramic, 3V3 to GND at the buzzer driver | lid protoboard |
| BAT | 3 x 18650 protected cells in parallel (holder) | base floor |
| F1 | T4A slow-blow fuse in an inline holder | base, on the battery lead |
| SHUNT | INA219 module shunt (0.1 ohm, on the INA219 board) | base, on the INA219 board |
| PWR | IP5306 charge and boost module (USB-C in, 5 V out) | base floor |
| SW1 | KCD11 rocker switch on the 5 V line (pack still charges when off) | base, side wall |

## Every connection

| Net | Pins on it |
| --- | --- |
| +3V3 | HUB.3V3, RTC.VCC, SD.VCC, R_SDCMD.1, R_SDD0.1, R_SDD1.1, R_SDD2.1, R_SDD3.1, BZ1.+, R_BZ.1, C_BZ1.1, C_BZ2.1 |
| +3V3_BASE | SHT31.VIN, INA219.VCC |
| +5V_BASE | SW1.2 |
| +5V_HUB | HUB.VBUS |
| +5V_SW_IN | PWR.VOUT, SW1.1 |
| BUZ_B | R_BASE.2, R_BPD.1, Q1.B |
| BUZ_C | Q1.C, BZ1.-, R_BZ.2 |
| BUZ_DRV | HUB.GPIO4, R_BASE.1 |
| GND | HUB.GND, RTC.GND, SHT31.GND, SHT31.ADR, INA219.GND, SD.GND, R_BPD.2, Q1.E, C_BZ1.2, C_BZ2.2, BAT.-, PWR.BAT-, PWR.GND |
| SCL_B | SHT31.SCL, INA219.SCL |
| SCL_S | HUB.GPIO41, RTC.SCL |
| SDA_B | SHT31.SDA, INA219.SDA |
| SDA_S | HUB.GPIO40, RTC.SDA |
| SD_CLK | HUB.GPIO1, SD.CLK |
| SD_CMD | HUB.GPIO2, SD.CMD, R_SDCMD.2 |
| SD_D0 | HUB.GPIO42, SD.D0, R_SDD0.2 |
| SD_D1 | SD.D1, R_SDD1.2 |
| SD_D2 | SD.D2, R_SDD2.2 |
| SD_D3 | SD.D3, R_SDD3.2 |
| VBAT | BAT.+, F1.1 |
| VBAT_FUSED | INA219.VIN+, F1.2, SHUNT.1 |
| VBAT_SENSED | INA219.VIN-, SHUNT.2, PWR.BAT+ |

## USB-C to USB-C power lead through the hinge, 30 cm

| Pin | Signal | Lid side | Base side |
| --- | --- | --- | --- |
| 1 | 5 V | +5V_HUB | +5V_BASE |
| 2 | ground | GND | GND |

## JST-XH 6-pin, 50 cm, 6-core cable, lid to base

| Pin | Signal | Lid side | Base side |
| --- | --- | --- | --- |
| 1 | 3V3 | +3V3 | +3V3_BASE |
| 2 | GND | GND | GND |
| 3 | SDA | SDA_S | SDA_B |
| 4 | GND | GND | GND |
| 5 | SCL | SCL_S | SCL_B |
| 6 | spare | NC | NC |

## Notes

- Piezo driver: GPIO4 -> 1k -> 2N5551 base, 10k base to ground, emitter to ground, piezo from 3V3 to the collector, 1k across the piezo. A magnetic buzzer would need a 1N4148 across it instead of the 1k.
- The DS3231 module (ZS-042) has a 200 ohm resistor and diode that try to charge the coin cell. At 3.3 V no current flows into the cell (see hardware/results), but removing that resistor is still the safe choice with a non-rechargeable CR2032.
- microSD: 1-bit SD mode. D3 must be pulled up at power-on or the card starts in SPI mode. D1 and D2 are pulled up so they do not float.
- The switch is on the 5 V side: the battery keeps charging while the kit is switched off.
