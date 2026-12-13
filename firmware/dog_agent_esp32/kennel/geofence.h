// kennel/geofence.h — haversine fence + escape debounce + spoof-speed filter.
// Ported from the Pi dog-agent geofence.py (circular zones, R = 6 371 000 m)
// with the gps_security "impossible jump" check folded in.
#ifndef KENNEL_GEOFENCE_H
#define KENNEL_GEOFENCE_H

#include "kennel_config.h"
#include "kennel_types.h"
#include "ring_buffer.h"

namespace kennel {

class Geofence {
 public:
  void setup(const KennelConfig& cfg) {
    cfg_ = &cfg;
    zones_[0] = cfg.home;
    zone_count_ = cfg.home.enabled ? 1 : 0;
    reset_filter();
  }

  // Feed a fix; returns false if the fix was REJECTED by the speed filter
  // (implied motion faster than any dog — spoofing, glitch, or bad UART data).
  bool on_fix(const GpsFix& fix, uint32_t now) {
    if (!fix.valid) { stale_ = true; return true; }
    if (have_last_) {
      double dt = static_cast<double>(fix.t_ms - last_t_) / 1000.0;
      if (dt > 0.5) {   // ignore implied speed across very short gaps
        float d = haversine_m(last_lat_, last_lon_, fix.lat, fix.lon);
        float v = static_cast<float>(d / dt);
        if (v > cfg_->max_speed_mps) {
          last_reject_speed_ = v;
          rejected_ = true;
          return false;   // do NOT update last position from a teleport
        }
      }
    }
    rejected_ = false;
    have_last_ = true;
    last_lat_ = fix.lat; last_lon_ = fix.lon; last_t_ = fix.t_ms;
    last_fix_ = fix;
    // stale only once a fix has existed and then gone quiet — a collar with
    // no GPS at all is not "lost", it just has no GPS
    stale_ = (now - fix.t_ms) > cfg_->gps_stale_after_ms;

    // debounce: N consecutive fixes outside ALL zones
    bool inside = false;
    for (uint8_t z = 0; z < zone_count_; ++z) {
      if (zones_[z].enabled &&
          haversine_m(zones_[z].lat, zones_[z].lon, fix.lat, fix.lon) <=
              zones_[z].radius_m) {
        inside = true;
        break;
      }
    }
    float out_d = haversine_m(cfg_->home.lat, cfg_->home.lon, fix.lat, fix.lon);
    dist_out_m_ = out_d > cfg_->home.radius_m
                      ? out_d - cfg_->home.radius_m : 0.0f;

    if (!inside) {
      if (outside_run_ < 255) ++outside_run_;
    } else {
      outside_run_ = 0;
    }
    outside_ = outside_run_ >= cfg_->escape_debounce_samples;
    return true;
  }

  bool     is_outside() const { return outside_; }
  bool     is_stale() const { return stale_; }
  float    distance_out_m() const { return dist_out_m_; }
  bool     last_fix_rejected() const { return rejected_; }
  float    last_rejected_speed() const { return last_reject_speed_; }
  const GpsFix& last_fix() const { return last_fix_; }
  bool     has_fix() const { return have_last_; }
  void     reset_filter() {
    have_last_ = outside_ = rejected_ = stale_ = false;
    outside_run_ = 0; dist_out_m_ = 0.0f; last_reject_speed_ = 0.0f;
  }

  static float haversine_m(double lat1, double lon1, double lat2, double lon2) {
    constexpr double R = 6371000.0;
    double la1 = lat1 * DEG2RAD, la2 = lat2 * DEG2RAD;
    double dla = la2 - la1;
    double dlo = (lon2 - lon1) * DEG2RAD;
    double a = sin(dla * 0.5) * sin(dla * 0.5) +
               cos(la1) * cos(la2) * sin(dlo * 0.5) * sin(dlo * 0.5);
    double c = 2.0 * atan2(sqrt(a), sqrt(1.0 - a));
    return static_cast<float>(R * c);
  }

 private:
  const KennelConfig* cfg_ = nullptr;
  Zone   zones_[4];
  uint8_t zone_count_ = 0;
  double last_lat_ = 0, last_lon_ = 0;
  uint32_t last_t_ = 0;
  GpsFix  last_fix_{};
  bool    have_last_ = false;
  bool     outside_ = false;
  uint8_t outside_run_ = 0;
  float   dist_out_m_ = 0.0f;
  bool    rejected_ = false;
  float   last_reject_speed_ = 0.0f;
  bool    stale_ = false;
};

}  // namespace kennel

#endif  // KENNEL_GEOFENCE_H
