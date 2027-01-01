// Alarm beep patterns for the active buzzer (R3.1, R4.6.3).
//
// The bought buzzer makes its own tone as soon as it has power (tested by Apa
// on 1 Jan 2027: a steady beep from one AA cell). The hub can only switch it
// on and off, so the levels differ by the number and length of the beeps:
//   high   = 3 + 2 short fast beeps (the rhythm of IEC 60601-1-8)
//   medium = 3 beeps
//   low    = 1 long beep
// The hub repeats a pattern every 5 s (high) or 10 s (medium); low plays once.
// Kept in app/ so the simulator and the board play the same thing.
#pragma once
#include <cstdint>

#include "alarms.h"

struct BeepStep {
  bool on;
  uint16_t ms;
};

namespace sound {
constexpr BeepStep kHigh[] = {{true, 120}, {false, 80},  {true, 120}, {false, 80}, {true, 120},
                              {false, 300}, {true, 120}, {false, 80}, {true, 120}};
constexpr BeepStep kMedium[] = {{true, 200}, {false, 150}, {true, 200}, {false, 150}, {true, 200}};
constexpr BeepStep kLow[] = {{true, 800}};

inline const BeepStep* pattern(AlarmLevel l, int& n) {
  switch (l) {
    case AlarmLevel::High: n = sizeof kHigh / sizeof kHigh[0]; return kHigh;
    case AlarmLevel::Medium: n = sizeof kMedium / sizeof kMedium[0]; return kMedium;
    case AlarmLevel::Low: n = sizeof kLow / sizeof kLow[0]; return kLow;
    default: n = 0; return nullptr;
  }
}
inline int pattern_ms(AlarmLevel l) {
  int n = 0, t = 0;
  const BeepStep* p = pattern(l, n);
  for (int i = 0; i < n; ++i) t += p[i].ms;
  return t;
}
}  // namespace sound
