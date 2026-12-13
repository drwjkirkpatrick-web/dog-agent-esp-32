// kennel/vitals.h — heart-rate / temperature / heat-stress monitoring.
// The Pi dog-agent's health_monitor, reduced to the judgments an ESP32 must
// make on its own: is this heart dangerous, is this dog overheating.
// Resting-HR baseline is learned slowly (only while the dog is at rest).
#ifndef KENNEL_VITALS_H
#define KENNEL_VITALS_H

#include "kalman1d.h"
#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

class Vitals {
 public:
  void setup(const KennelConfig& cfg, uint32_t now) {
    cfg_ = &cfg;
    hr_kf_.init(cfg.resting_hr_bpm, 25.0f);
    hr_baseline_ = cfg.resting_hr_bpm;
    last_sample_t_ = now;
    hr_ = hr_raw_ = temp_ = temp_raw_ = hum_raw_ = 0;
    hr_last_t_ = 0;
    hr_alert_start_ = hr_crit_start_ = heat_start_ = 0;
    hr_high_ = hr_critical_ = temp_high_ = heat_critical_ = humid_hot_ = false;
  }

  void on_vitals(const VitalSample& v, bool at_rest, uint32_t now) {
    if (!v.valid) return;
    last_sample_t_ = now;
    hr_raw_ = v.hr_bpm;
    temp_raw_ = v.temp_c;
    hum_raw_ = v.humidity_pct;

    float dt = static_cast<float>(now - hr_last_t_) / 1000.0f;
    if (hr_last_t_ != 0 && dt > 0.0f) hr_kf_.predict(dt, 2.0f);
    hr_kf_.update(v.hr_bpm, 30.0f);
    hr_last_t_ = now;
    hr_ = hr_kf_.value();

    // resting baseline: only learn while the dog is actually resting
    if (at_rest && v.hr_bpm < hr_baseline_ + 15.0f && v.hr_bpm > 30.0f) {
      hr_baseline_ = hr_baseline_ * 0.995f + v.hr_bpm * 0.005f;
    }
    temp_ = temp_ < 20.0f ? v.temp_c : temp_ * 0.7f + v.temp_c * 0.3f;

    // ---- judgments ----------------------------------------------------------
    hr_high_ = hr_ > cfg_->hr_alert_high_bpm;        // caution while resting
    hr_critical_ = hr_ > cfg_->hr_critical_high_bpm || hr_ < cfg_->hr_critical_low_bpm;
    if (hr_high_ || hr_critical_) {
      if (hr_alert_start_ == 0) hr_alert_start_ = now;
    } else {
      hr_alert_start_ = 0;
    }
    temp_high_ = temp_ > cfg_->temp_alert_c && temp_ <= cfg_->temp_critical_c;
    heat_critical_ = temp_ > cfg_->temp_critical_c;
    humid_hot_ = hum_raw_ > cfg_->heat_humidity_pct && temp_ > cfg_->temp_alert_c;

    if (hr_critical_ && hr_crit_start_ == 0) hr_crit_start_ = now;
    if (!hr_critical_) hr_crit_start_ = 0;
    if (heat_critical_ && heat_start_ == 0) heat_start_ = now;
    if (!heat_critical_) heat_start_ = 0;
  }

  // sustained() gates: critical vitals must persist before the FSM reacts
  bool hr_critical_sustained(uint32_t now, uint32_t need_ms) const {
    return hr_crit_start_ != 0 && now - hr_crit_start_ >= need_ms;
  }
  bool heat_critical_sustained(uint32_t now, uint32_t need_ms) const {
    return heat_start_ != 0 && now - heat_start_ >= need_ms;
  }
  bool hr_high_sustained(uint32_t now, uint32_t need_ms) const {
    return hr_alert_start_ != 0 && now - hr_alert_start_ >= need_ms;
  }

  float    hr() const { return hr_; }
  float    hr_raw() const { return hr_raw_; }
  float    baseline_hr() const { return hr_baseline_; }
  void     restore_baseline(float bpm) {
    if (bpm > 30.0f && bpm < 200.0f) hr_baseline_ = bpm;
  }
  float    temp() const { return temp_; }
  float    humidity() const { return hum_raw_; }
  bool     hr_high() const { return hr_high_; }
  bool     temp_high() const { return temp_high_; }
  bool     heat_critical() const { return heat_critical_; }
  uint32_t last_sample_age_ms(uint32_t now) const { return now - last_sample_t_; }

 private:
  const KennelConfig* cfg_ = nullptr;
  Kalman1D hr_kf_;
  float    hr_ = 0, hr_raw_ = 0, temp_ = 0, temp_raw_ = 0, hum_raw_ = 0;
  float    hr_baseline_ = 70;
  uint32_t hr_last_t_ = 0;
  uint32_t hr_alert_start_ = 0, hr_crit_start_ = 0, heat_start_ = 0;
  uint32_t last_sample_t_ = 0;
  bool     hr_high_ = false, hr_critical_ = false;
  bool     temp_high_ = false, heat_critical_ = false, humid_hot_ = false;
};

}  // namespace kennel

#endif  // KENNEL_VITALS_H
