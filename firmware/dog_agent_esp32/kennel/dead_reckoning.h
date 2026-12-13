// kennel/dead_reckoning.h — GPS-denied position from steps + gyro heading.
// The Pi dog-agent's dead_reckoning module: when the fence is dense forest or
// the house swallows GPS, steps × stride length along the fused heading keep
// a position estimate alive. Confidence decays with distance since last fix.
#ifndef KENNEL_DEAD_RECKONING_H
#define KENNEL_DEAD_RECKONING_H

#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

class DeadReckoning {
 public:
  void setup(const KennelConfig& cfg) {
    cfg_ = &cfg;
    // default medium-dog stride; refine later from gait baseline
    stride_len_m_ = 0.55f;
    anchor_lat_ = anchor_lon_ = 0;
    have_anchor_ = false;
    dr_east_ = dr_north_ = dr_dist_ = 0;
    heading_ = gyro_bias_ = confidence_ = 0;
    last_t_ = still_start_ = 0;
  }

  // call at IMU rate; gyro in deg/s (z = yaw rate)
  void on_imu(const ImuSample& s) {
    float mag = sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az);
    bool still = fabsf(mag - 1.0f) < 0.08f && fabsf(s.gz) < 2.0f;

    if (still) {
      if (still_start_ == 0) still_start_ = s.t_ms;
      if (s.t_ms - still_start_ >= 2000) {       // recalibrate yaw-rate bias
        gyro_bias_ = gyro_bias_ * 0.9f + s.gz * 0.1f;
      }
    } else {
      still_start_ = 0;
    }

    if (last_t_ != 0) {
      float dt = static_cast<float>(s.t_ms - last_t_) / 1000.0f;
      if (dt > 0.0f && dt < 0.5f) {
        heading_ += (s.gz - gyro_bias_) * dt;
        if (heading_ > 180.0f) heading_ -= 360.0f;
        if (heading_ < -180.0f) heading_ += 360.0f;
      }
    }
    last_t_ = s.t_ms;
  }

  void on_step() {
    // step vector along current heading (x = east, y = north)
    float rad = heading_ * DEG2RAD;
    float dx = sinf(rad) * stride_len_m_;     // east
    float dy = cosf(rad) * stride_len_m_;     // north
    dr_east_ += dx;
    dr_north_ += dy;
    dr_dist_ += stride_len_m_;
    confidence_ = kf_clamp(1.0f - dr_dist_ / 200.0f, 0.0f, 1.0f);
  }

  // anchor on a fresh GPS fix — resets the accumulated offset
  void on_fix(double lat, double lon) {
    anchor_lat_ = lat;
    anchor_lon_ = lon;
    dr_east_ = dr_north_ = 0.0f;
    dr_dist_ = 0.0f;
    confidence_ = 1.0f;
    have_anchor_ = true;
  }

  // dead-reckoned position (only meaningful with an anchor + steps)
  bool estimate(double& lat, double& lon) const {
    if (!have_anchor_) return false;
    lat = anchor_lat_ + dr_north_ / 111320.0;
    double coslat = cos(anchor_lat_ * DEG2RAD);
    lon = anchor_lon_ + (dr_east_ / (111320.0 * (coslat > 0.01 ? coslat : 0.01)));
    return true;
  }

  float    confidence() const { return confidence_; }
  float    heading_deg() const { return heading_; }
  float    distance_since_fix_m() const { return dr_dist_; }
  float    stride_len_m() const { return stride_len_m_; }
  void     set_stride_len(float m) { if (m > 0.2f && m < 1.5f) stride_len_m_ = m; }

 private:
  const KennelConfig* cfg_ = nullptr;
  double  anchor_lat_ = 0, anchor_lon_ = 0;
  bool    have_anchor_ = false;
  float   dr_east_ = 0, dr_north_ = 0, dr_dist_ = 0;
  float   heading_ = 0, gyro_bias_ = 0;
  float   stride_len_m_ = 0.55f;
  float   confidence_ = 0;
  uint32_t last_t_ = 0, still_start_ = 0;
};

}  // namespace kennel

#endif  // KENNEL_DEAD_RECKONING_H
