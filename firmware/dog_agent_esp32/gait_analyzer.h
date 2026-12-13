// kennel/gait_analyzer.h — steps, stride rhythm, symmetry, limping.
// Faithful to the Pi gait_analyzer.py thresholds: step spike 1.15 g over
// gravity, asymmetry > 0.20, stride-interval CV > 0.25, 20% stride drop.
// All computed on-device over a rolling window — no floats wasted.
#ifndef KENNEL_GAIT_ANALYZER_H
#define KENNEL_GAIT_ANALYZER_H

#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

class GaitAnalyzer {
 public:
  void setup(const KennelConfig& cfg) {
    cfg_ = &cfg;
    in_step_ = false;
    step_start_ = 0; step_peak_ = 0; step_integral_ = 0;
    steps_ = 0; last_step_t_ = 0; last_step_end_ = 0;
    memset(intervals_, 0, sizeof(intervals_));
    iv_head_ = 0; iv_valid_ = 0; cv_ = 0; mean_interval_ms_ = 0;
    memset(asym_ring_, 0, sizeof(asym_ring_));
    asym_head_ = 0; asym_ = 0;
    last_peak_ = 0; last_peak_valid_ = false;
    stride_ema_ = 0; stride_drop_ = 0;
    limp_start_ = 0; steps_in_limp_ = 0; limping_ = false;
    cadence_spm_ = -1; step_rate_ = 0; last_cadence_t_ = 0;
  }

  void on_imu(const ImuSample& s) {
    const uint32_t now = s.t_ms;
    // vertical channel (collar frame: +z up when standing)
    float v = s.az - 1.0f;                       // spike over gravity

    // step detection: rising above threshold after a quiet gap
    if (!in_step_) {
      if (v > cfg_->step_threshold_g &&
          static_cast<uint32_t>(now - last_step_t_) >= cfg_->step_min_gap_ms) {
        in_step_ = true;
        step_peak_ = v;
        step_start_ = now;
        step_integral_ = fabsf(v);
      }
    } else {
      step_integral_ += fabsf(v);
      if (v > step_peak_) step_peak_ = v;
      // step ends when the vertical channel settles back near gravity
      if (v < 0.35f || static_cast<uint32_t>(now - step_start_) > 600) {
        finish_step(now);
      }
    }

    // rolling stride-interval stats
    if (last_step_end_ != 0) {
      uint32_t dt = now - last_step_end_;
      (void)dt;  // intervals recorded in finish_step
    }
  }

  uint32_t steps() const { return steps_; }
  float    cadence_spm() const { return cadence_spm_; }      // steps per minute
  float    asymmetry() const { return asym_; }               // 0 = symmetric
  float    stride_cv() const { return cv_; }                // rhythm regularity
  bool     limping() const { return limping_; }              // sustained flag
  float    stride_len_proxy() const { return stride_ema_; } // baseline EMA
  float    stride_drop_frac() const { return stride_drop_; } // 0..1 vs baseline
  float    step_rate_hz() const { return step_rate_; }

  void clear_limp() { limping_ = false; }
  void restore_baseline(float ema) { if (ema > 0.01f) stride_ema_ = ema; }

