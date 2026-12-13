// kennel/kennel_types.h — Dog Agent ESP-32 "Kennel Core"
// Pure C++11. No Arduino, no std::string, no heap. Compiles on host (g++)
// and on every ESP32 target (xtensa / riscv).
//
// The original Raspberry Pi dog-agent is the cortex: 46 modules of thinking.
// The Kennel Core is the brainstem: small, deterministic, impossible to kill.
#ifndef KENNEL_TYPES_H
#define KENNEL_TYPES_H

#include <math.h>
#include <stdint.h>
#include <stddef.h>

namespace kennel {

// ---------------------------------------------------------------- power modes
// Mirrors the Pi dog-agent power_manager (ACTIVE / IDLE / DEEP_SLEEP), with a
// REST stage added so the ESP32 can stage signals more finely.
enum class PowerMode : uint8_t { ACTIVE = 0, IDLE = 1, REST = 2, DEEP = 3, COUNT = 4 };
constexpr uint8_t kPowerModeCount = static_cast<uint8_t>(PowerMode::COUNT);

// ---------------------------------------------------------------- safety FSM
enum class SafetyState : uint8_t {
  BOOT = 0,      // until first valid sensor pass
  SAFE = 1,      // inside fence, vitals nominal
  CAUTION = 2,   // one concern active (heart-rate drift, temp, gait, low battery)
  ALERT = 3,     // two concerns, or a moderate fall, or sustained distress barking
  LOST = 4,      // outside geofence (debounced) — beacon on, escalation starts
  EMERGENCY = 5, // severe fall, panic button, critical vitals, heat stroke
};
constexpr uint8_t kSafetyStateCount = 6;

inline const char* state_name(SafetyState s) {
  switch (s) {
    case SafetyState::BOOT: return "boot";
    case SafetyState::SAFE: return "safe";
    case SafetyState::CAUTION: return "caution";
    case SafetyState::ALERT: return "alert";
    case SafetyState::LOST: return "lost";
    case SafetyState::EMERGENCY: return "emergency";
    default: return "?";
  }
}

inline const char* mode_name(PowerMode m) {
  switch (m) {
    case PowerMode::ACTIVE: return "active";
    case PowerMode::IDLE: return "idle";
    case PowerMode::REST: return "rest";
    case PowerMode::DEEP: return "deep";
    default: return "?";
  }
}

// ---------------------------------------------------------------- severities
enum class Severity : uint8_t { NONE = 0, MINOR = 1, MODERATE = 2, SEVERE = 3 };

// Bark classes mirror the Pi bark_classifier: play/distress/alert/howl/background
enum class BarkClass : uint8_t {
  SILENCE = 0, PLAY = 1, DISTRESS = 2, ALERT_BARK = 3, HOWL = 4, BACKGROUND = 5
};

// ---------------------------------------------------------------- sensor feeds
struct ImuSample {          // body frame, m/s^2 and deg/s
  uint32_t t_ms;
  float ax, ay, az;
  float gx, gy, gz;
};

struct GpsFix {
  uint32_t t_ms;
  bool     valid;
  double   lat, lon;       // degrees
  float    speed_mps;
  float    hdop;
  uint8_t  satellites;
};

struct VitalSample {
  uint32_t t_ms;
  bool     valid;
  float    hr_bpm;          // optical heart rate (staged bursts)
  float    temp_c;         // body temperature
  float    humidity_pct;   // ambient (for heat index), 0..100, NAN if absent
};

struct MicWindow {          // one analysis window from the bark channel
  uint32_t t_ms;
  float    rms_db;         // window energy, dBFS-ish (0..120)
  float    zcr;            // zero-crossing rate 0..1
  float    centroid_hz;    // spectral centroid estimate 0..8000
  float    duration_ms;    // 20..2000
  float    energy_var;     // variance of energy across sub-frames
};

struct BatterySample {
  uint32_t t_ms;
  float    voltage;         // pack voltage (1S LiPo)
  float    percent;         // 0..100 (gauge estimate, may be NAN)
  bool     charging;        // solar / USB present
  float    charge_mw;       // net charge power (negative = discharging)
};

// ---------------------------------------------------------------- events
enum class EventType : uint16_t {
  NONE = 0,
  STATE_CHANGE = 1,      // a=from, b=to
  GEOFENCE_ESCAPE = 2,    // value=distance out (m)
  GEOFENCE_RETURN = 3,
  FALL_DETECTED = 4,      // a=severity, value=peak g
  DISTRESS_BARK = 5,      // value=seconds sustained
  PANIC_PRESSED = 6,
  BATTERY_LOW = 7,        // value=percent
  BATTERY_CRITICAL = 8,
  HEAT_STRESS = 9,        // value=temp_c
  HR_ALERT = 10,          // a=0 low / 1 high, value=bpm
  GAIT_LIMP = 11,         // value=asymmetry index
  POWER_MODE = 12,        // a=from, b=to
  ESCALATION_STAGE = 13,  // a=level 1..3, b=reason event id
  ESCALATION_ACK = 14,
  GPS_SPOOF_REJECT = 15,  // value=implied speed m/s
  SELFTEST_PASS = 16,
  SELFTEST_FAIL = 17,     // a=test id
};

struct Event {
  uint32_t t_ms;
  uint16_t type;          // EventType
  uint16_t code;           // subtype / reason
  float    value;
};  // 12 bytes — fixed size, ring-friendly

// ---------------------------------------------------------------- misc
constexpr float PI_F = 3.14159265358979f;
constexpr float DEG2RAD = PI_F / 180.0f;

// clamp / lerp helpers (no <algorithm> dependency on device)
inline float kf_clamp(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}
inline float kf_lerp(float a, float b, float t) { return a + (b - a) * t; }

inline bool f_eq(float a, float b) {
  float d = a - b; return d < 0 ? -d < 1e-6f : d < 1e-6f;
}

}  // namespace kennel

#endif  // KENNEL_TYPES_H
