// kennel/kennel_core.h — the facade the device talks to.
// One object, one tick(), a handful of feeders. The device layer (Arduino)
// only: (1) asks the scheduler which signals are due, (2) acquires them,
// (3) feeds the samples in, (4) drains events and telemetry frames out.
// Every safety judgment lives in here, testable on a laptop.
#ifndef KENNEL_CORE_H
#define KENNEL_CORE_H

#include "bark_detector.h"
#include "battery_model.h"
#include "dead_reckoning.h"
#include "escalation.h"
#include "fall_detector.h"
#include "gait_analyzer.h"
#include "geofence.h"
#include "heartbeat.h"
#include "kennel_config.h"
#include "kennel_types.h"
#include "power_manager.h"
#include "ring_buffer.h"
#include "safety_fsm.h"
#include "scheduler.h"
#include "telemetry.h"
#include "vitals.h"

namespace kennel {

class KennelCore {
 public:
  static constexpr size_t kEventRing = 128;
  static constexpr size_t kOfflineFrames = 8;

  // 32-byte persistent blob — the device mirrors this into NVS on every
  // meaningful change and restores it after brownout/reset.
  struct Persist {
    uint32_t magic;        // 'DGAE'
    uint32_t seq;
    uint8_t  state;
    uint8_t  mode;
    float    stride_ema;    // learned gait baseline
    uint32_t steps;
    float    hr_baseline;
    uint32_t crc;           // fletcher32 over the preceding bytes
  };
  static constexpr uint32_t kPersistMagic = 0x44474145u;  // "DGAE"

  void setup(const KennelConfig& cfg, uint32_t now);
  void restore_persist(const Persist& p, uint32_t now);
  void make_persist(Persist& p) const;

  // ---- main clock: call at 10 Hz or faster ---------------------------------
  void tick(uint32_t now);

  // ---- feeds ----------------------------------------------------------------
  void on_imu(const ImuSample& s);
  void on_gps(const GpsFix& fix, uint32_t now);
  void on_vitals(const VitalSample& v, uint32_t now);
  void on_mic(const MicWindow& w);
  void on_battery(const BatterySample& b, uint32_t now);
  void on_panic_raw(bool pressed, uint32_t now);   // raw pin state, debounced here

  // ---- control ---------------------------------------------------------------
  void ack(uint32_t now);               // owner acknowledgment (clears latches)
  void test_fall(uint32_t now);         // synthetic emergency drill
  void set_rssi(int8_t rssi) { snap_.rssi = rssi; }

  // ---- outputs ----------------------------------------------------------------
  bool pop_event(Event& ev) { return events_.pop(ev); }
  const Snapshot& snapshot() const { return snap_; }
  const KennelConfig& config() const { return cfg_; }
  SignalScheduler& scheduler() { return sched_; }
  SafetyState state() const { return fsm_.state(); }
  PowerMode   power_mode() const { return power_.mode(); }
  void frame_sent() { ++snap_.seq; }   // device calls after shipping a frame

  // module accessors (tests + device status lines)
  const Geofence&      geo() const { return geo_; }
  const FallDetector&  fall() const { return fall_; }
  const GaitAnalyzer&  gait() const { return gait_; }
  const BarkDetector&  bark() const { return bark_; }
  const Vitals&        vitals() const { return vitals_; }
  const BatteryModel&  battery() const { return batt_; }
  const EscalationLadder& escalation() const { return esc_; }

  bool panic_latched() const { return panic_latched_; }
  bool offline_overflow() const { return offline_overflow_; }

 private:
  void emit(uint32_t now, EventType t, uint16_t code, float value) {
    Event e{now, static_cast<uint16_t>(t), code, value};
    events_.push(e);
  }
  void update_snapshot(uint32_t now);

  KennelConfig   cfg_;
  SignalScheduler sched_;
  Geofence       geo_;
  FallDetector   fall_;
  GaitAnalyzer   gait_;
  DeadReckoning  dr_;
  BarkDetector   bark_;
  Vitals         vitals_;
  PowerManager   power_;
  BatteryModel   batt_;
  SafetyFsm      fsm_;
  EscalationLadder esc_;

  RingBuffer<Event, kEventRing> events_;

  // latched inputs to the FSM (cleared by ack)
  bool     panic_latched_ = false;
  bool     panic_pin_ = false;
  uint32_t panic_edge_t_ = 0;
  Severity fall_latched_ = Severity::NONE;

  // one-shot / edge tracking
  bool     was_outside_ = false;
  bool     was_low_ = false, was_crit_ = false;
  bool     was_distress_ = false, was_limp_ = false;
  bool     was_hr_crit_ = false;
  uint32_t prev_steps_ = 0;
  uint32_t last_spoof_emit_ = 0;
  uint32_t last_heat_emit_ = 0;
  uint32_t last_hb_ = 0;

  Snapshot snap_;
  bool     offline_overflow_ = false;
};

}  // namespace kennel

#endif  // KENNEL_CORE_H
