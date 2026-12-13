// kennel/bark_detector.h — ESP-scale bark classifier.
// The Pi dog-agent runs a TFLite model; an ESP32 has no room for it, so this
// is the Pi project's own rule-based fallback, tightened: energy envelope +
// zero-crossing + rhythm give play / distress / alert / howl / background.
// Sustained distress ≥ 30 s raises the same alert the Pi's module does.
#ifndef KENNEL_BARK_DETECTOR_H
#define KENNEL_BARK_DETECTOR_H

#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

class BarkDetector {
 public:
  void setup(const KennelConfig& cfg) {
    cfg_ = &cfg;
    last_ = BarkClass::SILENCE;
    distress_start_ = 0; distress_s_ = 0; distress_alert_ = false;
    burst_count_ = 0; burst_t_ = 0; total_barks_ = 0;
  }

  void on_window(const MicWindow& w) {
    const uint32_t now = w.t_ms;
    last_ = classify(w);

    switch (last_) {
      case BarkClass::DISTRESS: {
        if (distress_start_ == 0) distress_start_ = now;
        float sustained = (now - distress_start_) / 1000.0f;
        distress_s_ = sustained;
        distress_alert_ = sustained >= cfg_->distress_sustain_s;
        break;
      }
      case BarkClass::ALERT_BARK:
      case BarkClass::PLAY:
      case BarkClass::HOWL:
        distress_start_ = 0;     // barking interrupts whining
        distress_s_ = 0.0f;
        distress_alert_ = false;
        break;
      default:
        // quiet window also lets the distress timer cool, slowly
        distress_start_ = 0;
        distress_s_ = 0.0f;
        distress_alert_ = false;
    }

    if (last_ == BarkClass::ALERT_BARK || last_ == BarkClass::PLAY ||
        last_ == BarkClass::HOWL) {
      ++total_barks_;
    }
  }

  BarkClass classification() const { return last_; }
  bool     distress_alert() const { return distress_alert_; }
  float    distress_seconds() const { return distress_s_; }
  uint32_t total_barks() const { return total_barks_; }

  static const char* bark_name(BarkClass c) {
    switch (c) {
      case BarkClass::SILENCE: return "silence";
      case BarkClass::PLAY: return "play";
      case BarkClass::DISTRESS: return "distress";
      case BarkClass::ALERT_BARK: return "alert";
      case BarkClass::HOWL: return "howl";
      case BarkClass::BACKGROUND: return "background";
    }
    return "?";
  }

 private:
  BarkClass classify(const MicWindow& w) {
    // -- silence / background ------------------------------------------------
    if (w.rms_db < 40.0f) return BarkClass::SILENCE;
    if (w.rms_db < cfg_->bark_min_db - 6.0f && w.duration_ms < 400.0f)
      return BarkClass::BACKGROUND;

    // -- howl: long, sustained, tonal ------------------------------------------
    if (w.duration_ms >= cfg_->howl_min_ms && w.zcr < 0.12f &&
        w.centroid_hz > 250.0f && w.centroid_hz < 1400.0f)
      return BarkClass::HOWL;

    // -- sharp bark burst -------------------------------------------------------
    bool burst = w.rms_db >= cfg_->bark_min_db &&
                 w.duration_ms >= cfg_->bark_min_ms &&
                 w.duration_ms <= cfg_->bark_max_ms;
    if (burst) {
      uint32_t now = w.t_ms;
      // rhythm bookkeeping: ≥3 bursts within 10 s = alarm bark
      if (burst_count_ == 0 ||
          static_cast<uint32_t>(now - burst_t_) <= 10000) {
        if (burst_count_ < 250) ++burst_count_;
      } else {
        burst_count_ = 1;
      }
      burst_t_ = now;
      if (burst_count_ >= cfg_->alert_burst_count)
        return BarkClass::ALERT_BARK;
      // irregular, high-variance bursts = play
      if (w.energy_var > cfg_->play_energy_var) return BarkClass::PLAY;
      return BarkClass::ALERT_BARK;   // single sharp bark defaults to alert
    }

    // -- whine / whimper: continuous low-energy vocalization ------------------
    if (w.rms_db < cfg_->whine_max_db + 6.0f && w.duration_ms >= 250.0f)
      return BarkClass::DISTRESS;

    return BarkClass::BACKGROUND;
  }

  const KennelConfig* cfg_ = nullptr;
  BarkClass last_ = BarkClass::SILENCE;
  uint32_t  distress_start_ = 0;
  float    distress_s_ = 0.0f;
  bool     distress_alert_ = false;
  uint8_t  burst_count_ = 0;
  uint32_t burst_t_ = 0;
  uint32_t total_barks_ = 0;
};

}  // namespace kennel

#endif  // KENNEL_BARK_DETECTOR_H
