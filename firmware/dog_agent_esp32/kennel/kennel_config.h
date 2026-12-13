// kennel/kennel_config.h — every threshold in one place.
// Constants ported from the Raspberry Pi dog-agent v5.0 (fall_detection,
// gait_analyzer, bark_classifier, emergency_contact, power_manager,
// battery_monitor) so both agents judge the same dog the same way.
#ifndef KENNEL_CONFIG_H
#define KENNEL_CONFIG_H

#include <string.h>

#include "kennel_types.h"

namespace kennel {

struct Zone {  // circular safe zone (the Pi geofence uses the same shape)
  char   name[16];
  double lat, lon;      // degrees
  float  radius_m;
  bool   enabled;
};

struct KennelConfig {
  // ---- identity ------------------------------------------------------------
  char dog_id[12];       // short id, packed into BLE beacon
  char dog_name[24];

  // ---- vitals (dog profile; defaults = medium athletic dog) ----------------
  float resting_hr_bpm       = 70.0f;   // breed-adjustable
  float hr_alert_high_bpm   = 160.0f;   // sustained while resting → caution
  float hr_critical_high_bpm = 200.0f;  // emergency
  float hr_critical_low_bpm  = 45.0f;   // emergency
  float temp_alert_c         = 39.2f;   // upper safe body temp
  float temp_critical_c      = 40.5f;   // heat-stroke territory
  float temp_alert_low_c     = 37.0f;
  float heat_humidity_pct    = 85.0f;   // ambient humidity raises heat risk

  // ---- fall detection (from Pi fall_detection.py) --------------------------
  float  impact_threshold_g    = 3.0f;   // |a| spike that arms confirmation
  float  severe_impact_g       = 4.5f;   // 1.5x — instant SEVERE on confirm
  float  play_variance_g2      = 2.0f;   // pre-impact variance → play, suppress
  float  upside_down_deg       = 60.0f;  // |pitch| or |roll| beyond → worse
  uint32_t confirm_window_ms   = 20000;  // how long we watch after impact
  uint32_t immobile_confirm_ms = 8000;   // stillness duration that confirms
  float  immobile_variance_g2  = 0.05f;   // "still" = accel variance below this

  // ---- geofence -------------------------------------------------------------
  Zone   home;                       // home.center + radius
  uint8_t escape_debounce_samples    = 3;    // consecutive outside fixes
  float  max_speed_mps              = 30.0f; // 108 km/h — impossible for a dog;
                                             // faster implied motion = rejected fix
  uint32_t gps_stale_after_ms       = 180000; // 3 min without fix = degraded

  // ---- bark (from Pi bark_classifier.py classes + rules) --------------------
  float  bark_min_db          = 62.0f;  // window energy floor
  float  bark_min_ms          = 60.0f;  // shortest true bark
  float  bark_max_ms          = 800.0f;
  float  distress_sustain_s   = 30.0f;  // Pi: distress >30 s triggers alert
  float  whine_max_db         = 62.0f;  // low-energy vocalization band
  float  howl_min_ms          = 1500.0f;
  uint8_t alert_burst_count   = 3;      // rhythmic bursts in 10 s → alert bark
  float  play_energy_var      = 6.0f;   // high sub-frame variance → play

  // ---- gait (from Pi gait_analyzer.py) ---------------------------------------
  float  step_threshold_g     = 1.15f;  // vertical spike over gravity
  uint16_t step_min_gap_ms    = 150;
  float  asymmetry_threshold  = 0.20f;  // 20% side-to-side difference
  float  cv_threshold         = 0.25f;  // irregular rhythm
  float  stride_drop_frac     = 0.20f;  // 20% reduction vs baseline
  float  baseline_change_frac = 0.15f;
  uint8_t limp_window_steps   = 32;     // sustained asymmetry over N steps
  uint32_t limp_sustain_ms    = 60000;

  // ---- escalation (from Pi emergency_contact.py) ------------------------------
  uint32_t stage_timeout_ms   = 900000; // 15 min per level, exactly as the Pi
  uint32_t renotify_ms        = 600000; // re-ping same level every 10 min
  uint8_t  escalation_levels  = 3;      // primary → secondary → emergency

  // ---- power staging (from Pi power_manager.py) -------------------------------
  float    activity_var_threshold = 0.3f;  // m/s^2 variance = "moving"
  uint32_t idle_after_ms         = 300000; // 5 min still → IDLE
  uint32_t rest_after_ms         = 1200000;// 20 min still → REST
  uint16_t night_start_hour      = 22;     // accelerates IDLE→REST
  uint16_t night_end_hour        = 6;
  float    battery_low_pct        = 20.0f;
  float    battery_critical_pct   = 10.0f;

  // ---- telemetry ----------------------------------------------------------------
  uint32_t telemetry_period_ms[kPowerModeCount] = {
    10000,  // ACTIVE: every 10 s
    30000,  // IDLE:   30 s
    120000, // REST:   2 min
    600000, // DEEP:   10 min
  };
};

// Default config: keeps the in-class initializer defaults above intact
// (no memset — the defaults ARE the known-good configuration). Only identity
// and the home zone are set here; provisioning overrides the rest.
inline void config_default(KennelConfig& c) {
  strncpy(c.dog_id, "dga-0001", sizeof(c.dog_id) - 1);
  strncpy(c.dog_name, "Good Dog", sizeof(c.dog_name) - 1);
  strncpy(c.home.name, "home", sizeof(c.home.name) - 1);
  c.home.lat = 44.9429; c.home.lon = -123.0351; c.home.radius_m = 150.0f;
  c.home.enabled = true;
}

}  // namespace kennel

#endif  // KENNEL_CONFIG_H
