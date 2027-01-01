// Every board-specific value for the Waveshare ESP32-S3-Touch-LCD-7 (Rev1.2),
// 800x480, in one file (HANDOFF section 5: "swapping boards, or correcting a
// pin, is a one-file change").
//
// The handoff named a ZX7D00CE01; the board actually bought (photo, 21 Dec
// 2026) is this Waveshare one. It has no bare GPIO header, only connectors.
//
// Each value is tagged:
//   [ws]   Waveshare's own board support (Waveshare_ST7262_LVGL library,
//          ESP_Panel_Board_Custom.h and lcd_init(), PlatformIO registry) and
//          the connector labels on the board. Not yet checked on our board.
//   [est]  a sensible starting value, to confirm on the bench.
//   [ours] our own choice for parts we add (sensors, buzzer).
// docs/PINMAP.md lists the same values. Change both together.
#pragma once
#include <cstdint>

namespace board {

constexpr const char* kName = "Waveshare ESP32-S3-Touch-LCD-7 Rev1.2";

// ---------------------------------------------------------------- display
constexpr int kLcdWidth = 800;   // [ws]
constexpr int kLcdHeight = 480;  // [ws]
// RGB565 parallel bus, D0..D15 in esp_lcd order: D0-D4 blue, D5-D10 green,
// D11-D15 red. [ws]
constexpr int kLcdData[16] = {14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40};
constexpr int kLcdHsync = 46;  // [ws]
constexpr int kLcdVsync = 3;   // [ws]
constexpr int kLcdDe = 5;      // [ws]
constexpr int kLcdPclk = 7;    // [ws]
// ST7262 panel timing. Pulse and back porch are the values of Waveshare's RGB
// demo for this board. [ws]
// The panel finds the first pixel from DE, or by counting 8 clocks and 8 lines
// ("SYNC mode", ST7262 data sheet 7.3.4, note 3). It can start up counting. With
// the old 30 + 30 clocks the whole picture then sat 20 to 30 px to the right
// (seen on the board, 27 Dec 2026). With 8 both ways give the same place.
constexpr uint32_t kLcdPclkHz = 16 * 1000 * 1000;
constexpr int kLcdHsyncPulse = 4;
constexpr int kLcdHsyncBack = 8;
constexpr int kLcdVsyncPulse = 4;
constexpr int kLcdVsyncBack = 8;
static_assert(kLcdHsyncBack == 8 && kLcdVsyncBack == 8 && kLcdHsyncPulse <= 8 && kLcdVsyncPulse <= 8,
              "The panel needs these values, or the picture can shift sideways");
// Fills the line up to 1070 clocks (66.9 us). A shorter line gives the copies
// less time, and the flicker comes back. [ours]
constexpr int kLcdHsyncFront = 258;
static_assert(kLcdWidth + kLcdHsyncPulse + kLcdHsyncBack + kLcdHsyncFront >= 1070,
              "A shorter line brings the flicker back");
// Waveshare uses 4 here. 28 gives the last copy of a frame time to finish
// before the panel restarts. With 4, about 4 in 10 frames lost step while
// scrolling; with 28, none did (measured on the board, 27 Dec 2026). [ours]
constexpr int kLcdVsyncFront = 28;
constexpr bool kLcdPclkActiveNeg = true;
// Bounce buffer in internal RAM, so PSRAM traffic does not make the picture
// drift while the CPU draws (Espressif's advice for 800x480 RGB panels).
constexpr int kLcdBounceLines = 20;  // [est] was 10; flicker while scrolling with 2 draw threads (21 Dec)
constexpr int kLcdBounceLinesFallback = 10;  // used if internal RAM is too short for 20
static_assert(kLcdVsyncFront + kLcdVsyncPulse > kLcdBounceLines,
              "The pause between frames must be longer than one bounce buffer, or the screen flickers");

// ---------------------------------------------------------------- I2C bus
// One I2C bus on GPIO8/9. On the board it carries the GT911 touch chip and the
// CH422G expander; the same bus comes out on the 4-pin "I2C" plug
// (VCC GND SDA SCL). The plug's VCC is set by the "I2C 3V3 5V" pads: it MUST be
// on 3V3 for our sensors. [ws]
constexpr int kTouchI2cPort = 0;
constexpr int kTouchSda = 8;  // [ws]
constexpr int kTouchScl = 9;  // [ws]
// 100 kHz, not 400: the sensors share this bus through the 50 cm hinge cable.
constexpr uint32_t kTouchI2cHz = 100000;  // [ours]
constexpr uint8_t kGt911Addr = 0x5D;      // [ws] chosen by GPIO4 low during reset
constexpr uint8_t kGt911AltAddr = 0x14;
constexpr int kTouchIntGpio = 4;          // [ws] held low during the touch reset, then input
constexpr bool kTouchSwapXY = false;      // [est] flip if taps land mirrored
constexpr bool kTouchMirrorX = false;
constexpr bool kTouchMirrorY = false;

// CH422G I/O expander on the same bus. It answers at fixed addresses, one per
// command: 0x24 mode, 0x38 write outputs, 0x26 read inputs, 0x23 open-drain
// outputs. [ds CH422G]
constexpr uint8_t kCh422gModeAddr = 0x24;
constexpr uint8_t kCh422gOutAddr = 0x38;
constexpr uint8_t kCh422gInAddr = 0x26;
constexpr uint8_t kCh422gOcAddr = 0x23;
// Expander outputs (EXIO1..EXIO5 = bits 1..5). [ws]
constexpr int kExTouchResetBit = 1;
constexpr int kExBacklightBit = 2;  // on/off only: this board cannot dim the backlight
constexpr int kExLcdResetBit = 3;
constexpr int kExSdCsBit = 4;
constexpr int kExUsbSelBit = 5;     // native USB or CAN on GPIO19/20 (keep on USB)

// Backlight: on/off through CH422G EXIO2, so no PWM pin. [ws]
constexpr int kBacklightGpio = -1;
constexpr bool kBacklightDimmable = false;
constexpr uint32_t kBacklightPwmHz = 0;
constexpr bool kBacklightActiveHigh = true;

// ---------------------------------------------------------------- sensor bus
// The board has one I2C bus, so the sensors (SHT4x, DS3231, INA219) share it
// with touch, through the "I2C" plug and the hinge cable. [ours, 21 Dec 2026]
constexpr bool kSensorsOnTouchBus = true;  // [ours]
constexpr int kSensorI2cPort = kTouchI2cPort;
constexpr int kSensorSda = kTouchSda;
constexpr int kSensorScl = kTouchScl;
constexpr uint32_t kSensorI2cHz = kTouchI2cHz;
// SHT4x: 0x44, 0x45 or 0x46, fixed by the letter in the part number (AD1B,
// BD1B, CD1B). Most boards have 0x44. An SHT31 uses 0x44 or 0x45. The hub
// looks at all three; nothing else on the bus uses them.
constexpr uint8_t kTempSensorAddrs[3] = {0x44, 0x45, 0x46};
constexpr uint8_t kDs3231Addr = 0x68;
constexpr uint8_t kAt24c32Addr = 0x57;  // EEPROM on most DS3231 modules (unused)
constexpr uint8_t kIna219Addr = 0x40;
// INA219 shunt on the common module: 0.1 ohm. [ds of module, confirm]
constexpr float kIna219ShuntOhm = 0.1f;

// ---------------------------------------------------------------- buzzer
// Active buzzer (makes its own tone) through a 2N5551 (GPIO -> 1k -> base). The only free GPIO with
// its own plug is the "Sensor AD" plug (3V3 GND AD), wired to GPIO6. [ws, ours]
constexpr int kBuzzerGpio = 6;

// ---------------------------------------------------------------- SD card
// The board has its own microSD (TF) slot in SPI mode: MOSI 11, SCK 12,
// MISO 13, chip select on CH422G EXIO4 (held low; the card is the only SPI
// device). No SD breakout is needed. [ws: taken from Waveshare's 4.3B board,
// which uses the same design; confirm on bench day with the self-test]
enum class SdMode { None, Sdmmc1Bit, Spi };
constexpr SdMode kSdMode = SdMode::Spi;
constexpr int kSdMosi = 11;
constexpr int kSdSck = 12;
constexpr int kSdMiso = 13;
constexpr int kSdCs = -1;  // chip select is on the expander, not a GPIO
constexpr int kSdClk = -1;  // only for SdMode::Sdmmc1Bit
constexpr int kSdCmd = -1;
constexpr int kSdD0 = -1;
constexpr uint32_t kSdFreqKhz = 20000;  // [ours]

// ---------------------------------------------------------------- other plugs (not used)
// UART2 plug: 3V3 GND RXD TXD on GPIO44/43 when the UART1/UART2 switch is on
// UART2. RS-485 on GPIO15/16 and CAN on GPIO19/20 go through transceivers. [ws]

// ---------------------------------------------------------------- USB
// The "USB" port is native USB on GPIO19/20 (switched with CAN by EXIO5); the
// "UART1" port is a USB-serial chip on GPIO43/44. [ws]
constexpr bool kNativeUsb = true;

}  // namespace board
