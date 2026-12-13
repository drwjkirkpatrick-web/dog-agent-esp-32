// kennel/selftest.h — the built-in kennel drills.
// The SAME synthetic-dog scenarios run on the host (unit tests, CI) and on
// the device (hold the panic button while powering on → results over serial).
// If a collar fails a drill on your desk, it was never going to save your
// dog in the field.
#ifndef KENNEL_SELFTEST_H
#define KENNEL_SELFTEST_H

#include "kennel_core.h"

namespace kennel {

class SelfTestRunner {
 public:
  typedef void (*LineSink)(void* ctx, const char* line);

  struct Result {
    uint8_t passed = 0;
    uint8_t failed = 0;
  };

  // Runs every drill; each prints one line via `sink`.
  Result run(LineSink sink, void* ctx);

 private:
  KennelConfig cfg_;
  KennelCore core_;

  void   reset(uint32_t t0);
  void   out(LineSink sink, void* ctx, const char* fmt, ...);
  bool   check(LineSink sink, void* ctx, const char* name, bool ok,
               const char* detail_fmt, ...);

  // synthetic feeds (deterministic — same dog every time)
  void   feed_walk(uint32_t t0, uint32_t dur_ms, uint32_t period_ms = 300,
                   float peak_g = 3.0f, uint32_t spike_ms = 40);
  void   feed_still(uint32_t t0, uint32_t dur_ms);
  void   feed_limp_walk(uint32_t t0, uint32_t dur_ms);
  void   feed_impact(uint32_t t0, float peak_g = 6.0f, uint32_t spike_ms = 100);
  void   feed_gps_path(uint32_t t0, float d0_m, float d1_m, uint32_t dur_ms,
                       uint32_t interval_ms = 1000);
  void   feed_whine(uint32_t t0, uint32_t windows);
  void   feed_bark_bursts(uint32_t t0, uint32_t count);
  void   feed_vitals(uint32_t t0, uint32_t dur_ms, float hr, float temp,
                     uint32_t interval_ms = 5000);
  void   feed_battery(uint32_t t, float voltage, bool charging = false);
  void   tick_for(uint32_t t0, uint32_t dur_ms, uint32_t step_ms = 1000);
  void   tick_fast(uint32_t t0, uint32_t dur_ms, uint32_t step_ms = 100);

  uint8_t drain(Event* ev, uint8_t max);
  bool    saw_event(const Event* ev, uint8_t n, EventType t, uint8_t* idx = nullptr);
  uint8_t count_events(const Event* ev, uint8_t n, EventType t);
};

}  // namespace kennel

#endif  // KENNEL_SELFTEST_H
