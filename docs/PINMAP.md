# Pin map, ZX7D00CE01 7 inch board

Written by `hardware/check_design.py` from `hardware/design.toml` and
`firmware/hal/board_zx7d00ce01.h`. Do not edit by hand; change those two files and run
`python3 hardware/check_design.py --docs docs`.

Source: **ds** = ZX7D00CE01S / WT32S3-07S datasheet, not yet confirmed on the board (the listing says ZX7D00CE01, no S). **ours** = our choice. Nothing is confirmed on the real board yet.

## Pins we wire

| GPIO | Goes to | Firmware name | Source |
| --- | --- | --- | --- |
| 1 | microSD CLK | `kSdClk` | ours |
| 2 | microSD CMD (10k pull-up) | `kSdCmd` | ours |
| 4 | 1k resistor to 2N5551 base (piezo buzzer) | `kPiezoGpio` | ours |
| 40 | Sensor bus SDA: DS3231, and through the hinge SHT31 + INA219 | `kSensorSda` | ours |
| 41 | Sensor bus SCL | `kSensorScl` | ours |
| 42 | microSD D0 (10k pull-up) | `kSdD0` | ours |

## Pins the board uses itself

| GPIO | Use | Source |
| --- | --- | --- |
| 17, 16, 15, 7, 6, 21, 0, 46, 3, 8, 18, 10, 11, 12, 13, 14 | RGB data D0 to D15 | ds |
| 5 | RGB HSYNC | ds |
| 38 | RGB VSYNC | ds |
| 39 | RGB DE | ds |
| 9 | RGB pixel clock | ds |
| 45 | Backlight PWM | ds |
| 48 | Touch I2C SDA (GT911, AW9523) | ds |
| 47 | Touch I2C SCL | ds |
| 19, 20 | Native USB, if the USB-C port is native (check on bench day) | ds |

## Pins left free

None. GPIO19 and 20 only if the USB port turns out not to be native USB.

## I2C addresses

| Bus | Address | Part |
| --- | --- | --- |
| Sensor bus (GPIO40/41) | 0x68 | DS3231 clock module (ZS-042) with AT24C32 EEPROM and CR2032 holder |
| Sensor bus (GPIO40/41) | 0x57 | DS3231 clock module (ZS-042) with AT24C32 EEPROM and CR2032 holder |
| Sensor bus (GPIO40/41) | 0x44 | SHT31-D temperature and humidity module (GY-SHT31-D) |
| Sensor bus (GPIO40/41) | 0x40 | INA219 current and voltage module (GY-INA219), 0.1 ohm shunt |
| Touch bus (GPIO48/47) | 0x5D or 0x14 | GT911 touch |
| Touch bus | 0x58 to 0x5B | AW9523 expander (LCD reset P1_0, touch reset P1_1) |
