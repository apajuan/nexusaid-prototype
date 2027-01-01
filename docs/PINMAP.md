# Pin map, hub board

Written by `hardware/check_design.py` from `hardware/design.toml` and
`firmware/hal/board_waveshare_lcd7.h`. Do not edit by hand; change those two files and run
`python3 hardware/check_design.py --docs docs`.

Source: **ws** = Waveshare's own board support files and the labels on the board. **ours** = our choice. Nothing is confirmed on the real board yet (bench day).

The board has no bare GPIO header. Everything we add goes through its plugs.

## Pins we wire

| GPIO | Plug | Goes to | Firmware name | Source |
| --- | --- | --- | --- | --- |
| 6 | Sensor AD plug, AD pin | 1k resistor to 2N5551 base (active buzzer) | `kBuzzerGpio` | ws + ours |
| 8 | I2C plug, SDA | SDA: DS3231, and through the hinge SHT4x + INA219 (shared with touch) | `kSensorSda` | ws + ours |
| 9 | I2C plug, SCL | SCL (shared with touch) | `kSensorScl` | ws + ours |

## Pins the board uses itself

| GPIO | Use | Source |
| --- | --- | --- |
| 14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40 | RGB data D0 to D15 | ds |
| 46 | RGB HSYNC | ws |
| 3 | RGB VSYNC | ws |
| 5 | RGB DE | ws |
| 7 | RGB pixel clock | ws |
| 4 | GT911 touch INT (sets its address at reset) | ws |
| 8 | I2C SDA: GT911, CH422G, and the I2C plug | ws |
| 9 | I2C SCL | ws |
| 11 | TF slot MOSI | ws |
| 12 | TF slot SCK | ws |
| 13 | TF slot MISO | ws |
| 15, 16 | RS-485 transceiver | ws |
| 19, 20 | Native USB port, or CAN (switched by CH422G EXIO5) | ws |
| 43, 44 | UART1 USB-serial chip, or the UART2 plug (slide switch) | ws |
| (CH422G) | EXIO1 touch reset, EXIO2 backlight on/off, EXIO3 LCD reset, EXIO4 TF chip select, EXIO5 USB/CAN | ws |

## Pins left free

GPIO43, GPIO44 (GPIO43/44 only with the UART switch on UART2.)

## I2C addresses (one bus, GPIO8/9)

| Address | Part |
| --- | --- |
| 0x68 | DS3231 clock module (ZS-042) with AT24C32 EEPROM and CR2032 holder |
| 0x57 | DS3231 clock module (ZS-042) with AT24C32 EEPROM and CR2032 holder |
| 0x44 | SHT4x temperature and humidity module (the one already bought; maker and exact type still to check) |
| 0x40 | INA219 current and voltage module (GY-INA219), 0.1 ohm shunt |
| 0x5D (or 0x14) | GT911 touch, on the board |
| 0x23, 0x24, 0x26, 0x38 | CH422G expander, on the board (one address per command) |
