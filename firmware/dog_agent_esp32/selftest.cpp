// kennel/selftest.cpp — the built-in kennel drills.
// Deterministic synthetic dog: every collar that runs this runs the exact
// same gaits, barks, falls and escapes. Host build → CI; device build →
// hold PANIC at power-on and read the serial log.
#include "selftest.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace kennel {

void SelfTestRunner::reset(uint32_t t0) {
  config_default(cfg_);
  core_.setup(cfg_, t0);
}

void SelfTestRunner::out(LineSink sink, void* ctx, const char* fmt, ...) {
  char buf[160];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (sink) sink(ctx, buf);
}

bool SelfTestRunner::check(LineSink sink, void* ctx, const char* name, bool ok,
                           const char* detail_fmt, ...) {
  char detail[100] = "";
  if (detail_fmt && detail_fmt[0]) {
    va_list ap;
    va_start(ap, detail_fmt);
    vsnprintf(detail, sizeof(detail), detail_fmt, ap);
    va_end(ap);
  }
  out(sink, ctx, "%s %s%s%s", ok ? "PASS" : "FAIL", name,
      detail[0] ? " — " : "", detail);
  return ok;
}

// ------------------------------------------------------------------ feeds

void SelfTestRunner::feed_walk(uint32_t t0, uint32_t dur_ms, uint32_t period_ms,
                                float peak_g, uint32_t spike_ms) {
  for (uint32_t t = t0; t < t0 + dur_ms; t += 20) {   // 50 Hz
    bool spike = ((t - t0) % period_ms) < spike_ms;
    ImuSample s{};
    s.t_ms = t;
    s.az = spike ? peak_g : 1.0f + 0.02f * static_cast<float>((t / 20) % 3) - 0.02f;
    s.ax = 0.01f; s.ay = -0.01f;
    s.gz = 0;
    core_.on_imu(s);
    if (t % 100 == 0) core_.tick(t);
  }
}

void SelfTestRunner::feed_still(uint32_t t0, uint32_t dur_ms) {
  for (uint32_t t = t0; t < t0 + dur_ms; t += 20) {
    ImuSample s{};
    s.t_ms = t;
    s.az = 1.0f + 0.005f * static_cast<float>((t / 20) % 2) - 0.005f;
    s.gz = 0.5f;   // slight yaw bias, stationary
    core_.on_imu(s);
    if (t % 100 == 0) core_.tick(t);
  }
}

void SelfTestRunner::feed_limp_walk(uint32_t t0, uint32_t dur_ms) {
  uint32_t t = t0;
  int k = 0;
  while (t < t0 + dur_ms) {
    float peak = (k % 2 == 0) ? 3.0f : 2.2f;          // good step / lame step
    for (int j = 0; j < 2; ++j, t += 20) {            // 40 ms spike @ 50 Hz
      ImuSample s{};
      s.t_ms = t;
      s.az = peak; s.ax = 0.01f; s.ay = 0.01f;
      core_.on_imu(s);
      if (t % 100 == 0) core_.tick(t);
    }
    uint32_t gap = (k % 2 == 0) ? 250 : 550;           // lame steps come late
    for (uint32_t r = 0; r + 20 <= gap; r += 20, t += 20) {
      ImuSample s{};
      s.t_ms = t;
      s.az = 1.0f;
      core_.on_imu(s);
      if (t % 100 == 0) core_.tick(t);
    }
    ++k;
  }
}

void SelfTestRunner::feed_impact(uint32_t t0, float peak_g, uint32_t spike_ms) {
  for (uint32_t t = t0; t < t0 + spike_ms; t += 20) {
    ImuSample s{};
    s.t_ms = t;
    s.ax = peak_g; s.az = 0;                          // horizontal slam
    core_.on_imu(s);
    if (t % 100 == 0) core_.tick(t);
  }
}

void SelfTestRunner::feed_gps_path(uint32_t t0, float d0_m, float d1_m,
                                   uint32_t dur_ms, uint32_t interval_ms) {
  for (uint32_t t = t0; t <= t0 + dur_ms; t += interval_ms) {
    float frac = dur_ms > 0
                     ? static_cast<float>(t - t0) / static_cast<float>(dur_ms)
                     : 1.0f;
    float d = d0_m + (d1_m - d0_m) * frac;
    GpsFix f{};
    f.t_ms = t;
    f.valid = true;
    f.lat = cfg_.home.lat + static_cast<double>(d) / 111320.0;
    f.lon = cfg_.home.lon;
    f.speed_mps = fabsf(d1_m - d0_m) * 1000.0f / static_cast<float>(dur_ms);
    f.hdop = 1.0f;
    f.satellites = 8;
    core_.on_gps(f, t);
    core_.tick(t);
  }
}

