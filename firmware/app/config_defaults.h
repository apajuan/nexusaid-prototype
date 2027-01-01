// NexusAid hub: every behaviour default in one place (R2.7).
//
// Each value says where it came from:
//   [teacher]   asked for by the teachers at the 26 Oct 2026 defense
//   [req]       NexusAid_REQUIREMENTS.md (technical default, Apa can change)
//   [decision]  decided by Apa on 15 or 20 Dec 2026 (see docs/GAPS.md)
//   [gap]       chosen while building, to fill a gap (see docs/GAPS.md)
//   [estimate]  a guess until bench day measures it
#pragma once
#include <cstdint>

namespace cfg {

// ---------------- Dose schedule (R4.2) [teacher] ----------------
// Minutes after midnight for the three slots (Morning, Midday, Evening).
constexpr int kDefaultSlotMin[3] = {7 * 60, 12 * 60, 20 * 60};
// Option B uses slots 0 and 2 (7:00 AM and 8:00 PM). [req]
constexpr int kTimeStepMin = 15;          // [req] R4.2.3
constexpr int kMinGapMin = 120;           // [req] R4.2.3, also checked across midnight [gap 2]
constexpr int kWindowBeforeMin = 60;      // [req] R4.2.4
constexpr int kMissedAfterMin = 30;       // [req] R4.2.5

// ---------------- Injection (R4.3) [teacher] ----------------
constexpr int kRepeatWarnMin = 30;        // [req] R4.3.2
constexpr int kUndoSeconds = 10;          // [req] R4.3.3

// ---------------- Glucose (R4.4, R4.6) ----------------
constexpr int kGlucoseLowDefault = 70;    // [req] R4.6.1, ADA level 1 hypoglycaemia
constexpr int kGlucoseHighDefault = 250;  // [req] R4.6.1
constexpr int kGlucoseLowMin = 55;        // [gap 4] lowest setting still alarms at 54 (ADA level 2)
constexpr int kGlucoseLowMax = 100;       // [gap 4]
constexpr int kGlucoseLowStep = 5;        // [gap 4]
constexpr int kGlucoseHighMin = 180;      // [gap 4] never below the 180 "above target" line
constexpr int kGlucoseHighMax = 400;      // [gap 4]
constexpr int kGlucoseHighStep = 10;      // [gap 4]
constexpr int kAboveTargetMgdl = 180;     // [req] simulator label "Above target"
constexpr int kDisplayLoBelow = 20;       // [req] R4.1.8 shows "LO" under 20
constexpr int kDisplayHiAbove = 600;      // [req] R4.1.8 shows "HI" over 600
constexpr int kGlucoseMaxAgeMin = 120;    // [req] R4.6.2, age from hub receive time [decision 2]
// A reading that was already over 2 h old by the meter's own clock when it
// reached the hub: a high gives no alarm, only a notice [gap]. A low does
// alarm, because the meter's clock may simply be wrong and a missed low is
// worse than a false alarm [decision 12, 24 Dec 2026].
constexpr bool kRejectStaleOnArrival = true;
constexpr bool kStaleLowAlarms = true;
// Old readings are judged when the whole sync is in, not one by one, so old
// lows in a long history do not each set off the alarm. If the end of the sync
// never comes, this long after the last record.
constexpr int kSyncSettleSec = 60;        // [gap]
constexpr int kTestModeAutoOffMin = 60;   // [gap] test mode turns itself off [decision 1]

// ---------------- Temperature (R4.5) ----------------
constexpr int kTempReadEverySec = 10;     // [req] R4.5.1
constexpr int kTempLogEveryMin = 5;       // [req] R4.5.1
constexpr int kTempChartHours = 48;       // [req] R4.5.1
constexpr float kTempWarmOn = 30.0f;      // [req] R4.5.2
constexpr float kTempWarmOff = 29.5f;
constexpr float kTempFreezeOn = 2.0f;     // [req] R4.5.3
constexpr float kTempFreezeOff = 2.5f;
constexpr float kTempCautionOn = 4.0f;    // [decision 8]
constexpr float kTempCautionOff = 4.5f;
constexpr bool kTempCautionEnabled = true;  // [decision 8] can be turned off in Settings
constexpr float kTempCoolBelow = 8.0f;    // [req] R4.5.4 labels
constexpr float kTempWarmLabelAbove = 25.0f;
constexpr int kTempConfirmReads = 3;      // [gap] 3 reads in a row (30 s) before a temperature alarm
constexpr int kTempFailReads = 3;         // [gap] 3 failed reads in a row = "Sensor error"

// ---------------- Battery (R4.7) ----------------
constexpr int kBatteryLowPercent = 20;    // [decision 5]
constexpr int kBatteryLowClearPercent = 23;  // [gap] small hysteresis so it does not flicker
constexpr float kChargingBelowmA = -50.0f;   // [estimate] current into the pack = charging
// Resistance between the cell and the INA219 bus pin (one cell, fuse, blue
// protection board, shunt, wires: 0.05 + 0.04 + 0.05 + 0.10 + 0.02). Used to undo the voltage drop under load. [estimate]
constexpr float kPackPathOhms = 0.26f;
constexpr int kBatteryLogEveryMin = 15;   // [req] R4.7.5
// How often the time is saved, to fill in the Set time page after a power cut
// without a clock chip. The flash spreads the writes, so this does not wear it.
constexpr int kRememberTimeEveryMin = 10;
constexpr float kBatterySmoothTauSec = 60.0f;  // [gap] smoothing time constant

// ---------------- Alarms (R4.6) ----------------
constexpr int kRepeatHighSec = 5;         // [req] R4.6.3
constexpr int kRepeatMediumSec = 10;      // [req] R4.6.3
constexpr int kSilenceHighMin = 15;       // [req] R4.6.4
constexpr int kSilenceOtherMin = 30;      // [req] R4.6.4
// Missed dose sound (gap 1, decided by Apa 20 Dec 2026): sound for the first
// 5 min (medium beep every 10 s), then a 15 s alarm every 30 min, counted from
// when the alarm started. The banner stays up the whole time. It ends when a
// counted tap is recorded or the next dose window opens. Decision 11 (20 Dec):
// for the last dose, the 30 min reminders stop at midnight.
constexpr int kMissedLoudMin = 5;         // [decision 10]
constexpr int kMissedBurstEveryMin = 30;  // [decision 10]
constexpr int kMissedBurstSec = 15;       // [decision 10]
constexpr int kMissedBurstRepeatMs = 1000;  // [gap] medium pattern (0.9 s) back to back during a 15 s burst

// ---------------- Screen and power (R4.7) ----------------
constexpr int kScreenTimeoutSecDefault = 60;  // [req] R4.7.1
constexpr bool kAllowSleepDefault = false;    // [req] R4.7.2, IP5306 45 mA cut-off
constexpr bool kKeepAliveDefault = false;     // [req] R4.7.3, off until measured
constexpr int kKeepAliveBacklightPct = 5;     // [estimate] dim backlight instead of off
constexpr int kBacklightOnPct = 80;           // [estimate]

// ---------------- Storage (R5) ----------------
constexpr long kLogRotateBytes = 1024L * 1024L;  // [gap 5] about 50 days of events per file
constexpr int kLogKeepArchives = 3;              // [gap 5] events.1..3.csv kept in flash
constexpr int kSdRetrySec = 10;                  // [gap 5] try to mount a card every 10 s

// ---------------- Lists kept in memory for the screens ----------------
constexpr int kMaxReadingsKept = 500;
constexpr int kMaxInjectionsKept = 200;

// ---------------- Meter link ----------------
constexpr int kMeterScanWindowSec = 30;
constexpr int kSelfTestBleScanSec = 10;   // [req] R6.2 step 9

}  // namespace cfg
