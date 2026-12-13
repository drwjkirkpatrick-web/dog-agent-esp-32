// kennel/battery_model.h — LiPo state-of-charge + time remaining.
// Ported in spirit from the Pi battery_monitor: open-coltage curve with load
// compensation, charge integration for the solar panel, and the two events
// that matter (LOW, CRITICAL).
#ifndef KENNEL_BATTERY_MODEL_H
#define KENNEL_BATTERY_MODEL_H

#include "kennel_config.h"
#include "kennel_types.h"
#include "power_manager.h"

namespace kennel {

class BatteryModel {
 public:
  void setup(const KennelConfig& cfg, float capacity_mah) {
    cfg_ = &cfg;
    capacity_mah_ = capacity_mah;
    memset(&last_, 0, sizeof(last_));
    charge_mah_ = capacity_mah * 0.8f;
    percent_ = 80.0f;
    hours_left_ = 20.0f;
    low_now_ = critical_now_ = false;
    last_t_ = 0;
  }

  void on_sample(const BatterySample& s, PowerMode mode, uint32_t now) {
    last_ = s;
    float draw = PowerManager::draw_ma(mode);
    // load compensation: V_oc ≈ V_meas + I·R (R ≈ 0.15 Ω for 1S pack + leads)
    float v_oc = s.voltage + (draw * 0.15f) / 1000.0f;
    float pct = s.percent >= 0.0f && s.percent <= 100.0f && !isnan(s.percent)
                    ? s.percent
                    : ocv_to_percent(v_oc);
    percent_ = pct;

    // charge integration (solar): net coulombs in/out since last sample
    if (last_t_ != 0) {
      float dt_h = static_cast<float>(now - last_t_) / 3600000.0f;
      float net_ma = s.charging ? s.charge_mw / s.voltage : -draw;
      charge_mah_ += net_ma * dt_h;
      if (charge_mah_ < 0) charge_mah_ = 0;
      if (charge_mah_ > capacity_mah_) charge_mah_ = capacity_mah_;
    }
    last_t_ = now;

    low_now_ = pct <= cfg_->battery_low_pct;
    critical_now_ = pct <= cfg_->battery_critical_pct;

    // time remaining at the CURRENT mode's draw
    float usable_mah = kf_clamp(charge_mah_ > 1.0f ? charge_mah_
                                                   : capacity_mah_ * pct / 100.0f,
                                0.0f, capacity_mah_);
    float reserve = capacity_mah_ * 0.05f;   // never ride below 5%
    hours_left_ = draw > 0.1f
        ? (usable_mah - reserve) / draw
        : 24.0f * 30.0f;
    if (hours_left_ < 0) hours_left_ = 0;
  }

  float    percent() const { return percent_; }
  float    voltage() const { return last_.voltage; }
  bool     charging() const { return last_.charging; }
  bool     low() const { return low_now_; }
  bool     critical() const { return critical_now_; }
  float    hours_left() const { return hours_left_; }
  float    capacity_mah() const { return capacity_mah_; }

  // 10-point 1S LiPo OCV curve (rest voltage → % charge)
  static float ocv_to_percent(float v) {
    static const float kOcv[10][2] = {
      {4.20f, 100}, {4.10f, 88}, {4.00f, 74}, {3.90f, 59}, {3.80f, 44},
      {3.70f, 29},  {3.60f, 16}, {3.50f, 9},  {3.40f, 4},  {3.30f, 0},
    };
    if (v >= kOcv[0][0]) return 100.0f;
    for (int i = 0; i + 1 < 10; ++i) {
      if (v <= kOcv[i][0] && v > kOcv[i + 1][0]) {
        float t = (kOcv[i][0] - v) / (kOcv[i][0] - kOcv[i + 1][0]);
        return kf_lerp(kOcv[i][1], kOcv[i + 1][1], t);
      }
    }
    return 0.0f;
  }

 private:
  const KennelConfig* cfg_ = nullptr;
  BatterySample last_{};
  float    capacity_mah_ = 2000.0f;
  float    charge_mah_ = 1600.0f;
  float    percent_ = 80.0f;
  float    hours_left_ = 20.0f;
  bool     low_now_ = false, critical_now_ = false;
  uint32_t last_t_ = 0;
};

}  // namespace kennel

#endif  // KENNEL_BATTERY_MODEL_H
