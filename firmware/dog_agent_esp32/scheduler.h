// kennel/scheduler.h — staged signal cycling.
// Each signal source (IMU, GPS, vitals, mic, battery, telemetry) runs on its
// own duty cycle, and the cycle changes with the power mode. This is the
// ESP32 answer to "we can only run a core part with cycled or staged signals":
// the sensors are never all on at once; they take turns, SAFETY-stage signals
// always run, lower stages stretch out as the dog rests.
#ifndef KENNEL_SCHEDULER_H
#define KENNEL_SCHEDULER_H

#include "kennel_types.h"

namespace kennel {

enum class Signal : uint8_t {
  IMU = 0,      // stage 0 — safety: falls, gait, steps, activity
  GPS = 1,      // stage 1 — tracking
  VITALS = 2,   // stage 2 — health (HR burst + temp)
  MIC = 3,      // stage 2 — bark
  BATTERY = 4,  // stage 3 — housekeeping
  TELEMETRY = 5,// stage 3 — comms
  COUNT
};
constexpr uint8_t kSignalCount = static_cast<uint8_t>(Signal::COUNT);

class SignalScheduler {
 public:
  void configure(Signal s, const uint32_t period_ms[kPowerModeCount],
                 uint16_t phase_ms) {
    uint8_t i = static_cast<uint8_t>(s);
    for (uint8_t m = 0; m < kPowerModeCount; ++m) periods_[i][m] = period_ms[m];
    phase_[i] = phase_ms;
    base_[i] = 0;                 // armed; first due() call sets the epoch
  }

  // Rebase after a mode change so nothing burst-fires all the missed slots
  // from the previous (faster) mode.
  void on_mode_change(uint32_t now, PowerMode mode) {
    for (uint8_t i = 0; i < kSignalCount; ++i) base_[i] = now + phase_[i];
    mode_ = mode;
  }

  // Bitmask of signals due at `now` (call at 10 Hz or faster).
  uint8_t due_mask(uint32_t now) {
    uint8_t mask = 0;
    for (uint8_t i = 0; i < kSignalCount; ++i) {
      if (periods_[i][static_cast<uint8_t>(mode_)] == 0) continue;  // disabled
      if (base_[i] == 0) { base_[i] = now + phase_[i]; continue; }
      if (static_cast<int32_t>(now - base_[i]) >= 0) {
        mask |= (1u << i);
        // advance to the next slot (skip missed slots without burst-acquiring)
        uint32_t p = periods_[i][static_cast<uint8_t>(mode_)];
        base_[i] += p;
        if (static_cast<int32_t>(now - base_[i]) >= 0) base_[i] = now + p;
      }
    }
    return mask;
  }

  uint16_t period_of(Signal s, PowerMode m) const {
    return static_cast<uint16_t>(periods_[static_cast<uint8_t>(s)][static_cast<uint8_t>(m)]);
  }

 private:
  uint32_t periods_[kSignalCount][kPowerModeCount];
  uint16_t phase_[kSignalCount];
  uint32_t base_[kSignalCount];
  PowerMode mode_ = PowerMode::ACTIVE;
};

}  // namespace kennel

#endif  // KENNEL_SCHEDULER_H
