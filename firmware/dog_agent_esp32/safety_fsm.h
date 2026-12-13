// kennel/safety_fsm.h — the safety brainstem state machine.
// BOOT → SAFE ⇄ CAUTION ⇄ ALERT; LOST when the fence is escaped; EMERGENCY
// for panic / severe fall / critical vitals. Every transition is a pure
// function of the evaluated inputs plus the clock — no history beyond the
// hold timers, which is what makes this auditable and stable.
#ifndef KENNEL_SAFETY_FSM_H
#define KENNEL_SAFETY_FSM_H

#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

struct FsmInputs {
  bool   geofence_out     = false;
  bool   gps_stale        = false;
  bool   panic_latched    = false;    // cleared only by ack()
  bool   severe_fall      = false;    // consumed fall, severity SEVERE
  bool   moderate_fall    = false;
  bool   minor_fall       = false;
  bool   distress_bark    = false;    // ≥30 s sustained
  bool   hr_critical      = false;    // sustained critical
  bool   heat_critical    = false;    // sustained over-temp
  uint8_t concern_count   = 0;        // cautions: hr-high, temp-high, limp,
                                      // battery-low, gps-stale
};

class SafetyFsm {
 public:
  void setup(const KennelConfig& cfg, uint32_t now) {
    cfg_ = &cfg;
    state_ = SafetyState::BOOT;
    entered_ = now;
  }

  // returns the NEW state if a transition happened this tick, else the BOOT
  // sentinel (caller emits STATE_CHANGE only on a real change).
  SafetyState evaluate(const FsmInputs& in, uint32_t now) {
    SafetyState want = target(in, now);
    SafetyState report = SafetyState::BOOT;   // sentinel: nothing to report

    if (want != state_) {
      // hysteresis: escalations are instant, de-escalations must hold
      if (static_cast<uint8_t>(want) > static_cast<uint8_t>(state_)) {
        state_ = want;                        // escalate immediately
        pending_ = want;
      } else {
        if (want != pending_) { pending_ = want; pending_since_ = now; }
        if (now - pending_since_ >= hold_ms_) state_ = want;
      }
    } else {
      pending_ = state_;                      // target came back — cancel hold
      pending_since_ = now;
    }

    if (state_ != previous_reported_) {
      previous_reported_ = state_;
      entered_ = now;
      report = state_;
    }
    return report;
  }

  SafetyState state() const { return state_; }
  uint32_t    entered_ms() const { return entered_; }

  void force(SafetyState s, uint32_t now) {   // used by selftest/commands
    state_ = s; entered_ = now; previous_reported_ = s;
  }

 private:
  SafetyState target(const FsmInputs& in, uint32_t now) const {
    (void)now;
    // 1. EMERGENCY — latched inputs and critical vitals
    if (in.panic_latched || in.severe_fall || in.hr_critical ||
        in.heat_critical)
      return SafetyState::EMERGENCY;

    // 2. LOST — outside the fence (debounced upstream)
    if (in.geofence_out) return SafetyState::LOST;

    // 3. ALERT — moderate fall or sustained distress
    if (in.moderate_fall || in.distress_bark || in.concern_count >= 2)
      return SafetyState::ALERT;

    // 4. CAUTION — one open concern, or a minor fall
    if (in.minor_fall || in.concern_count >= 1) return SafetyState::CAUTION;

    return SafetyState::SAFE;
  }

  const KennelConfig* cfg_ = nullptr;
  SafetyState state_ = SafetyState::BOOT;
  SafetyState previous_reported_ = SafetyState::BOOT;
  SafetyState pending_ = SafetyState::BOOT;
  uint32_t entered_ = 0;
  uint32_t stable_since_ = 0;
  uint32_t pending_since_ = 0;
  static constexpr uint32_t hold_ms_ = 60000;   // 60 s de-escalation hysteresis
};

}  // namespace kennel

#endif  // KENNEL_SAFETY_FSM_H
