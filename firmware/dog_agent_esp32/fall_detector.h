// kennel/fall_detector.h — impact + immobility fall confirmation.
// Faithful to the Pi fall_detection.py: arm on |a| ≥ 3 g, confirm within a
// 20 s window via immobility, upgrade by upside-down pose or ≥ 4.5 g impact,
// and SUPPRESS when the pre-impact second looked like play (variance > 2 g²).
#ifndef KENNEL_FALL_DETECTOR_H
#define KENNEL_FALL_DETECTOR_H

#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

class FallDetector {
 public:
  void setup(const KennelConfig& cfg) {
    cfg_ = &cfg;
    // full rolling-state reset — setup() must produce a deterministic core
    for (int i = 0; i < kVarN; ++i) var_buf_[i] = 1.0f;
    var_est_ = 0.0f;
    accel_magnitude_ = 1.0f;
    armed_ = confirmed_ = upside_down_seen_ = false;
    impact_peak_g_ = 0.0f;
    window_end_ = immobile_start_ = confirm_t_ = play_suppress_until_ = 0;
    severity_ = Severity::NONE;
  }

  void on_imu(const ImuSample& s) {
    const uint32_t now = s.t_ms;
    float mag = sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az);
    accel_magnitude_ = mag;

    // 1-second rolling variance of |a| (for play check + immobility check)
    push_variance_sample(now, mag);
    float var = accel_variance();

    // play check: variance over the second BEFORE an impact
    if (mag >= cfg_->impact_threshold_g) {
      if (!armed_ && var > cfg_->play_variance_g2) {
        play_suppress_until_ = now + 1500;    // energetic dog — hold judgement
      }
      if (!armed_ &&
          static_cast<int32_t>(play_suppress_until_ - now) <= 0) {
        armed_ = true;
        impact_peak_g_ = mag;
        window_end_ = now + cfg_->confirm_window_ms;
        immobile_start_ = 0;
        upside_down_seen_ = false;
      } else if (armed_ && mag > impact_peak_g_) {
        impact_peak_g_ = mag;
      }
    }

    if (armed_) {
      // orientation: pitch/roll from gravity direction (accel-only)
      float pitch = atan2f(s.ay, sqrtf(s.ax * s.ax + s.az * s.az)) *
                    (180.0f / PI_F);
      float roll  = atan2f(-s.ax, s.az) * (180.0f / PI_F);
      if (fabsf(pitch) > cfg_->upside_down_deg ||
          fabsf(roll) > cfg_->upside_down_deg) upside_down_seen_ = true;

      // immobility: quiet accel near 1 g for the required duration
      bool still = var < cfg_->immobile_variance_g2 &&
                   fabsf(mag - 1.0f) < 0.25f;
      if (still) {
        if (immobile_start_ == 0) immobile_start_ = now;
        if (now - immobile_start_ >= cfg_->immobile_confirm_ms && !confirmed_) {
          confirm(now);
        }
      } else {
        immobile_start_ = 0;
      }

      // window expiry without confirmation → clear (dog got up and moved)
      if (static_cast<int32_t>(now - window_end_) >= 0) {
        armed_ = false;
        if (!confirmed_) { /* dog recovered on its own — no event */ }
        confirmed_ = false;
      }
    }
  }

  bool     armed() const { return armed_; }
  bool     confirmed() const { return confirmed_; }
  Severity severity() const { return severity_; }
  float    peak_g() const { return impact_peak_g_; }

  // The FSM consumes the confirmation once, then it clears.
  void consume() { confirmed_ = false; armed_ = false; }

 private:
  void confirm(uint32_t now) {
    confirmed_ = true;
    confirm_t_ = now;
    severity_ = Severity::MODERATE;
    if (impact_peak_g_ >= cfg_->severe_impact_g) severity_ = Severity::SEVERE;
    if (upside_down_seen_ && severity_ < Severity::SEVERE)
      severity_ = Severity::SEVERE;   // landed badly + stayed down
    else if (!upside_down_seen_ && impact_peak_g_ < cfg_->severe_impact_g)
      severity_ = Severity::MODERATE;
    if (severity_ == Severity::MODERATE &&
        impact_peak_g_ < cfg_->impact_threshold_g * 1.2f)
      severity_ = Severity::MINOR;
  }

  // ---- tiny 1 Hz-equivalent rolling variance over ~1 s of samples
  void push_variance_sample(uint32_t now, float mag) {
    (void)now;
    int n = kVarN;
    float mean = 0.0f;
    for (int i = 0; i < n; ++i) mean += var_buf_[i];
    mean /= n;
    float v = 0.0f;
    for (int i = 0; i < n; ++i) {
      float d = var_buf_[i] - mean;
      v += d * d;
    }
    var_est_ = v / n;
    // shift and append (10 Hz feed → window ≈ 1 s)
    for (int i = 0; i + 1 < n; ++i) var_buf_[i] = var_buf_[i + 1];
    var_buf_[n - 1] = mag;
  }
  float accel_variance() const { return var_est_; }

  static constexpr int kVarN = 10;

  const KennelConfig* cfg_ = nullptr;
  float   var_buf_[kVarN] = {1.0f};
  float   var_est_ = 0.0f;
  float   accel_magnitude_ = 1.0f;
  bool    armed_ = false;
  bool    confirmed_ = false;
  bool    upside_down_seen_ = false;
  float   impact_peak_g_ = 0.0f;
  uint32_t window_end_ = 0;
  uint32_t immobile_start_ = 0;
  uint32_t confirm_t_ = 0;
  uint32_t play_suppress_until_ = 0;
  Severity severity_ = Severity::NONE;
};

}  // namespace kennel

#endif  // KENNEL_FALL_DETECTOR_H
