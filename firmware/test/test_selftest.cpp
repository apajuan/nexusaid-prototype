#include "doctest.h"
#include "selftest.h"

namespace {
struct FakeHw : SelfTestHw {
  std::vector<uint8_t> bus{0x23, 0x24, 0x26, 0x38, 0x40, 0x57, 0x5D, 0x68};
  bool answers = true;
  std::vector<uint8_t> scan_sensor_bus() override { return bus; }
  std::vector<uint8_t> scan_touch_bus() override { return {}; }
  bool shared_bus() override { return true; }
  bool read_temp(float& c, float& rh) override {
    c = 5, rh = 50;
    return answers;
  }
  std::string temp_chip() override { return answers ? "SHT4x at 0x46" : ""; }
  bool read_rtc(Civil&, bool&) override { return true; }
  bool read_ina219(float& v, float& ma) override { return v = 3.7f, ma = 100, true; }
  bool sd_test(std::string&) override { return true; }
};
}  // namespace

TEST_CASE("Self-test takes the temperature sensor at any of its three addresses") {
  for (int a : {0x44, 0x45, 0x46}) {
    FakeHw hw;
    hw.bus.push_back(static_cast<uint8_t>(a));
    SelfTest t;
    t.run_auto(SelfTest::I2C, hw);
    CHECK(t.steps()[SelfTest::I2C].result == StepResult::Pass);
    CHECK(t.steps()[SelfTest::I2C].detail.find("unknown") == std::string::npos);
  }
  FakeHw none;
  SelfTest t;
  t.run_auto(SelfTest::I2C, none);
  CHECK(t.steps()[SelfTest::I2C].result == StepResult::Fail);
  CHECK(t.steps()[SelfTest::I2C].detail.find("Missing: temperature sensor") != std::string::npos);
}

TEST_CASE("Self-test says which temperature sensor answered") {
  FakeHw hw;
  SelfTest t;
  t.run_auto(SelfTest::TEMP, hw);
  CHECK(t.steps()[SelfTest::TEMP].result == StepResult::Pass);
  CHECK(t.steps()[SelfTest::TEMP].detail.find("SHT4x at 0x46") != std::string::npos);
  hw.answers = false;
  t.run_auto(SelfTest::TEMP, hw);
  CHECK(t.steps()[SelfTest::TEMP].result == StepResult::Fail);
}
