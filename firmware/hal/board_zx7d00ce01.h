// Every board-specific value for the ZX7D00CE01 7" ESP32-S3 board, in one file
// (HANDOFF section 5: "swapping boards, or correcting a pin, is a one-file
// change").
//
// Each value is tagged:
//   [ds]   from the ZX7D00CE01S / WT32S3-07S datasheet. Not yet checked on
//          the real board, which is sold as ZX7D00CE01 (no S).
//   [est]  a sensible starting value, to confirm on the bench.
//   [ours] our own choice for parts we add (sensors, buzzer, SD).
// docs/PINMAP.md lists the same values. Change both together.
#pragma once
#include <cstdint>

namespace board {

// ---------------------------------------------------------------- display
constexpr int kLcdWidth = 800;   // [ds]
constexpr int kLcdHeight = 480;  // [ds]
// RGB565 parallel bus. Data lines D0..D15 in bus order: D0-D4 blue,
// D5-D10 green, D11-D15 red (ESP-IDF esp_lcd order). [ds]
constexpr int kLcdData[16] = {17, 16, 15, 7, 6, 21, 0, 46, 3, 8, 18, 10, 11, 12, 13, 14};
constexpr int kLcdHsync = 5;   // [ds]
constexpr int kLcdVsync = 38;  // [ds]
constexpr int kLcdDe = 39;     // [ds]
constexpr int kLcdPclk = 9;    // [ds]
// Panel timing for the EK9716BD4 800x480 panel. Typical values for this
// panel family; replace with the vendor demo's numbers when we have them.
constexpr uint32_t kLcdPclkHz = 16 * 1000 * 1000;  // [est] 16 MHz
constexpr int kLcdHsyncPulse = 4;    // [est]
constexpr int kLcdHsyncBack = 8;     // [est]
constexpr int kLcdHsyncFront = 8;    // [est]
constexpr int kLcdVsyncPulse = 4;    // [est]
constexpr int kLcdVsyncBack = 8;     // [est]
constexpr int kLcdVsyncFront = 8;    // [est]
constexpr bool kLcdPclkActiveNeg = true;  // [est] data latched on the falling edge
// Bounce buffer in internal RAM, so PSRAM traffic does not make the picture
// drift while the CPU draws (Espressif's advice for 800x480 RGB panels).
constexpr int kLcdBounceLines = 10;  // [est]

// Backlight: PWM on GPIO45. [ds] GPIO45 is a strapping pin, fine as output.
constexpr int kBacklightGpio = 45;
constexpr uint32_t kBacklightPwmHz = 20000;  // [est] above hearing
constexpr bool kBacklightActiveHigh = true;  // [est]

// ---------------------------------------------------------------- touch bus
// GT911 touch and the AW9523 expander share I2C bus 0. [ds]
// The datasheet table says GPIO47 = SCL, GPIO48 = SDA. HANDOFF lists this as
// unconfirmed, so the self-test step 1 prints what answers.
constexpr int kTouchI2cPort = 0;
constexpr int kTouchSda = 48;  // [ds]
constexpr int kTouchScl = 47;  // [ds]
constexpr uint32_t kTouchI2cHz = 400000;  // [ds] GT911 supports 400 kHz
constexpr uint8_t kGt911Addr = 0x5D;      // [ds] 0x14 is tried too
constexpr uint8_t kGt911AltAddr = 0x14;
constexpr int kTouchIntGpio = -1;         // [ds] not connected; we poll
// Touch panel to screen mapping. [est] flip if taps land mirrored.
constexpr bool kTouchSwapXY = false;
constexpr bool kTouchMirrorX = false;
constexpr bool kTouchMirrorY = false;

// AW9523 I/O expander (address 0x58 + AD pins). [ds] P1_0 = LCD reset,
// P1_1 = touch reset.
constexpr uint8_t kAw9523AddrFirst = 0x58;
constexpr uint8_t kAw9523AddrLast = 0x5B;
constexpr int kAwLcdResetBit = 0;   // port 1 bit 0  [ds]
constexpr int kAwTouchResetBit = 1; // port 1 bit 1  [ds]

// ---------------------------------------------------------------- sensor bus
// Recommendation (gap extra): put SHT31, DS3231 and INA219 on their own bus
// (I2C 1, GPIO40/41) so a fault on the 50 cm hinge cable cannot freeze the
// touch screen. Set kSensorsOnTouchBus = true to use the shared bus instead,
// as the handoff first suggested.
constexpr bool kSensorsOnTouchBus = false;  // [ours]
constexpr int kSensorI2cPort = 1;
constexpr int kSensorSda = 40;  // [ours] header pin, free per [ds]
constexpr int kSensorScl = 41;  // [ours]
// 100 kHz to start: the hinge cable adds capacitance (E3). The ngspice
// check in hardware/ shows the rise time margin at 100 and 400 kHz.
constexpr uint32_t kSensorI2cHz = 100000;  // [ours]
constexpr uint8_t kSht31Addr = 0x44;
constexpr uint8_t kDs3231Addr = 0x68;
constexpr uint8_t kAt24c32Addr = 0x57;  // EEPROM on most DS3231 modules (unused)
constexpr uint8_t kIna219Addr = 0x40;
// INA219 shunt on the common module: 0.1 ohm. [ds of module, confirm]
constexpr float kIna219ShuntOhm = 0.1f;

// ---------------------------------------------------------------- buzzer
// Passive piezo through a 2N5551 (GPIO -> 1k -> base). Decision 15 Dec 2026.
constexpr int kPiezoGpio = 4;  // [ours]

// ---------------------------------------------------------------- SD card
// The datasheet does not show a card slot. If the board has none, a microSD
// breakout runs in 1-bit SD mode on three free pins (CLK, CMD, D0), which
// leaves the other free pins for the sensor bus and the buzzer.
// CMD and D0 need 10k pull-ups to 3V3 (most breakouts have them).
enum class SdMode { None, Sdmmc1Bit, Spi };
constexpr SdMode kSdMode = SdMode::Sdmmc1Bit;  // [ours]
constexpr int kSdClk = 1;   // [ours]
constexpr int kSdCmd = 2;   // [ours]
constexpr int kSdD0 = 42;   // [ours]
constexpr int kSdCs = -1;   // only for SdMode::Spi
constexpr uint32_t kSdFreqKhz = 20000;  // [ours] default speed, safe on a short lead

// ---------------------------------------------------------------- USB
// If the USB-C port is native USB (GPIO19/20), those pins are not free.
// The firmware never touches GPIO19/20. [ds]
constexpr bool kNativeUsb = true;  // [est] decides only which console is primary

}  // namespace board
