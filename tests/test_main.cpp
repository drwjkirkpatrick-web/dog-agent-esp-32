// tests/test_main.cpp — host unit tests for the Kennel Core.
// The stable-core contract: pure functions, known vectors, exact counts.
// Plus the full 14-drill SelfTestRunner as the system-level gate.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "battery_model.h"
#include "geofence.h"
#include "heartbeat.h"
#include "kalman1d.h"
#include "kennel_core.h"
#include "ring_buffer.h"
#include "scheduler.h"
#include "selftest.h"
#include "telemetry.h"

using namespace kennel;

static int g_pass = 0, g_fail = 0;
#define EXPECT(cond)                                                        \
  do {                                                                      \
    if (cond) { ++g_pass; } else {                                          \
      ++g_fail;                                                             \
      printf("  FAIL line %d: %s\n", __LINE__, #cond);                      \
    }                                                                       \
  } while (0)

static void test_ring_buffer() {
  printf("ring_buffer\n");
  RingBuffer<int, 8> r;
  EXPECT(r.empty());
  int v = 0;
  EXPECT(!r.pop(v));
  for (int i = 0; i < 7; ++i) EXPECT(r.push(i));   // capacity 7
  EXPECT(!r.push(99));                             // full → drop, no block
  EXPECT(r.size() == 7);
  for (int i = 0; i < 7; ++i) {
    EXPECT(r.pop(v));
    EXPECT(v == i);
  }
  EXPECT(r.empty());
  // wrap-around integrity
  for (int i = 0; i < 100; ++i) {
    EXPECT(r.push(i));
    EXPECT(r.pop(v));
    EXPECT(v == i);
  }
}

static void test_kalman() {
  printf("kalman1d\n");
  Kalman1D k;
  k.init(70.0f, 25.0f);
  for (int i = 0; i < 50; ++i) k.update(100.0f, 10.0f);
  EXPECT(k.value() > 95.0f && k.value() < 105.0f);
  Kalman1D j;
  j.init(50.0f, 1.0f);
  j.update(200.0f, 1000.0f);   // huge measurement noise → barely moves
  EXPECT(j.value() < 55.0f);
}

static void test_fletcher() {
  printf("fletcher32 known vectors\n");
  EXPECT(Telemetry::fletcher32((const uint8_t*)"abcde", 5) == 0xF04FC729u);
  EXPECT(Telemetry::fletcher32((const uint8_t*)"abcdef", 6) == 0x56502D2Au);
  EXPECT(Telemetry::fletcher32((const uint8_t*)"", 0) == 0xFFFFFFFFu);
}

static void test_haversine() {
  printf("geofence haversine\n");
  float d = Geofence::haversine_m(0, 0, 0, 1);      // 1° at the equator
  EXPECT(fabsf(d - 111195.0f) < 150.0f);
  EXPECT(Geofence::haversine_m(44.5, -123.0, 44.5, -123.0) < 0.001f);
  // Portland OR → Salem OR ≈ 68 km, order-of-magnitude sanity
  float pdx = Geofence::haversine_m(45.5231, -122.6765, 44.9429, -123.0351);
  EXPECT(pdx > 50000.0f && pdx < 80000.0f);
}

static void test_ocv_curve() {
  printf("battery OCV curve\n");
  EXPECT(BatteryModel::ocv_to_percent(4.2f) == 100.0f);
  EXPECT(BatteryModel::ocv_to_percent(3.3f) == 0.0f);
  EXPECT(BatteryModel::ocv_to_percent(3.7f) > 25.0f && BatteryModel::ocv_to_percent(3.7f) < 33.0f);
  EXPECT(BatteryModel::ocv_to_percent(4.5f) == 100.0f);   // clamped
  EXPECT(BatteryModel::ocv_to_percent(2.0f) == 0.0f);     // clamped
}

static void test_scheduler_phases() {
  printf("scheduler phasing\n");
  SignalScheduler s;
  const uint32_t p[4] = {1000, 2000, 0, 30000};
  s.configure(Signal::GPS, p, 250);
  s.on_mode_change(10000, PowerMode::ACTIVE);
  uint32_t first = 0;
  for (uint32_t t = 10000; t < 13000; t += 10) {
    if (s.due_mask(t) & (1u << static_cast<uint8_t>(Signal::GPS))) {
      first = t;
      break;
    }
  }
  EXPECT(first == 10250);   // base + phase: 10000 + 250
  // REST mode disables GPS (period 0)
  s.on_mode_change(20000, PowerMode::REST);
  bool any = false;
  for (uint32_t t = 20000; t < 30000; t += 10)
    if (s.due_mask(t) & (1u << static_cast<uint8_t>(Signal::GPS))) any = true;
  EXPECT(!any);
}

static void test_heartbeat() {
  printf("heartbeat registry\n");
  HeartbeatRegistry hb;
  uint8_t a = hb.register_task("core");
  uint8_t b = hb.register_task("sensors");
  hb.beat(a, 1000);
  EXPECT(!hb.all_fresh(1000, 500));          // sensors never beat
  hb.beat(b, 1200);
  EXPECT(hb.all_fresh(1300, 500));
  EXPECT(!hb.all_fresh(2000, 500));          // both went stale
}

static void test_fsm_priority() {
  printf("fsm priority order\n");
  KennelConfig cfg;
  config_default(cfg);
  SafetyFsm fsm;
  fsm.setup(cfg, 1000);
  FsmInputs in;
  in.geofence_out = true;
  in.panic_latched = true;                   // panic beats lost
  SafetyState s = fsm.evaluate(in, 1100);
  EXPECT(s == SafetyState::EMERGENCY);
  in.panic_latched = false;
  // EMERGENCY → LOST is a de-escalation: held 60 s before dropping
  s = fsm.evaluate(in, 1200);
  EXPECT(s == SafetyState::BOOT);           // sentinel: no report yet
  EXPECT(fsm.state() == SafetyState::EMERGENCY);
  for (uint32_t t = 1300; t <= 62000; t += 100) fsm.evaluate(in, t);
  EXPECT(fsm.state() == SafetyState::LOST);
}

static void test_config_defaults() {
  printf("config defaults intact\n");
  KennelConfig c;
  config_default(c);
  EXPECT(strcmp(c.dog_id, "dga-0001") == 0);
  EXPECT(c.impact_threshold_g == 3.0f);      // Pi fall_detection threshold
  EXPECT(c.stage_timeout_ms == 900000);      // Pi: 15-minute escalation
  EXPECT(c.asymmetry_threshold == 0.20f);    // Pi gait_analyzer threshold
  EXPECT(c.distress_sustain_s == 30.0f);     // Pi bark_classifier rule
  EXPECT(c.home.radius_m == 150.0f);
}

static void test_telemetry_shape() {
  printf("telemetry frame shape\n");
  KennelConfig cfg;
  config_default(cfg);
  Snapshot s;
  s.seq = 7; s.t_ms = 123456; s.state = 3; s.mode = 1;
  s.lat = 44.9429; s.lon = -123.0351; s.hr = 84; s.batt_pct = 77.5f;
  char buf[512];
  size_t n = Telemetry::compose_json(buf, sizeof(buf), cfg, s, nullptr, 0);
  EXPECT(n > 100 && n < 512);
  EXPECT(strstr(buf, "\"st\":\"alert\"") != nullptr);
  EXPECT(strstr(buf, "\"pw\":\"idle\"") != nullptr);
  EXPECT(strstr(buf, "\"crc\":") != nullptr);
  EXPECT(buf[n - 1] == '}' && buf[n] == '\0');
}

static void host_sink(void*, const char* line) { printf("  %s\n", line); }

int main() {
  printf("kennel core unit tests\n");
  test_ring_buffer();
  test_kalman();
  test_fletcher();
  test_haversine();
  test_ocv_curve();
  test_scheduler_phases();
  test_heartbeat();
  test_fsm_priority();
  test_config_defaults();
  test_telemetry_shape();

  printf("\nselftest drills\n");
  SelfTestRunner st;
  SelfTestRunner::Result r = st.run(host_sink, nullptr);

  printf("\nunit: %d passed, %d failed | drills: %d passed, %d failed\n",
         g_pass, g_fail, r.passed, r.failed);
  return (g_fail == 0 && r.failed == 0) ? 0 : 1;
}
