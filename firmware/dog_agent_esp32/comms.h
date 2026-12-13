// comms/comms.h — WiFi + built-in companion protocol + BLE lost-dog beacon.
// Zero external libraries: WiFiServer/WiFiUDP/BLEDevice are all in the
// esp32 Arduino core. The protocol is deliberately boring:
//   TCP 9158  — NDJSON status stream + mini-HTTP GET /status, GET /setup,
//               POST /setup, POST /ack, POST /cmd  (bounded: 2 KB request cap)
//   UDP 9159  — LAN discovery announce, 10 s heartbeat
//   BLE       — "LOST DOG" beacon advertised in LOST / EMERGENCY
// The original Pi dog-agent (or any NDJSON reader) is the companion.
#ifndef DGA_COMMS_H
#define DGA_COMMS_H

#include <Arduino.h>
#include <BLE.h>
#include <Preferences.h>
#include <WiFi.h>

#include "kennel_core.h"
#include "kennel_types.h"
#include "telemetry.h"

namespace dga {

constexpr uint16_t kPortTcp = 9158;
constexpr uint16_t kPortUdp = 9159;

class Comms {
 public:
  // called from the comms task context (Arduino loop()) only
  void begin(kennel::KennelCore* core, Preferences* prefs);
  void tick(uint32_t now);

  bool      wifi_connected() const { return WiFi.status() == WL_CONNECTED; }
  bool      ap_mode() const { return ap_mode_; }
  void      request_restart() { restart_pending_ms_ = millis() + 3000; }

 private:
  void wifi_start_station();
  void wifi_start_ap();
  void handle_clients(uint32_t now);
  void serve_client(WiFiClient& client, uint32_t now);
  void handle_http(WiFiClient& client, char* req, size_t req_len, uint32_t now);
  void handle_ndjson(WiFiClient& client, char* line, uint32_t now);
  void respond(WiFiClient& client, const char* status, const char* body_type,
               const char* body, size_t body_len);
  void announce_udp(uint32_t now);
  void push_frame(uint32_t now);          // full telemetry frame on UDP
  void ble_tick(uint32_t now);

  kennel::KennelCore* core_ = nullptr;
  Preferences*        prefs_ = nullptr;

  WiFiServer server_{kPortTcp};
  WiFiUDP    udp_;
  bool       ap_mode_ = false;
  uint32_t   last_announce_ms_ = 0;
  uint32_t   last_connect_try_ms_ = 0;
  uint32_t   restart_pending_ms_ = 0;
  uint32_t   last_ble_ms_ = 0;
  uint32_t   last_frame_ms_ = 0;

  // BLE beacon (built-in unified BLE library, esp32 core 4.x)
  bool ble_ready_ = false;
  bool ble_on_ = false;

  // request buffer (bounded)
  char     req_buf_[2048];
  size_t   req_len_ = 0;
  uint32_t req_start_ms_ = 0;
};

}  // namespace dga

#endif  // DGA_COMMS_H
