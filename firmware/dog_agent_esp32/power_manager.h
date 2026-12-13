// kennel/power_manager.h — staged power modes.
// The Pi power_manager's ACTIVE / IDLE / DEEP_SLEEP with a REST stage added:
// the collar's whole duty-cycling budget hangs off the mode this decides.
// Transitions are pure functions of activity variance and the clock — the
// most stable kind of code there is.
#ifndef KENNEL_POWER_MANAGER_H
#define KENNEL_POWER_MANAGER_H

#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

class PowerManager {
 public:
  void setup(const KennelConfig& cfg, uint32_t now) {
    cfg_ = &cfg;
    mode_ = PowerMode::ACTIVE;
    last_move_t_ = now;
    for (int i = 0; i < kVarN; ++i) var_buf_[i] = 1.0f;
  }

  void on_imu(const ImuSample& s) {
    const uint32_t now = s.t_ms;
    float mag = sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az);
    for (int i = 0; i + 1 < kVarN; ++i) var_buf_[i] = var_buf_[i + 1];
    var_buf_[kVarN - 1] = mag;

    if (now - last_var_t_ >= 1000) {         // 1 s activity estimate
      float mean = 0.0f;
      for (int i = 0; i < kVarN; ++i) mean += var_buf_[i];
      mean /= kVarN;
      float v = 0.0f;
      for (int i = 0; i < kVarN; ++i) {
        float d = var_buf_[i] - mean;
        v += d * d;
      }
      activity_var_ = v / kVarN;             // g² — Pi threshold: 0.3 m/s²
      last_var_t_ = now;
      if (activity_var_ > cfg_->activity_var_threshold) {
        last_move_t_ = now;
      }
    }
    (void)now;
  }

  // returns true when the mode CHANGED (caller emits the event + rebases
  // the scheduler)
  bool tick(uint32_t now, bool alert_active, bool battery_critical) {
    PowerMode want = mode_;
    uint32_t since_move = now - last_move_t_;
    bool night = is_night(now);

    if (alert_active) {
      want = PowerMode::ACTIVE;              // emergencies outrank battery
    } else if (battery_critical && mode_ != PowerMode::ACTIVE) {
      want = PowerMode::DEEP;                // survival mode: sticky while
                                             // critical and nothing is wrong
    } else if (since_move < cfg_->idle_after_ms) {
      want = PowerMode::ACTIVE;
    } else if (since_move < rest_after_(night)) {
      want = PowerMode::IDLE;
    } else {
      want = PowerMode::REST;
    }

    if (want != mode_) {
      mode_ = want;
      return true;
    }
    return false;
  }

  PowerMode mode() const { return mode_; }
  float     activity_variance() const { return activity_var_; }
  bool      is_night(uint32_t now) const {
    // `now` is millis; derive hour-of-day from a caller-provided epoch base
    uint32_t secs = (epoch_base_ms_ ? (now - epoch_base_ms_) : now) / 1000;
    uint16_t hour = static_cast<uint16_t>((secs / 3600) % 24);
    return hour >= cfg_->night_start_hour || hour < cfg_->night_end_hour;
  }
  void     set_epoch_base(uint32_t boot_epoch_ms) { epoch_base_ms_ = boot_epoch_ms; }

  // average current draw model (mA) — used for time-remaining estimates
  static float draw_ma(PowerMode m) {
    switch (m) {
      case PowerMode::ACTIVE: return 95.0f;   // GPS 1 Hz + IMU 50 Hz + radio
      case PowerMode::IDLE:   return 48.0f;
      case PowerMode::REST:   return 22.0f;
      case PowerMode::DEEP:   return 9.0f;    // timed wake + BLE beacon pulses
      default: return 50.0f;
    }
  }

 private:
  uint32_t rest_after_(bool night) const {
    return night ? cfg_->rest_after_ms / 4 : cfg_->rest_after_ms;
  }
  static constexpr int kVarN = 10;

  const KennelConfig* cfg_ = nullptr;
  PowerMode mode_ = PowerMode::ACTIVE;
  float    var_buf_[kVarN];
  float    activity_var_ = 0.0f;
  uint32_t last_move_t_ = 0;
  uint32_t last_var_t_ = 0;
  uint32_t epoch_base_ms_ = 0;
};

}  // namespace kennel

#endif  // KENNEL_POWER_MANAGER_H
