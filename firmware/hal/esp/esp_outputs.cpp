#include "esp_outputs.h"

#include "driver/ledc.h"

namespace {
constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kPiezoTimer = LEDC_TIMER_0;
constexpr ledc_channel_t kPiezoCh = LEDC_CHANNEL_0;
constexpr ledc_timer_t kBlTimer = LEDC_TIMER_1;
constexpr ledc_channel_t kBlCh = LEDC_CHANNEL_1;
constexpr ledc_timer_bit_t kPiezoRes = LEDC_TIMER_10_BIT;
constexpr ledc_timer_bit_t kBlRes = LEDC_TIMER_10_BIT;
}  // namespace

// ---------------------------------------------------------------- piezo
bool PiezoSound::begin(int gpio) {
  ledc_timer_config_t t = {};
  t.speed_mode = kMode;
  t.duty_resolution = kPiezoRes;
  t.timer_num = kPiezoTimer;
  t.freq_hz = 2700;
  t.clk_cfg = LEDC_AUTO_CLK;
  if (ledc_timer_config(&t) != ESP_OK) return false;
  ledc_channel_config_t c = {};
  c.gpio_num = gpio;
  c.speed_mode = kMode;
  c.channel = kPiezoCh;
  c.timer_sel = kPiezoTimer;
  c.duty = 0;  // silent; transistor off
  c.hpoint = 0;
  ok_ = ledc_channel_config(&c) == ESP_OK;
  return ok_;
}

void PiezoSound::tone(uint16_t hz) {
  if (!ok_) return;
  if (hz) {
    ledc_set_freq(kMode, kPiezoTimer, hz);
    ledc_set_duty(kMode, kPiezoCh, 1u << (kPiezoRes - 1));  // 50 % square wave: loudest for a piezo
  } else {
    ledc_set_duty(kMode, kPiezoCh, 0);
  }
  ledc_update_duty(kMode, kPiezoCh);
}

void PiezoSound::play(AlarmLevel level) {
  steps_ = sound::pattern(level, n_);
  if (!steps_ || n_ == 0) {
    stop();
    return;
  }
  i_ = 0;
  start_ = true;  // timing starts at the next poll, which knows the time
}

void PiezoSound::stop() {
  steps_ = nullptr;
  tone(0);
}

void PiezoSound::poll(MonoMs now) {
  if (!steps_) return;
  if (start_) {
    start_ = false;
    tone(steps_[0].hz);
    step_end_ = now + steps_[0].ms;
    return;
  }
  while (steps_ && now >= step_end_) {
    if (++i_ >= n_) {
      stop();
      return;
    }
    tone(steps_[i_].hz);
    step_end_ += steps_[i_].ms;
  }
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