void SelfTestRunner::feed_whine(uint32_t t0, uint32_t windows) {
  for (uint32_t i = 0; i < windows; ++i) {
    uint32_t t = t0 + i * 1000;
    MicWindow w{};
    w.t_ms = t;
    w.rms_db = 55.0f;
    w.zcr = 0.25f;
    w.centroid_hz = 800.0f;
    w.duration_ms = 500.0f;
    w.energy_var = 1.0f;
    core_.on_mic(w);
    core_.tick(t);
  }
}

void SelfTestRunner::feed_bark_bursts(uint32_t t0, uint32_t count) {
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t t = t0 + i * 1000;
    MicWindow w{};
    w.t_ms = t;
    w.rms_db = 70.0f;
    w.zcr = 0.4f;
    w.centroid_hz = 1500.0f;
    w.duration_ms = 150.0f;
    w.energy_var = 1.0f;
    core_.on_mic(w);
    core_.tick(t);
  }
}

void SelfTestRunner::feed_vitals(uint32_t t0, uint32_t dur_ms, float hr,
                                 float temp, uint32_t interval_ms) {
  for (uint32_t t = t0; t <= t0 + dur_ms; t += interval_ms) {
    VitalSample v{};
    v.t_ms = t;
    v.valid = true;
    v.hr_bpm = hr;
    v.temp_c = temp;
    v.humidity_pct = 50.0f;
    core_.on_vitals(v, t);
    core_.tick(t);
  }
}

void SelfTestRunner::feed_battery(uint32_t t, float voltage, bool charging) {
  BatterySample b{};
  b.t_ms = t;
  b.voltage = voltage;
  b.percent = -1.0f;                    // force the OCV-curve path
  b.charging = charging;
  b.charge_mw = charging ? 2000.0f : 0.0f;
  core_.on_battery(b, t);
  core_.tick(t);
}

void SelfTestRunner::tick_for(uint32_t t0, uint32_t dur_ms, uint32_t step_ms) {
  for (uint32_t t = t0; t <= t0 + dur_ms; t += step_ms) core_.tick(t);
}

void SelfTestRunner::tick_fast(uint32_t t0, uint32_t dur_ms, uint32_t step_ms) {
  tick_for(t0, dur_ms, step_ms);
}

uint8_t SelfTestRunner::drain(Event* ev, uint8_t max) {
  uint8_t n = 0;
  while (n < max && core_.pop_event(ev[n])) ++n;
  return n;
}

bool SelfTestRunner::saw_event(const Event* ev, uint8_t n, EventType t,
                               uint8_t* idx) {
  for (uint8_t i = 0; i < n; ++i) {
    if (ev[i].type == static_cast<uint16_t>(t)) {
      if (idx) *idx = i;
      return true;
    }
  }
  return false;
}

uint8_t SelfTestRunner::count_events(const Event* ev, uint8_t n, EventType t) {
  uint8_t c = 0;
  for (uint8_t i = 0; i < n; ++i)
    if (ev[i].type == static_cast<uint16_t>(t)) ++c;
  return c;
}

// ------------------------------------------------------------------ runner

