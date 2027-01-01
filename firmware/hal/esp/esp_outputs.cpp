#include "esp_outputs.h"

#include "driver/gpio.h"
#include "driver/ledc.h"

namespace {
constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kBlTimer = LEDC_TIMER_1;
constexpr ledc_channel_t kBlCh = LEDC_CHANNEL_1;
constexpr ledc_timer_bit_t kBlRes = LEDC_TIMER_10_BIT;
}  // namespace

// ---------------------------------------------------------------- buzzer
bool BuzzerSound::begin(int gpio) {
  gpio_set_level(static_cast<gpio_num_t>(gpio), 0);  // before the pin is an output, so it never blips
  gpio_config_t c = {};
  c.pin_bit_mask = 1ULL << gpio;
  c.mode = GPIO_MODE_OUTPUT;
  if (gpio_config(&c) != ESP_OK) return false;
  esp_timer_create_args_t t = {};
  t.callback = [](void* self) { static_cast<BuzzerSound*>(self)->step(); };
  t.arg = this;
  t.name = "buzzer";
  if (esp_timer_create(&t, &timer_) != ESP_OK) return false;
  gpio_ = gpio;
  return true;
}

void BuzzerSound::play(AlarmLevel level) {
  if (gpio_ < 0) return;
  std::lock_guard<std::mutex> lock(mu_);
  esp_timer_stop(timer_);  // an error only means it was not running
  steps_ = sound::pattern(level, n_);
  if (!steps_ || n_ == 0) {
    off();
    return;
  }
  i_ = 0;
  start_step(esp_timer_get_time());
}

void BuzzerSound::stop() {
  if (gpio_ < 0) return;
  std::lock_guard<std::mutex> lock(mu_);
  esp_timer_stop(timer_);
  off();
}

bool BuzzerSound::playing() {
  std::lock_guard<std::mutex> lock(mu_);
  return steps_ != nullptr;
}

void BuzzerSound::off() {
  steps_ = nullptr;
  gpio_set_level(static_cast<gpio_num_t>(gpio_), 0);
}

void BuzzerSound::start_step(int64_t at_us) {
  step_end_us_ = at_us + steps_[i_].ms * 1000LL;
  gpio_set_level(static_cast<gpio_num_t>(gpio_), steps_[i_].on ? 1 : 0);
  // If the timer cannot start, be silent rather than beep forever.
  if (esp_timer_start_once(timer_, steps_[i_].ms * 1000ULL) != ESP_OK) off();
}

void BuzzerSound::step() {
  std::lock_guard<std::mutex> lock(mu_);
  // A callback that waited for the lock while play() or stop() ran is out of
  // date: the new pattern has its own timer.
  const int64_t now = esp_timer_get_time();
  if (!steps_ || now < step_end_us_) return;
  if (++i_ >= n_) {
    off();
    return;
  }
  start_step(now);
}

// ---------------------------------------------------------------- backlight
bool PwmBacklight::begin(int gpio, uint32_t hz, bool active_high) {
  active_high_ = active_high;
  ledc_timer_config_t t = {};
  t.speed_mode = kMode;
  t.duty_resolution = kBlRes;
  t.timer_num = kBlTimer;
  t.freq_hz = hz;
  t.clk_cfg = LEDC_AUTO_CLK;
  if (ledc_timer_config(&t) != ESP_OK) return false;
  ledc_channel_config_t c = {};
  c.gpio_num = gpio;
  c.speed_mode = kMode;
  c.channel = kBlCh;
  c.timer_sel = kBlTimer;
  c.duty = 0;
  c.hpoint = 0;
  c.flags.output_invert = active_high ? 0 : 1;
  ok_ = ledc_channel_config(&c) == ESP_OK;
  return ok_;
}

void PwmBacklight::set_percent(int pct) {
  if (!ok_) return;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  const uint32_t max = (1u << kBlRes) - 1;
  // Eyes see brightness roughly as the square of duty at low levels, so a
  // squared curve makes 5 % and 20 % look like real steps (self-test step 10).
  uint32_t duty = static_cast<uint32_t>(max * (pct / 100.0f) * (pct / 100.0f) + 0.5f);
  if (pct > 0 && duty == 0) duty = 1;
  ledc_set_duty(kMode, kBlCh, duty);
  ledc_update_duty(kMode, kBlCh);
}
