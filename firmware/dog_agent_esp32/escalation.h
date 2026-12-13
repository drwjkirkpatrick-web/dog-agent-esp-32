// kennel/escalation.h — the 3-stage contact ladder.
// Exactly the Pi dog-agent emergency_contact.py contract: primary contact →
// 15 min without acknowledgement → secondary → 15 min → emergency contact.
// The ESP32 emits ESCALATION_STAGE events; who to actually notify lives in
// the companion (Pi / Hermes) — the collar only runs the clock.
#ifndef KENNEL_ESCALATION_H
#define KENNEL_ESCALATION_H

#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

class EscalationLadder {
 public:
  void setup(const KennelConfig& cfg) {
    cfg_ = &cfg;
    active_ = notify_pending_ = acked_ = false;
    level_ = 0;
    reason_ = 0;
    began_ = stage_start_ = last_notify_ = last_ack_t_ = 0;
  }

  void begin(uint32_t now, uint16_t reason) {
    if (active_) {
      reason_ = reason;        // ladder owns advancement; never restart mid-run
      return;
    }
    active_ = true;
    level_ = 1;
    reason_ = reason;
    began_ = now;
    stage_start_ = now;
    last_notify_ = now;
    notify_pending_ = true;     // emit the stage-1 notification on next tick
  }

  // returns 0 or an event type that should be emitted this tick:
  // ESCALATION_STAGE (new level or re-notify) / 0
  uint16_t tick(uint32_t now) {
    if (!active_) return 0;
    if (notify_pending_) {
      notify_pending_ = false;
      last_notify_ = now;
      return static_cast<uint16_t>(EventType::ESCALATION_STAGE);
    }
    uint32_t in_stage = now - stage_start_;
    if (in_stage >= cfg_->stage_timeout_ms &&
        level_ < cfg_->escalation_levels) {
      ++level_;
      stage_start_ = now;
      last_notify_ = now;
      return static_cast<uint16_t>(EventType::ESCALATION_STAGE);
    }
    if (now - last_notify_ >= cfg_->renotify_ms) {
      last_notify_ = now;
      return static_cast<uint16_t>(EventType::ESCALATION_STAGE);  // re-ping
    }
    return 0;
  }

  void ack(uint32_t now) {
    if (active_) {
      acked_ = true;         // caller emits ESCALATION_ACK
    }
    active_ = false;
    level_ = 0;
    last_ack_t_ = now;
  }

  bool     active() const { return active_; }
  uint8_t  level() const { return level_; }
  uint16_t reason() const { return reason_; }
  uint32_t began_ms() const { return began_; }
  uint32_t stage_deadline_ms() const { return stage_start_ + cfg_->stage_timeout_ms; }

 private:
  const KennelConfig* cfg_ = nullptr;
  bool     active_ = false;
  bool     notify_pending_ = false;
  bool     acked_ = false;
  uint8_t  level_ = 0;
  uint16_t reason_ = 0;
  uint32_t began_ = 0, stage_start_ = 0, last_notify_ = 0, last_ack_t_ = 0;
};

}  // namespace kennel

#endif  // KENNEL_ESCALATION_H
