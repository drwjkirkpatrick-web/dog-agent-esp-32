// kennel/heartbeat.h — task heartbeat registry.
// The hardware watchdog is fed ONLY when every registered producer task has
// checked in recently. A hung sensor or comms task therefore halts the whole
// system into reset instead of silently freezing the dog's guardian.
#ifndef KENNEL_HEARTBEAT_H
#define KENNEL_HEARTBEAT_H

#include "kennel_types.h"

namespace kennel {

class HeartbeatRegistry {
 public:
  static constexpr uint8_t kMaxTasks = 4;

  uint8_t register_task(const char* name) {
    if (count_ >= kMaxTasks) return kMaxTasks;
    uint8_t id = count_++;
    names_[id] = name;
    last_[id] = 0;
    return id;
  }

  void beat(uint8_t id, uint32_t now) { if (id < count_) last_[id] = now; }

  // true if every task has beaten within `window_ms` of `now`
  bool all_fresh(uint32_t now, uint32_t window_ms) const {
    for (uint8_t i = 0; i < count_; ++i) {
      uint32_t dt = now - last_[i];               // wraps correctly
      if (dt > window_ms) return false;
    }
    return count_ > 0;
  }

  const char* name(uint8_t id) const { return id < count_ ? names_[id] : "?"; }
  uint8_t count() const { return count_; }

 private:
  const char* names_[kMaxTasks];
  uint32_t    last_[kMaxTasks];
  uint8_t     count_ = 0;
};

}  // namespace kennel

#endif  // KENNEL_HEARTBEAT_H
