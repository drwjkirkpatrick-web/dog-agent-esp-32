// kennel/telemetry.h — status frame encoder + Fletcher-32 integrity.
// One fixed JSON shape, assembled with snprintf into a caller buffer —
// no std::string, no heap, fully unit-testable on the host. The frame is
// what ships over TCP/UDP/BLE to the companion dog-agent or dashboard.
#ifndef KENNEL_TELEMETRY_H
#define KENNEL_TELEMETRY_H

#include <stdio.h>
#include <string.h>

#include "bark_detector.h"
#include "kennel_config.h"
#include "kennel_types.h"

namespace kennel {

struct Snapshot {
  uint32_t seq = 0;
  uint32_t t_ms = 0;
  uint8_t  state = 0;         // SafetyState
  uint8_t  mode = 0;          // PowerMode
  uint8_t  fix = 0;           // 0 = none, 1 = gps, 2 = dead-reckoned
  uint8_t  sats = 0;
  double   lat = 0, lon = 0;
  float    hdop = 0;
  float    dist_out_m = 0;
  float    dr_conf = 0;       // dead-reckoning confidence 0..1
  float    hr = 0, temp = 0, hum = 0;
  float    batt_pct = 0, batt_v = 0, hours_left = 0;
  uint8_t  chg = 0;
  uint32_t steps = 0;
  float    cadence = 0, asym = 0, stride_drop = 0;
  uint8_t  bark_class = 0;    // BarkClass
  float    distress_s = 0;
  uint8_t  esc_level = 0;
  float    activity_var = 0;
  int8_t   rssi = 0;          // WiFi RSSI (device fills in; 0 = unknown)
};

class Telemetry {
 public:
  static constexpr size_t kMaxEventsPerFrame = 12;

  // Compose a full frame. `events` are the events drained since the last
  // frame (oldest first). Returns the string length written to buf.
  static size_t compose_json(char* buf, size_t n, const KennelConfig& cfg,
                              const Snapshot& s, const Event* events,
                              uint8_t ev_count) {
    if (n < 128) return 0;
    int len = snprintf(
        buf, n,
        "{\"v\":1,\"id\":\"%s\",\"nm\":\"%s\",\"seq\":%lu,\"t\":%lu,"
        "\"st\":\"%s\",\"pw\":\"%s\",\"bat\":%.1f,\"vb\":%.2f,\"chg\":%d,"
        "\"hl\":%.1f,\"hr\":%.0f,\"tb\":%.1f,\"hu\":%.0f,"
        "\"lat\":%.6f,\"lon\":%.6f,\"fix\":%d,\"sat\":%d,\"hd\":%.1f,"
        "\"dout\":%.0f,\"drc\":%.2f,\"stp\":%lu,\"cad\":%.0f,\"asym\":%.3f,"
        "\"sdrop\":%.3f,\"bark\":\"%s\",\"dss\":%.0f,\"esc\":%d,"
        "\"act\":%.2f,\"rssi\":%d",
        cfg.dog_id, cfg.dog_name,
        static_cast<unsigned long>(s.seq), static_cast<unsigned long>(s.t_ms),
        state_name(static_cast<SafetyState>(s.state)),
        mode_name(static_cast<PowerMode>(s.mode)),
        s.batt_pct, s.batt_v, s.chg, s.hours_left,
        s.hr, s.temp, s.hum, s.lat, s.lon, s.fix, s.sats, s.hdop,
        s.dist_out_m, s.dr_conf, static_cast<unsigned long>(s.steps),
        s.cadence, s.asym, s.stride_drop,
        BarkDetector::bark_name(static_cast<BarkClass>(s.bark_class)),
        s.distress_s, s.esc_level, s.activity_var, s.rssi);
    if (len < 0 || static_cast<size_t>(len) >= n) return 0;

    // events array (oldest first, at most kMaxEventsPerFrame)
    if (ev_count > 0) {
      int w = snprintf(buf + len, n - len, ",\"ev\":[");
      if (w > 0) len += w;
      for (uint8_t i = 0; i < ev_count && static_cast<size_t>(len) < n; ++i) {
        int w2 = snprintf(
            buf + len, n - len,
            "%s{\"t\":%lu,\"e\":%u,\"c\":%u,\"v\":%.2f}",
            i == 0 ? "" : ",",
            static_cast<unsigned long>(events[i].t_ms), events[i].type,
            events[i].code, events[i].value);
        if (w2 < 0 || static_cast<size_t>(len + w2) >= n) break;
        len += w2;
      }
      int w3 = snprintf(buf + len, n - len, "]");
      if (w3 > 0) len += w3;
    }

    // Fletcher-32 over everything composed so far, then close.
    uint32_t crc = fletcher32(reinterpret_cast<const uint8_t*>(buf),
                              static_cast<size_t>(len));
    int w4 = snprintf(buf + len, n - len, ",\"crc\":%lu}",
                      static_cast<unsigned long>(crc));
    if (w4 < 0 || static_cast<size_t>(len + w4) >= n) return 0;
    len += w4;
    return static_cast<size_t>(len);
  }

  static uint32_t fletcher32(const uint8_t* data, size_t len) {
    // standard Fletcher-32 over 16-bit little-endian words;
    // known vector: fletcher32("abcde") == 0xF04FC729
    uint32_t sum1 = 0xffff, sum2 = 0xffff;
    size_t words = len / 2;
    for (size_t i = 0; i < words; ++i) {
      uint32_t w = data[2 * i] | (static_cast<uint32_t>(data[2 * i + 1]) << 8);
      sum1 += w;
      sum1 = (sum1 & 0xffff) + (sum1 >> 16);
      sum2 += sum1;
      sum2 = (sum2 & 0xffff) + (sum2 >> 16);
    }
    if (len & 1) {                                    // trailing odd byte, zero-padded
      sum1 += data[len - 1];
      sum1 = (sum1 & 0xffff) + (sum1 >> 16);
      sum2 += sum1;
      sum2 = (sum2 & 0xffff) + (sum2 >> 16);
    }
    sum1 = (sum1 & 0xffff) + (sum1 >> 16);
    sum2 = (sum2 & 0xffff) + (sum2 >> 16);
    return (sum2 << 16) | sum1;
  }
};

}  // namespace kennel

#endif  // KENNEL_TELEMETRY_H