 private:
  void finish_step(uint32_t now) {
    in_step_ = false;
    ++steps_;
    last_step_t_ = now;

    // stride interval
    if (last_step_end_ != 0) {
      uint32_t interval = now - last_step_end_;
      if (interval < 2000) {                    // reject pauses between walks
        intervals_[iv_head_ % kIvN] = interval;
        iv_head_++;
        iv_valid_ = iv_head_ > 1 ? (iv_head_ - 1 < kIvN ? iv_head_ - 1 : kIvN) : 0;
        compute_interval_stats();
      }
    }
    last_step_end_ = now;

    // side-to-side symmetry from consecutive peak magnitudes (a lame gait
    // loads one side harder every other step — the Pi module's lateral
    // asymmetry, estimated from vertical peak alternation)
    if (last_peak_valid_) {
      float a = last_peak_, b = step_peak_;
      float asym = (a + b) > 1e-3f ? fabsf(a - b) / (a + b) : 0.0f;
      asym_ring_[asym_head_ % kAsymN] = asym;
      asym_head_++;
      compute_asym();
    }
    last_peak_ = step_peak_;
    last_peak_valid_ = true;

    // stride length proxy: integral over the step window, slow EMA baseline
    if (stride_ema_ < 0.01f) stride_ema_ = step_integral_;   // first baseline
    else stride_ema_ = stride_ema_ * 0.995f + step_integral_ * 0.005f;
    stride_drop_ = stride_ema_ > 0.01f
        ? kf_clamp(1.0f - step_integral_ / stride_ema_, 0.0f, 1.0f) : 0.0f;

    // limp: sustained asymmetry + irregular rhythm (Pi thresholds)
    bool now_limp = asym_ > cfg_->asymmetry_threshold && cv_ > 0.0f &&
                    (cv_ > cfg_->cv_threshold ||
                     stride_drop_ > cfg_->stride_drop_frac);
    if (now_limp) {
      if (limp_start_ == 0) limp_start_ = now;
      if (now - limp_start_ >= cfg_->limp_sustain_ms &&
          steps_in_limp_ >= cfg_->limp_window_steps) limping_ = true;
      ++steps_in_limp_;
    } else {
      limp_start_ = 0;
      steps_in_limp_ = 0;
      limping_ = false;
    }

    // cadence + step rate (for activity scoring)
    if (last_cadence_t_ != 0) {
      float dt_s = static_cast<float>(now - last_cadence_t_) / 1000.0f;
      if (dt_s > 0.2f) {                           // reject jitter, keep rhythm
        float instantaneous = 60.0f / dt_s;
        cadence_spm_ = cadence_spm_ < 0 ? instantaneous
                                        : cadence_spm_ * 0.7f + instantaneous * 0.3f;
        step_rate_ = cadence_spm_ / 60.0f;
      }
    }
    last_cadence_t_ = now;
  }

  void compute_interval_stats() {
    if (iv_valid_ < 2) return;
    float mean = 0.0f;
    for (uint8_t i = 0; i < iv_valid_; ++i) mean += static_cast<float>(intervals_[i]);
    mean /= iv_valid_;
    float v = 0.0f;
    for (uint8_t i = 0; i < iv_valid_; ++i) {
      float d = static_cast<float>(intervals_[i]) - mean;
      v += d * d;
    }
    cv_ = mean > 1.0f ? sqrtf(v / iv_valid_) / mean : 0.0f;
    mean_interval_ms_ = mean;
  }

  void compute_asym() {
    uint8_t n = asym_head_ < kAsymN ? asym_head_ : kAsymN;
    if (n < 4) return;
    float sum = 0.0f;
    for (uint8_t i = 0; i < n; ++i) sum += asym_ring_[i];
    asym_ = sum / n;
  }

  static constexpr uint8_t kIvN = 16, kAsymN = 32;

  const KennelConfig* cfg_ = nullptr;

  bool     in_step_ = false;
  uint32_t step_start_ = 0;
  float    step_peak_ = 0.0f;
  float    step_integral_ = 0.0f;

  uint32_t steps_ = 0;
  uint32_t last_step_t_ = 0;
  uint32_t last_step_end_ = 0;

  uint16_t intervals_[kIvN] = {0};
  uint16_t iv_head_ = 0;
  uint8_t  iv_valid_ = 0;
  float    cv_ = 0.0f;
  float    mean_interval_ms_ = 0.0f;

  float    asym_ring_[kAsymN] = {0};
  uint16_t asym_head_ = 0;
  float    asym_ = 0.0f;

  float    last_peak_ = 0.0f;
  bool     last_peak_valid_ = false;
  float    stride_ema_ = 0.0f;
  float    stride_drop_ = 0.0f;

  uint32_t limp_start_ = 0;
  uint16_t steps_in_limp_ = 0;
  bool     limping_ = false;

  float    cadence_spm_ = -1.0f;
  float    step_rate_ = 0.0f;
  uint32_t last_cadence_t_ = 0;
};

}  // namespace kennel

#endif  // KENNEL_GAIT_ANALYZER_H
