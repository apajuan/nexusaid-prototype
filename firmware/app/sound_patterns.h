// Alarm tone patterns for the passive piezo (R3.1, R4.6.3).
//
// Shaped after IEC 60601-1-8 so the three levels sound different even to
// someone who does not look at the screen:
//   high   = 3 + 2 fast pulses (the standard's high-priority rhythm), highest pitch
//   medium = 3 slower pulses
//   low    = 2 long, low pulses
// The hub repeats a pattern every 5 s (high) or 10 s (medium); low plays once.
// Pitches sit near a typical piezo disc resonance (2 to 4 kHz), where it is
// loudest. Kept in app/ so the simulator and the board play the same thing.
#pragma once
#include <cstdint>

#include "alarms.h"

struct ToneStep {
  uint16_t hz;  // 0 = silence
  uint16_t ms;
};

namespace sound {
constexpr ToneStep kHigh[] = {{3100, 120}, {0, 80},  {3100, 120}, {0, 80},  {3100, 120},
                              {0, 300},    {3100, 120}, {0, 80},  {3100, 120}};
constexpr ToneStep kMedium[] = {{2700, 200}, {0, 150}, {2700, 200}, {0, 150}, {2700, 200}};
constexpr ToneStep kLow[] = {{2200, 300}, {0, 200}, {2200, 300}};

inline const ToneStep* pattern(AlarmLevel l, int& n) {
  switch (l) {
    case AlarmLevel::High: n = sizeof kHigh / sizeof kHigh[0]; return kHigh;
    case AlarmLevel::Medium: n = sizeof kMedium / sizeof kMedium[0]; return kMedium;
    case AlarmLevel::Low: n = sizeof kLow / sizeof kLow[0]; return kLow;
    default: n = 0; return nullptr;
  }
}
inline int pattern_ms(AlarmLevel l) {
  int n = 0, t = 0;
  const ToneStep* p = pattern(l, n);
  for (int i = 0; i < n; ++i) t += p[i].ms;
  return t;
}
}  // namespace sound
