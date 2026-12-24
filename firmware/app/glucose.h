// Glucose readings: Bluetooth Glucose Service parsing (R4.4) and the rules for
// showing them and using them for alarms (R4.1.8, R4.4.6, R4.6.2).
//
// Packet layout follows the Bluetooth SIG Glucose Service 1.0 and the GATT
// Specification Supplement (Glucose Measurement 0x2A18, RACP 0x2A52).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "timeutil.h"

// IEEE 11073 16-bit SFLOAT. Returns false for NaN, NRes, +/-INF and reserved.
bool sfloat_to_double(uint16_t raw, double& out);

// mol/L -> mg/dL uses glucose molar mass 180.156 g/mol: 1 mmol/L = 18.0156 mg/dL.
constexpr double kMgdlPerMmol = 18.0156;

struct GlucoseMeasurement {
  uint16_t seq = 0;
  Civil base_time;            // meter's clock
  int16_t time_offset_min = 0;
  WallTime meter_time = 0;    // base_time + offset
  bool has_value = false;
  double mgdl = 0;            // converted
  bool unit_mol = false;      // the meter sent mol/L
  double raw_value = 0;       // as sent: kg/L or mol/L
  uint8_t type = 0;           // 0x1 capillary whole blood ... 0xA control solution
  uint8_t location = 0;
  bool has_status = false;
  uint16_t status = 0;
  bool context_follows = false;
  // Control solution: type 0xA, or sample location 0x4 "control solution"
  // (Glucose Service 1.0 lists both; a meter may use either).
  bool is_control() const { return type == 0x0A || location == 0x04; }
};

// Parse a Glucose Measurement notification. Returns false if the packet is short
// or malformed. err gets a short reason.
bool parse_glucose_measurement(const uint8_t* p, size_t n, GlucoseMeasurement& out, std::string* err = nullptr);

// Build a measurement packet (used by the fake meter, the simulator and tests).
std::vector<uint8_t> build_glucose_measurement(uint16_t seq, const Civil& t, int mgdl, bool control,
                                               int16_t offset_min = 0, bool as_mol = false);
uint16_t mgdl_to_sfloat_kgl(int mgdl);       // e.g. 118 -> 118e-5 kg/L
uint16_t mmol_to_sfloat_moll(double mmol);   // e.g. 6.5 -> 6.5e-3 mol/L

// Record Access Control Point (0x2A52).
namespace racp {
constexpr uint8_t kReportStored = 0x01, kDeleteStored = 0x02, kAbort = 0x03, kReportNumber = 0x04,
                  kNumberResponse = 0x05, kResponse = 0x06;
constexpr uint8_t kOpNull = 0x00, kOpAll = 0x01, kOpLessEq = 0x02, kOpGreaterEq = 0x03, kOpRange = 0x04,
                  kOpFirst = 0x05, kOpLast = 0x06;
constexpr uint8_t kFilterSeq = 0x01;
constexpr uint8_t kSuccess = 0x01, kOpNotSupported = 0x02, kInvalidOperator = 0x03, kOperatorNotSupported = 0x04,
                  kInvalidOperand = 0x05, kNoRecords = 0x06, kAbortFailed = 0x07, kProcedureNotCompleted = 0x08,
                  kOperandNotSupported = 0x09;
// "Report stored records with sequence number >= from" (or all if from == 0).
std::vector<uint8_t> request_from(uint32_t from_seq);
struct Response {
  uint8_t opcode = 0, req_opcode = 0, code = 0;
  uint16_t count = 0;
};
bool parse_response(const uint8_t* p, size_t n, Response& out);
}  // namespace racp

// A reading as the hub keeps it.
struct GlucoseReading {
  uint32_t seq = 0;
  int mgdl = 0;               // rounded to whole mg/dL (always the raw number, never LO/HI)
  bool control = false;
  WallTime meter_time = 0;
  WallTime rx_time = 0;       // hub clock when it arrived [decision 2]
  bool rx_time_valid = true;  // false if the hub clock was not set yet
  MonoMs rx_mono = -1;        // monotonic time it arrived, this boot only (-1 = earlier boot)
  bool stale_on_arrival = false;  // meter time was already > 2 h before rx_time
  bool test_mode = false;     // a control reading that arrived while test mode was on [decision 1]
  std::string src;            // e.g. "6.5 mmol/L" when the meter sent mol/L
};

GlucoseReading reading_from_measurement(const GlucoseMeasurement& m, WallTime rx_time, bool rx_valid,
                                        MonoMs rx_mono);

std::string glucose_display(int mgdl);  // "LO", "HI" or the number (R4.1.8)

enum class GlucoseStatus : uint8_t { Low, InTarget, AboveTarget, High };
GlucoseStatus glucose_status(int mgdl, int low_limit, int high_limit);
const char* glucose_status_text(GlucoseStatus s);

// The reading glucose alarms look at (R4.6.2, R4.4.6, decisions 1 and 2):
// newest by sequence number among blood readings (control too in test mode),
// under 2 h old by hub receive time. It may be stale_on_arrival; the caller
// decides what that means (decision 12: lows alarm, highs do not).
// Age uses the monotonic clock for readings from this boot, so a clock change
// cannot hide or revive a reading (R4.6.7). Returns nullptr if none.
const GlucoseReading* alarm_reading(const std::vector<GlucoseReading>& sorted_by_seq, WallTime now,
                                    bool now_valid, MonoMs now_mono, bool test_mode);
