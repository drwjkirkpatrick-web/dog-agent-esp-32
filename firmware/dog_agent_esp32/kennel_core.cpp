// kennel/kennel_core.cpp — the wiring of the brainstem.
// Deterministic order every tick: latch inputs → evaluate FSM → run the
// escalation clock → stage power → refresh the snapshot. Nothing else.
#include "kennel_core.h"

namespace kennel {

void KennelCore::setup(const KennelConfig& cfg, uint32_t now) {
  cfg_ = cfg;
  geo_.setup(cfg_);
  fall_.setup(cfg_);
  gait_.setup(cfg_);
  dr_.setup(cfg_);
  bark_.setup(cfg_);
  vitals_.setup(cfg_, now);
  power_.setup(cfg_, now);
  batt_.setup(cfg_, 2000.0f);
  fsm_.setup(cfg_, now);
  esc_.setup(cfg_);
  events_.reset();

  // staged signal plan: SAFETY stage always runs, slower stages stretch
  // with rest. Phases stagger acquisitions so no two collide.
  {
    const uint32_t imu_p[kPowerModeCount]     = {20, 50, 100, 30000};
    const uint32_t gps_p[kPowerModeCount]     = {1000, 30000, 120000, 600000};
    const uint32_t vit_p[kPowerModeCount]     = {10000, 60000, 0, 0};
    const uint32_t mic_p[kPowerModeCount]      = {1000, 5000, 30000, 0};
    const uint32_t bat_p[kPowerModeCount]     = {10000, 30000, 60000, 600000};
    const uint32_t tel_p[kPowerModeCount]     = {
        cfg_.telemetry_period_ms[0], cfg_.telemetry_period_ms[1],
        cfg_.telemetry_period_ms[2], cfg_.telemetry_period_ms[3]};
    sched_.configure(Signal::IMU, imu_p, 0);
    sched_.configure(Signal::GPS, gps_p, 200);
    sched_.configure(Signal::VITALS, vit_p, 400);
    sched_.configure(Signal::MIC, mic_p, 600);
    sched_.configure(Signal::BATTERY, bat_p, 800);
    sched_.configure(Signal::TELEMETRY, tel_p, 1000);
    sched_.on_mode_change(now, power_.mode());
  }

  snap_ = Snapshot{};
  panic_latched_ = false;
  fall_latched_ = Severity::NONE;
  was_outside_ = was_low_ = was_crit_ = was_distress_ = was_limp_ = false;
  was_hr_crit_ = false;
  prev_steps_ = 0;
  last_spoof_emit_ = 0;
  last_heat_emit_ = 0;
  last_hb_ = 0;
  offline_overflow_ = false;
}

void KennelCore::restore_persist(const Persist& p, uint32_t now) {
  // caller has validated magic + crc
  snap_.seq = p.seq;
  gait_.restore_baseline(p.stride_ema);
  prev_steps_ = p.steps;
  fsm_.force(static_cast<SafetyState>(p.state), now);
  vitals_.restore_baseline(p.hr_baseline);
}

void KennelCore::make_persist(Persist& p) const {
  p.magic = kPersistMagic;
  p.seq = snap_.seq;
  p.state = static_cast<uint8_t>(fsm_.state());
  p.mode = static_cast<uint8_t>(power_.mode());
  p.stride_ema = gait_.stride_len_proxy();
  p.steps = gait_.steps();
  p.hr_baseline = vitals_.baseline_hr();
  p.crc = 0;
  p.crc = Telemetry::fletcher32(reinterpret_cast<const uint8_t*>(&p),
                                 sizeof(Persist) - sizeof(uint32_t));
}

// ------------------------------------------------------------------ feeds

void KennelCore::on_imu(const ImuSample& s) {
  fall_.on_imu(s);
  gait_.on_imu(s);
  dr_.on_imu(s);
  power_.on_imu(s);

  // propagate steps into dead reckoning
  uint32_t steps = gait_.steps();
  while (steps > prev_steps_) { dr_.on_step(); ++prev_steps_; }

  if (gait_.limping() && !was_limp_) {
    was_limp_ = true;
    emit(s.t_ms, EventType::GAIT_LIMP, 0, gait_.asymmetry());
  } else if (!gait_.limping() && was_limp_) {
    was_limp_ = false;
  }
}

void KennelCore::on_gps(const GpsFix& fix, uint32_t now) {
  bool accepted = geo_.on_fix(fix, now);
  if (!accepted) {
    // rate-limit the alarm, but the first rejection of a boot always fires
    if (last_spoof_emit_ == 0 || now - last_spoof_emit_ > 10000) {
      last_spoof_emit_ = now;
      emit(now, EventType::GPS_SPOOF_REJECT, 0, geo_.last_rejected_speed());
    }
    return;
  }
  if (geo_.has_fix() && fix.valid) dr_.on_fix(fix.lat, fix.lon);

  bool out = geo_.is_outside();
  if (out && !was_outside_) {
    emit(now, EventType::GEOFENCE_ESCAPE, 0, geo_.distance_out_m());
  } else if (!out && was_outside_) {
    emit(now, EventType::GEOFENCE_RETURN, 0, geo_.distance_out_m());
  }
  was_outside_ = out;
}

void KennelCore::on_vitals(const VitalSample& v, uint32_t now) {
  bool at_rest = power_.mode() >= PowerMode::REST;
  vitals_.on_vitals(v, at_rest, now);
  if (vitals_.heat_critical_sustained(now, 30000) &&
      (last_heat_emit_ == 0 || now - last_heat_emit_ > 60000)) {
    last_heat_emit_ = now;
    emit(now, EventType::HEAT_STRESS, 1, vitals_.temp());
  }
}

void KennelCore::on_mic(const MicWindow& w) {
  bark_.on_window(w);
  if (bark_.distress_alert() && !was_distress_) {
    was_distress_ = true;
    emit(w.t_ms, EventType::DISTRESS_BARK, 0, bark_.distress_seconds());
  } else if (!bark_.distress_alert() && was_distress_) {
    was_distress_ = false;      // recovered — FSM de-escalates on its own
  }
}

void KennelCore::on_battery(const BatterySample& b, uint32_t now) {
  batt_.on_sample(b, power_.mode(), now);
  bool low = batt_.low(), crit = batt_.critical();
  if (low && !was_low_)  emit(now, EventType::BATTERY_LOW, 0, batt_.percent());
  if (crit && !was_crit_) emit(now, EventType::BATTERY_CRITICAL, 0, batt_.percent());
  was_low_ = low; was_crit_ = crit;
}

void KennelCore::on_panic_raw(bool pressed, uint32_t now) {
  if (pressed && !panic_pin_) {          // rising edge with 3-tick debounce
    if (panic_edge_t_ == 0) panic_edge_t_ = now;
    if (now - panic_edge_t_ >= 30) {
      panic_pin_ = true;
      panic_latched_ = true;
      emit(now, EventType::PANIC_PRESSED, 0, 0);
    }
  } else if (!pressed) {
    panic_pin_ = false;
    panic_edge_t_ = 0;
  }
}

void KennelCore::test_fall(uint32_t now) {
  fall_latched_ = Severity::SEVERE;      // drill path: same as a real severe fall
  emit(now, EventType::FALL_DETECTED, static_cast<uint16_t>(Severity::SEVERE),
       4.6f);
}

void KennelCore::ack(uint32_t now) {
  if (panic_latched_ || fall_latched_ != Severity::NONE || esc_.active()) {
    esc_.ack(now);
    emit(now, EventType::ESCALATION_ACK, esc_.level(), 0);
  }
  panic_latched_ = false;
  fall_latched_ = Severity::NONE;
}

// ------------------------------------------------------------------ tick

void KennelCore::tick(uint32_t now) {
  // 1. fold confirmed falls into the latch (until ack)
  if (fall_.confirmed()) {
    Severity sev = fall_.severity();
    emit(now, EventType::FALL_DETECTED, static_cast<uint16_t>(sev),
         fall_.peak_g());
    if (sev > fall_latched_) fall_latched_ = sev;
    fall_.consume();
  }

  // 2. assemble FSM inputs
  FsmInputs in;
  in.panic_latched  = panic_latched_;
  in.severe_fall    = (fall_latched_ >= Severity::SEVERE);
  in.moderate_fall  = (fall_latched_ == Severity::MODERATE);
  in.minor_fall     = (fall_latched_ == Severity::MINOR);
  in.distress_bark  = bark_.distress_alert();
  in.geofence_out   = geo_.is_outside();
  in.gps_stale      = geo_.is_stale() && power_.mode() == PowerMode::ACTIVE;
  in.hr_critical    = vitals_.hr_critical_sustained(now, 30000);
  in.heat_critical  = vitals_.heat_critical_sustained(now, 30000);

  uint8_t concerns = 0;
  if (vitals_.hr_high_sustained(now, 60000)) ++concerns;
  if (vitals_.temp_high()) ++concerns;
  if (gait_.limping()) ++concerns;
  if (batt_.low()) ++concerns;
  if (in.gps_stale) ++concerns;
  in.concern_count = concerns;

  // 3. evaluate + report transitions
  SafetyState s = fsm_.evaluate(in, now);
  if (s != SafetyState::BOOT) {
    emit(now, EventType::STATE_CHANGE, static_cast<uint16_t>(snap_.state),
         static_cast<float>(static_cast<uint8_t>(s)));
  }

  // 3b. heart-rate alarm (edge + 30 s sustain, already folded into `in`)
  if (in.hr_critical && !was_hr_crit_) {
    was_hr_crit_ = true;
    emit(now, EventType::HR_ALERT,
         vitals_.hr() < cfg_.hr_critical_low_bpm ? 0 : 1, vitals_.hr());
  } else if (!in.hr_critical && was_hr_crit_) {
    was_hr_crit_ = false;
  }

  // 4. escalation ladder: LOST and EMERGENCY both start it
  bool urgent = (fsm_.state() == SafetyState::EMERGENCY ||
                 fsm_.state() == SafetyState::LOST);
  if (urgent) {
    uint16_t reason = (fsm_.state() == SafetyState::EMERGENCY)
                         ? static_cast<uint16_t>(EventType::PANIC_PRESSED)
                         : static_cast<uint16_t>(EventType::GEOFENCE_ESCAPE);
    esc_.begin(now, reason);
  }
  uint16_t esc_ev = esc_.tick(now);
  if (esc_ev) {
    emit(now, static_cast<EventType>(esc_ev), esc_.level(), esc_.reason());
  }

  // 5. power staging (alerts force ACTIVE; battery-critical drops to DEEP)
  bool alert_active = fsm_.state() >= SafetyState::ALERT;
  if (power_.tick(now, alert_active, batt_.critical())) {
    emit(now, EventType::POWER_MODE, static_cast<uint16_t>(snap_.mode),
         static_cast<float>(static_cast<uint8_t>(power_.mode())));
    sched_.on_mode_change(now, power_.mode());
  }

  // 6. snapshot refresh
  update_snapshot(now);
  last_hb_ = now;
}

void KennelCore::update_snapshot(uint32_t now) {
  snap_.t_ms = now;
  snap_.state = static_cast<uint8_t>(fsm_.state());
  snap_.mode = static_cast<uint8_t>(power_.mode());
  snap_.steps = gait_.steps();
  snap_.cadence = gait_.cadence_spm();
  snap_.asym = gait_.asymmetry();
  snap_.stride_drop = gait_.stride_drop_frac();
  snap_.activity_var = power_.activity_variance();
  snap_.bark_class = static_cast<uint8_t>(bark_.classification());
  snap_.distress_s = bark_.distress_seconds();
  snap_.esc_level = esc_.active() ? esc_.level() : 0;
  snap_.batt_pct = batt_.percent();
  snap_.batt_v = batt_.voltage();
  snap_.chg = batt_.charging() ? 1 : 0;
  snap_.hours_left = batt_.hours_left();
  snap_.hr = vitals_.hr();
  snap_.temp = vitals_.temp();
  snap_.hum = vitals_.humidity();
  snap_.dr_conf = dr_.confidence();

  const GpsFix& f = geo_.last_fix();
  if (geo_.has_fix() && f.valid) {
    snap_.fix = 1;
    snap_.lat = f.lat; snap_.lon = f.lon;
    snap_.sats = f.satellites; snap_.hdop = f.hdop;
  } else {
    double lat, lon;
    if (dr_.estimate(lat, lon)) {
      snap_.fix = 2; snap_.lat = lat; snap_.lon = lon;
    } else {
      snap_.fix = 0;
    }
    snap_.sats = 0;
  }
  snap_.dist_out_m = geo_.distance_out_m();
}

}  // namespace kennel