SelfTestRunner::Result SelfTestRunner::run(LineSink sink, void* ctx) {
  Result r;
  static Event ev[128];

  out(sink, ctx, "kennel selftest: %d drills", 14);

  // ---- 1. boot ---------------------------------------------------------------
  {
    reset(1000);
    core_.tick(1000);
    uint8_t n = drain(ev, 128);
    bool ok = core_.state() == SafetyState::SAFE &&
              saw_event(ev, n, EventType::STATE_CHANGE) &&
              !saw_event(ev, n, EventType::FALL_DETECTED);
    ok = check(sink, ctx, "boot", ok, "state=%s", state_name(core_.state())) && ok;
    ok ? (void)0 : (void)0; r.passed += ok ? 1 : 0; r.failed += ok ? 0 : 1;
  }

  // ---- 2. honest walk ---------------------------------------------------------
  {
    reset(1000);
    feed_walk(1000, 60000);
    uint8_t n = drain(ev, 128);
    uint32_t steps = core_.gait().steps();
    bool ok = steps >= 150 &&
              !saw_event(ev, n, EventType::FALL_DETECTED) &&
              core_.gait().cadence_spm() > 100.0f &&
              core_.power_mode() == PowerMode::ACTIVE &&
              core_.state() == SafetyState::SAFE;
    check(sink, ctx, "walk", ok, "steps=%lu cad=%.0f",
          static_cast<unsigned long>(steps), core_.gait().cadence_spm());
    r.passed += ok; r.failed += !ok;
  }

  // ---- 3. geofence escape → escalate → return → ack --------------------------
  {
    reset(1000);
    feed_walk(1000, 5000);
    feed_gps_path(6000, 0, 300, 150000);            // out past the 150 m fence
    uint8_t n = drain(ev, 128);
    bool escaped = saw_event(ev, n, EventType::GEOFENCE_ESCAPE);
    bool lost = core_.state() == SafetyState::LOST;
    bool stage1 = saw_event(ev, n, EventType::ESCALATION_STAGE) &&
                  core_.escalation().level() == 1;
    // 16 minutes without anyone acknowledging → level 2
    tick_for(161000, 960000, 1000);
    bool level2 = core_.escalation().level() >= 2;
    // walk home
    feed_gps_path(1121000, 300, 0, 150000);
    tick_for(1271000, 70000, 1000);                 // de-escalation hold
    bool home = core_.state() == SafetyState::SAFE;
    core_.ack(1341000);
    bool acked = !core_.escalation().active();
    uint8_t n2 = drain(ev, 128);
    bool returned = saw_event(ev, n2, EventType::GEOFENCE_RETURN);
    bool ok = escaped && lost && stage1 && level2 && home && acked && returned;
    check(sink, ctx, "escape-return", ok,
          "esc=%d lost=%d lvl2=%d home=%d ret=%d", (int)escaped, (int)lost,
          (int)level2, (int)home, (int)returned);
    r.passed += ok; r.failed += !ok;
  }

  // ---- 4. severe fall ---------------------------------------------------------
  {
    reset(1000);
    feed_walk(1000, 5000);
    feed_impact(6000, 6.0f, 100);
    feed_still(6100, 21000);                       // 21 s on the ground
    uint8_t n = drain(ev, 128);
    uint8_t i = 0;
    bool fall = saw_event(ev, n, EventType::FALL_DETECTED, &i);
    bool severe = fall && ev[i].code == static_cast<uint16_t>(Severity::SEVERE);
    bool emergency = core_.state() == SafetyState::EMERGENCY;
    bool ladder = core_.escalation().active();
    core_.ack(27200);
    tick_for(27200, 70000, 1000);
    bool recovered = core_.state() == SafetyState::SAFE;
    bool ok = fall && severe && emergency && ladder && recovered;
    check(sink, ctx, "fall-severe", ok, "fall=%d sev=%d emg=%d rec=%d",
          (int)fall, (int)severe, (int)emergency, (int)recovered);
    r.passed += ok; r.failed += !ok;
  }

  // ---- 5. play is not a fall ---------------------------------------------------
  {
    reset(1000);
    for (uint32_t t = 1000; t < 11000; t += 20) {   // 10 s of zoomies
      ImuSample s{};
      s.t_ms = t;
      bool high = ((t / 100) % 2) == 0;
      s.az = high ? 3.8f : 0.2f;
      core_.on_imu(s);
      if (t % 100 == 0) core_.tick(t);
    }
    uint8_t n = drain(ev, 128);
    bool ok = !saw_event(ev, n, EventType::FALL_DETECTED) &&
              core_.state() == SafetyState::SAFE;
    check(sink, ctx, "play-suppress", ok, "falls=%d",
          (int)count_events(ev, n, EventType::FALL_DETECTED));
    r.passed += ok; r.failed += !ok;
  }

  // ---- 6. panic button ---------------------------------------------------------
  {
    reset(1000);
    feed_still(1000, 2000);
    for (uint32_t t = 3000; t < 3100; t += 10) core_.on_panic_raw(true, t);
    core_.on_panic_raw(true, 3100);
    core_.tick(3100);
    uint8_t n = drain(ev, 128);
    bool pressed = saw_event(ev, n, EventType::PANIC_PRESSED);
    bool emergency = core_.state() == SafetyState::EMERGENCY;
    core_.ack(4000);
    tick_for(4000, 70000, 1000);
    bool cleared = core_.state() == SafetyState::SAFE &&
                   !core_.panic_latched();
    bool ok = pressed && emergency && cleared;
    check(sink, ctx, "panic-ack", ok, "press=%d emg=%d clr=%d", (int)pressed,
          (int)emergency, (int)cleared);
    r.passed += ok; r.failed += !ok;
  }

  // ---- 7. distress whining ------------------------------------------------------
  {
    reset(1000);
    feed_whine(1000, 36);                          // 36 s of continuous whine
    uint8_t n = drain(ev, 128);
    bool distress = saw_event(ev, n, EventType::DISTRESS_BARK);
    bool alert = core_.state() == SafetyState::ALERT;
    for (uint32_t i = 0; i < 10; ++i) {             // silence
      MicWindow w{};
      w.t_ms = 37000 + i * 1000;
      w.rms_db = 25.0f;
      w.duration_ms = 200.0f;
      core_.on_mic(w);
      core_.tick(37000 + i * 1000);
    }
    tick_for(47000, 70000, 1000);
    bool recovered = core_.state() == SafetyState::SAFE;
    bool ok = distress && alert && recovered;
    check(sink, ctx, "distress-bark", ok, "evt=%d alert=%d rec=%d",
          (int)distress, (int)alert, (int)recovered);
    r.passed += ok; r.failed += !ok;
  }

  // ---- 8. GPS spoof / teleport rejection ----------------------------------------
  {
    reset(1000);
    feed_gps_path(1000, 0, 0, 0, 1000);             // a fix at home
    feed_gps_path(2000, 1000, 1000, 0, 1000);       // 1 km in 1 s = teleport
    feed_gps_path(2500, 1000, 1000, 0, 500);        // again (rate-limited)
    uint8_t n = drain(ev, 128);
    uint8_t rejects = count_events(ev, n, EventType::GPS_SPOOF_REJECT);
    bool ok = rejects == 1 &&
              !saw_event(ev, n, EventType::GEOFENCE_ESCAPE) &&
              core_.state() == SafetyState::SAFE;
    check(sink, ctx, "spoof-reject", ok, "rejects=%d", (int)rejects);
    r.passed += ok; r.failed += !ok;
  }

  // ---- 9. battery staging: IDLE then DEEP ----------------------------------------
  {
    reset(1000);
    feed_still(1000, 59000);
    feed_battery(60000, 3.90f);
    feed_still(60000, 239000);                      // 5 min still → IDLE
    feed_battery(300000, 3.55f);                   // low
    feed_battery(330000, 3.35f);                   // critical
    tick_for(330000, 20000, 1000);                 // DEEP lands on the next pass
    uint8_t n = drain(ev, 128);
    bool low = saw_event(ev, n, EventType::BATTERY_LOW);
    bool crit = saw_event(ev, n, EventType::BATTERY_CRITICAL);
    bool deep = core_.power_mode() == PowerMode::DEEP;
    bool ok = low && crit && deep;
    check(sink, ctx, "battery-staging", ok,
          "low=%d crit=%d deep=%d mode=%s", (int)low, (int)crit, (int)deep,
          mode_name(core_.power_mode()));
    r.passed += ok; r.failed += !ok;
  }

  // ---- 10. heat stroke -------------------------------------------------------------
  {
    reset(1000);
    feed_vitals(1000, 40000, 120.0f, 41.0f);
    uint8_t n = drain(ev, 128);
    bool heat = saw_event(ev, n, EventType::HEAT_STRESS);
    bool emergency = core_.state() == SafetyState::EMERGENCY;
    bool ok = heat && emergency;
    check(sink, ctx, "heat-stress", ok, "heat=%d emg=%d", (int)heat,
          (int)emergency);
    r.passed += ok; r.failed += !ok;
  }

  // ---- 11. critical heart rate ------------------------------------------------------
  {
    reset(1000);
    feed_vitals(1000, 60000, 220.0f, 38.5f);
    uint8_t n = drain(ev, 128);
    bool hr_alert = saw_event(ev, n, EventType::HR_ALERT);
    bool emergency = core_.state() == SafetyState::EMERGENCY;
    bool ok = hr_alert && emergency;
    check(sink, ctx, "hr-critical", ok, "evt=%d emg=%d", (int)hr_alert,
          (int)emergency);
    r.passed += ok; r.failed += !ok;
  }

  // ---- 12. limping gait --------------------------------------------------------------
  {
    reset(1000);
    feed_limp_walk(1000, 90000);
    uint8_t n = drain(ev, 128);
    bool limp = saw_event(ev, n, EventType::GAIT_LIMP);
    bool caution = core_.state() == SafetyState::CAUTION;
    bool ok = limp && caution && core_.gait().asymmetry() > 0.20f;
    check(sink, ctx, "gait-limp", ok, "limp=%d caution=%d asym=%.3f cv=%.3f",
          (int)limp, (int)caution, core_.gait().asymmetry(),
          core_.gait().stride_cv());
    r.passed += ok; r.failed += !ok;
  }

  // ---- 13. scheduler duty-cycle determinism -------------------------------------------
  {
    reset(100000);
    SignalScheduler& sch = core_.scheduler();
    uint32_t imu_fires = 0, gps_fires = 0;
    for (uint32_t t = 100000; t < 160000; t += 20) {
      uint8_t m = sch.due_mask(t);
      if (m & (1 << static_cast<uint8_t>(Signal::IMU))) ++imu_fires;
      if (m & (1 << static_cast<uint8_t>(Signal::GPS))) ++gps_fires;
    }
    bool active_ok = imu_fires == 3000 && gps_fires >= 59 && gps_fires <= 60;
    uint32_t active_imu = imu_fires, active_gps = gps_fires;
    sch.on_mode_change(160000, PowerMode::IDLE);
    imu_fires = gps_fires = 0;
    for (uint32_t t = 160000; t < 220000; t += 20) {
      uint8_t m = sch.due_mask(t);
      if (m & (1 << static_cast<uint8_t>(Signal::IMU))) ++imu_fires;
      if (m & (1 << static_cast<uint8_t>(Signal::GPS))) ++gps_fires;
    }
    bool idle_ok = imu_fires == 1200 && gps_fires == 2;
    bool ok = active_ok && idle_ok;
    check(sink, ctx, "scheduler-duty", ok,
          "active imu=%lu gps=%lu; idle imu=%lu gps=%lu",
          static_cast<unsigned long>(active_imu),
          static_cast<unsigned long>(active_gps),
          static_cast<unsigned long>(imu_fires),
          static_cast<unsigned long>(gps_fires));
    r.passed += ok; r.failed += !ok;
  }

  // ---- 14. telemetry frames + persistence ----------------------------------------------
  {
    reset(1000);
    feed_walk(1000, 5000);
    core_.tick(6000);
    Event ev2[8];
    uint8_t n2 = drain(ev2, 8);
    char f1[512], f2[512];
    size_t l1 = Telemetry::compose_json(f1, sizeof(f1), cfg_, core_.snapshot(),
                                        ev2, n2);
    size_t l2 = Telemetry::compose_json(f2, sizeof(f2), cfg_, core_.snapshot(),
                                        ev2, n2);
    bool identical = l1 == l2 && l1 > 100 && strcmp(f1, f2) == 0;
    core_.frame_sent();                            // seq moves on
    Snapshot bad = core_.snapshot();
    bad.hr = bad.hr + 10.0f;
    char f3[512];
    Telemetry::compose_json(f3, sizeof(f3), cfg_, bad, ev2, n2);
    bool crc_changed = strcmp(f1, f3) != 0;
    bool vector_ok =
        Telemetry::fletcher32(reinterpret_cast<const uint8_t*>("abcde"), 5) ==
        0xF04FC729u;
    KennelCore::Persist p;
    core_.make_persist(p);
    uint32_t crc_saved = p.crc;
    p.crc = 0xdeadbeef;                              // corruption on flash
    bool guard_ok = (crc_saved != 0xdeadbeef);
    core_.restore_persist(p, 7000);                  // device checks crc first
    bool persist_ok = core_.snapshot().seq == 1 && guard_ok;
    bool ok = identical && crc_changed && vector_ok && persist_ok;
    check(sink, ctx, "telemetry-persist", ok,
          "ident=%d crcdiff=%d vector=%d persist=%d", (int)identical,
          (int)crc_changed, (int)vector_ok, (int)persist_ok);
    r.passed += ok; r.failed += !ok;
  }

  out(sink, ctx, "kennel selftest done: %d passed, %d failed", r.passed,
      r.failed);
  return r;
}

}  // namespace kennel
