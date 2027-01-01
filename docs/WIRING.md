# Wiring

Written by `hardware/check_design.py` from `hardware/design.toml`. Do not edit by hand.

Every sensor module runs from **3.3 V only**. Their pull-ups go to their own supply, so 5 V would put 5 V on the ESP32 pins (limit 3.6 V).

## Parts and where they go

| Part | What | Where |
| --- | --- | --- |
| HUB | Waveshare ESP32-S3-Touch-LCD-7 Rev1.2 (ESP32-S3, 7 inch 800x480, GT911 touch, CH422G expander, TF slot) | lid |
| RTC | DS3231 clock module (ZS-042) with AT24C32 EEPROM and CR2032 holder | lid |
| SHT4X | SHT4x temperature and humidity module (the one already bought; maker and exact type still to check) | base, on the pen holder |
| INA219 | INA219 current and voltage module (GY-INA219), 0.1 ohm shunt | base, in the power path |
| R_BASE | 1k base resistor, buzzer driver | lid protoboard |
| R_BPD | 10k base pull-down: keeps the buzzer silent while the ESP32 boots (spice: 100k is not enough if the pin's weak pull-up is on) | lid protoboard |
| Q1 | 2N5551 NPN transistor | lid protoboard |
| BZ1 | Active buzzer, round with two screw ears (the bought one): makes its own tone, red wire is + | lid protoboard |
| R_BZ | 1k across the buzzer: takes the transistor's small leak at power-up, so the buzzer stays silent | lid protoboard |
| C_BZ1 | 10 uF ceramic or electrolytic, 3V3 to GND at the buzzer driver: steadies the supply when the buzzer switches | lid protoboard |
| C_BZ2 | 100 nF ceramic, 3V3 to GND at the buzzer driver | lid protoboard |
| BAT | One genuine 18650 cell with spot-welded tabs (Samsung INR18650-25R or similar) | base floor |
| F1 | T3A slow-blow fuse in an inline holder (2 A to 4 A slow-blow also works) | base, on the cell's + tab, as close as possible |
| PROT | Blue Micro-USB charger board with protection (03962A, TP4056 type) | base floor, Micro-USB port reachable from outside |
| SHUNT | INA219 module shunt (0.1 ohm, on the INA219 board) | base, on the INA219 board |
| PWR | Black 5V 2A board (IP5306 type), used only to make 5 V; its USB-C port is covered | base floor |
| SW1 | KCD11 rocker switch on the 5 V line (turn it off before charging) | base, side wall |

## Every connection

| Net | Pins on it |
| --- | --- |
| +3V3 | HUB.I2C_VCC, HUB.AD_3V3, RTC.VCC, BZ1.+, R_BZ.1, C_BZ1.1, C_BZ2.1 |
| +3V3_BASE | SHT4X.VCC, INA219.VCC |
| +5V_BASE | SW1.2 |
| +5V_HUB | HUB.VBUS |
| +5V_SW_IN | PWR.VOUT, SW1.1 |
| BUZ_B | R_BASE.2, R_BPD.1, Q1.B |
| BUZ_C | Q1.C, BZ1.-, R_BZ.2 |
| BUZ_DRV | HUB.GPIO6, R_BASE.1 |
| CELL_NEG | BAT.-, PROT.B- |
| GND | HUB.I2C_GND, HUB.AD_GND, RTC.GND, SHT4X.GND, INA219.GND, R_BPD.2, Q1.E, C_BZ1.2, C_BZ2.2, PROT.OUT-, PWR.BAT-, PWR.GND |
| SCL_B | SHT4X.SCL, INA219.SCL |
| SCL_S | HUB.GPIO9, RTC.SCL |
| SDA_B | SHT4X.SDA, INA219.SDA |
| SDA_S | HUB.GPIO8, RTC.SDA |
| VBAT | BAT.+, F1.1 |
| VBAT_FUSED | F1.2, PROT.B+ |
| VBAT_PROT | INA219.VIN+, PROT.OUT+, SHUNT.1 |
| VBAT_SENSED | INA219.VIN-, SHUNT.2, PWR.BAT+ |

## USB-C to USB-C power lead through the hinge, 60 cm to 1 m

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

- Buzzer driver: GPIO6 (Sensor AD plug) -> 1k -> 2N5551 base, 10k base to ground, emitter to ground. Buzzer red wire to 3V3, black wire to the collector, 1k across the buzzer. The buzzer makes its own tone, so swapping red and black keeps it silent.
- The DS3231 module (ZS-042) has a 200 ohm resistor and diode that try to charge the coin cell. At 3.3 V no current flows into the cell (see hardware/spice/RESULTS.md), but removing that resistor is still the safe choice with a non-rechargeable CR2032.
- microSD: use the board's own TF slot. No SD breakout.
- The I2C plug's VCC is chosen by the "I2C 3V3 5V" pads on the board. It must be on 3V3.
- One cell only. Its minus tab goes only to B- on the blue board. The kit's ground starts at OUT-. Joining the two bypasses the protection.
- Charge only through the Micro-USB port of the blue board, with the switch off. With the hub on, the cell barely charges and the charger never finishes.
- The black board's USB-C port stays covered. It would charge at up to 2.1 A.
- The steps for the technician are in docs/BATTERY_CHECKLIST.md.
- USB-C lead: the lid end plugs into the port marked USB. The base end is cut, and only its 5 V and GND wires are used. It never goes into the black board's own USB-C port.
- The switch is on the 5 V side, so the cell can charge while the kit is off.
