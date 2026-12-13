// comms/comms.cpp — companion protocol, provisioning, and the lost-dog beacon.
// Bounded everywhere: requests capped at 2 KB, parse by bounded string ops,
// clients served one request per connection (HTTP/1.0-style, then close).
#include "comms.h"

#include <ArduinoOTA.h>

#include "board_map.h"
#include "commands.h"

// the cross-task command mailbox — defined at global scope to match the
// extern declaration in commands.h
volatile uint8_t g_cmd_flags = 0;

namespace dga {

// tiny CRC-8 for the BLE beacon
static uint8_t crc8(const uint8_t* p, size_t n) {
  uint8_t c = 0xA5;
  for (size_t i = 0; i < n; ++i) {
    c ^= p[i];
    for (int b = 0; b < 8; ++b) c = (c & 0x80) ? (c << 1) ^ 0x31 : (c << 1);
  }
  return c;
}

// --------------------------------------------------------------------- begin
void Comms::begin(kennel::KennelCore* core, Preferences* prefs) {
  core_ = core;
  prefs_ = prefs;

  String ssid = prefs->getString("ssid", "");
  if (ssid.length() > 0) {
    wifi_start_station();
  } else {
    wifi_start_ap();      // unprovisioned: offer the setup portal
  }

  server_.begin(kPortTcp);
  udp_.begin(kPortUdp);

  // BLE: init once; advertising is switched on only when LOST/EMERGENCY.
  // esp32 core 4.x ships a unified BLE library (NimBLE + Bluedroid under one
  // API) — no external dependency.
  BTStatus ble_st = BLE.begin("dog-agent");
  ble_ready_ = static_cast<bool>(ble_st);
  if (!ble_ready_) {
    Serial.printf("BLE init failed (%s) — beacon disabled\n",
                  ble_st.toString());
  }

  ArduinoOTA.setHostname("dog-agent");
  ArduinoOTA.begin();
}

void Comms::wifi_start_station() {
  ap_mode_ = false;
  String ssid = prefs_->getString("ssid", "");
  String pass = prefs_->getString("pass", "");
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);               // latency over microamps for a guardian
  WiFi.begin(ssid.c_str(), pass.c_str());
  last_connect_try_ms_ = millis();
}

void Comms::wifi_start_ap() {
  ap_mode_ = true;
  WiFi.mode(WIFI_AP);
  char ssid[24];
  snprintf(ssid, sizeof(ssid), "dog-agent-%s",
           core_->config().dog_id);
  WiFi.softAP(ssid);                 // open AP: provisioning portal only
}

// --------------------------------------------------------------------- tick
void Comms::tick(uint32_t now) {
  // station reconnect with backoff (never thrash the radio)
  if (!ap_mode_ && WiFi.status() != WL_CONNECTED &&
      now - last_connect_try_ms_ > 20000) {
    WiFi.reconnect();
    last_connect_try_ms_ = now;
  }

  handle_clients(now);
  announce_udp(now);
  push_frame(now);
  ble_tick(now);
  ArduinoOTA.handle();

  if (restart_pending_ms_ != 0 && static_cast<int32_t>(now - restart_pending_ms_) >= 0) {
    ESP.restart();
  }
}

// --------------------------------------------------------------------- TCP
void Comms::handle_clients(uint32_t now) {
  WiFiClient client = server_.accept();
  if (!client) return;
  req_len_ = 0;
  req_start_ms_ = now;

  while (client.connected()) {
    if (static_cast<uint32_t>(now - req_start_ms_) > 5000) break;   // bounded wait
    while (client.available() && req_len_ < sizeof(req_buf_) - 1) {
      char c = static_cast<char>(client.read());
      req_buf_[req_len_++] = c;
      // end of HTTP request headers, or end of a single NDJSON line
      if (req_len_ >= 4 && memcmp(req_buf_ + req_len_ - 4, "\r\n\r\n", 4) == 0) {
        // drain any declared body (bounded, brief) before parsing
        uint32_t t0 = millis();
        while (millis() - t0 < 40 && req_len_ < sizeof(req_buf_) - 1) {
          if (client.available()) {
            req_buf_[req_len_++] = static_cast<char>(client.read());
            t0 = millis();
          } else {
            delay(1);
          }
        }
        req_buf_[req_len_] = 0;
        handle_http(client, req_buf_, req_len_, now);
        client.stop();
        return;
      }
      if (c == '\n') {
        req_buf_[req_len_] = 0;
        if (req_len_ > 2) {
          if (memcmp(req_buf_, "GET ", 4) == 0 || memcmp(req_buf_, "POST ", 5) == 0) {
            // keep reading — it's an HTTP request; headers not complete yet
            if (req_len_ >= 4 &&
                memcmp(req_buf_ + req_len_ - 2, "\r\n", 2) == 0 &&
                strstr(req_buf_, " HTTP/1.") != nullptr &&
                strstr(req_buf_, "\r\n") != nullptr) {
              // minimal request with no body and no blank line: answer anyway
              if (strstr(req_buf_, "POST") == nullptr ||
                  strstr(req_buf_, "Content-Length: 0") != nullptr) {
                handle_http(client, req_buf_, req_len_, now);
                client.stop();
                return;
              }
            }
          } else {
            handle_ndjson(client, req_buf_, now);   // one line = one command
            // stream mode: keep the connection for further lines/frames
            req_len_ = 0;
            req_start_ms_ = now;
            continue;
          }
        } else {
          req_len_ = 0;
        }
      }
    }
    delay(2);
    now = millis();
  }
  client.stop();
}

// --------------------------------------------------------------------- HTTP
static const char kSetupPage[] PROGMEM =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>dog-agent</title></head><body style='font-family:sans-serif;"
    "max-width:34em;margin:2em auto'>"
    "<h2>&#128054; dog-agent provisioning</h2>"
    "<form method=post action='/setup'>"
    "<p>WiFi SSID<br><input name=ssid style='width:100%%'></p>"
    "<p>WiFi password<br><input name=pass type=password style='width:100%%'></p>"
    "<p>Dog name<br><input name=dog style='width:100%%'></p>"
    "<p>Home latitude<br><input name=lat style='width:100%%'></p>"
    "<p>Home longitude<br><input name=lon style='width:100%%'></p>"
    "<p>Fence radius (m)<br><input name=radius style='width:100%%'></p>"
    "<p><button style='padding:.6em 2em'>Save &amp; reboot</button></p>"
    "</form><p><a href='/status'>status JSON</a></p></body></html>";

// minimal URL-decode for form bodies: '+'→space, %XX
static void url_decode(char* s) {
  char* w = s;
  while (*s) {
    if (*s == '+') { *w++ = ' '; s++; }
    else if (*s == '%' && s[1] && s[2]) {
      *w++ = (char)strtol(s + 1, nullptr, 16);
      s += 3;
    } else *w++ = *s++;
  }
  *w = 0;
}

static bool form_value(const char* body, const char* key, char* out,
                       size_t out_n) {
  char pat[24];
  snprintf(pat, sizeof(pat), "%s=", key);
  const char* p = strstr(body, pat);
  if (!p) return false;
  p += strlen(pat);
  size_t n = 0;
  while (*p && *p != '&' && n + 1 < out_n) out[n++] = *p++;
  out[n] = 0;
  url_decode(out);
  return true;
}

void Comms::handle_http(WiFiClient& client, char* req, size_t len,
                        uint32_t now) {
  (void)len;
  char path[48] = {0};
  if (sscanf(req, "%*s %47s", path) != 1) {
    respond(client, "400 Bad Request", "text/plain", "bad request", 11);
    return;
  }

  if (memcmp(path, "/setup", 6) == 0) {
    if (req[0] == 'G') {
      respond(client, "200 OK", "text/html", kSetupPage,
              strlen(kSetupPage));
      return;
    }
    // POST /setup — body is the tail after the blank line
    const char* body = strstr(req, "\r\n\r\n");
    body = body ? body + 4 : "";
    char ssid[40] = {0}, pass[64] = {0}, dog[24] = {0};
    char latv[16] = {0}, lonv[16] = {0}, radv[12] = {0};
    if (!form_value(body, "ssid", ssid, sizeof(ssid)) || !ssid[0]) {
      respond(client, "400 Bad Request", "text/plain", "ssid required", 12);
      return;
    }
    form_value(body, "pass", pass, sizeof(pass));
    form_value(body, "dog", dog, sizeof(dog));
    form_value(body, "lat", latv, sizeof(latv));
    form_value(body, "lon", lonv, sizeof(lonv));
    form_value(body, "radius", radv, sizeof(radv));

    prefs_->putString("ssid", ssid);
    prefs_->putString("pass", pass);
    if (dog[0]) prefs_->putString("dog", dog);
    if (latv[0]) prefs_->putFloat("home_lat", atof(latv));
    if (lonv[0]) prefs_->putFloat("home_lon", atof(lonv));
    if (radv[0]) prefs_->putFloat("home_radius", atof(radv));
    respond(client, "200 OK", "text/plain",
            "saved — rebooting; find the collar on your WiFi", 46);
    request_restart();
    return;
  }

  if (memcmp(path, "/status", 7) == 0) {
    char frame[640];
    kennel::Event evs[kennel::Telemetry::kMaxEventsPerFrame];
    uint8_t n = 0;
    while (n < kennel::Telemetry::kMaxEventsPerFrame && core_->pop_event(evs[n]))
      ++n;
    size_t fl = kennel::Telemetry::compose_json(
        frame, sizeof(frame), core_->config(), core_->snapshot(), evs, n);
    respond(client, "200 OK", "application/json", frame, fl);
    return;
  }

  if (memcmp(path, "/ack", 4) == 0) {
    core_->ack(now);
    respond(client, "200 OK", "application/json", "{\"acked\":true}", 14);
    return;
  }

  if (memcmp(path, "/test/fall", 10) == 0) {
    core_->test_fall(now);          // drill: same path as a real severe fall
    respond(client, "200 OK", "application/json", "{\"drill\":\"fall\"}", 16);
    return;
  }

  if (memcmp(path, "/selftest", 9) == 0) {
    respond(client, "200 OK", "text/plain",
            "selftest runs over serial; hold PANIC at power-on", 48);
    return;
  }

  respond(client, "404 Not Found", "text/plain", "not found", 9);
}

void Comms::handle_ndjson(WiFiClient& client, char* line, uint32_t now) {
  (void)client;
  (void)now;
  // {"cmd":"ack"} etc. — bounded string matching, no JSON parser on device
  const char* cmd = strstr(line, "\"cmd\"");
  if (!cmd) return;
  if (strstr(cmd, "ack")) g_cmd_flags |= DGA_CMD_ACK;
  else if (strstr(cmd, "restart")) request_restart();
}

void Comms::respond(WiFiClient& client, const char* status, const char* type,
                    const char* body, size_t body_len) {
  char head[96];
  int hn = snprintf(head, sizeof(head),
                    "HTTP/1.0 %s\r\nContent-Type: %s\r\n"
                    "Content-Length: %u\r\nConnection: close\r\n\r\n",
                    status, type, static_cast<unsigned>(body_len));
  client.write(reinterpret_cast<const uint8_t*>(head), hn);
  client.write(reinterpret_cast<const uint8_t*>(body), body_len);
}

// --------------------------------------------------------------------- UDP
// Two UDP products, both broadcast on 9159:
//   every 10 s — a short announce (who/where the collar is)
//   every telemetry period — a full status frame (the same JSON as /status)
// The companion (Pi dog-agent or any NDJSON listener) just binds the port.
void Comms::push_frame(uint32_t now) {
  if (WiFi.status() != WL_CONNECTED) return;
  uint32_t period = core_->config()
                        .telemetry_period_ms[static_cast<uint8_t>(
                            core_->power_mode())];
  if (period < 1000) period = 1000;
  if (last_frame_ms_ != 0 && now - last_frame_ms_ < period) return;
  last_frame_ms_ = now;

  char frame[640];
  kennel::Event evs[kennel::Telemetry::kMaxEventsPerFrame];
  uint8_t n = 0;
  while (n < kennel::Telemetry::kMaxEventsPerFrame && core_->pop_event(evs[n]))
    ++n;
  size_t fl = kennel::Telemetry::compose_json(
      frame, sizeof(frame), core_->config(), core_->snapshot(), evs, n);
  if (fl == 0) return;
  core_->frame_sent();

  udp_.beginPacket(IPAddress(255, 255, 255, 255), kPortUdp);
  udp_.write(reinterpret_cast<const uint8_t*>(frame), fl);
  udp_.write(reinterpret_cast<const uint8_t*>("\n"), 1);
  udp_.endPacket();
}

void Comms::announce_udp(uint32_t now) {
  if (WiFi.status() != WL_CONNECTED) return;
  if (now - last_announce_ms_ < 10000) return;
  last_announce_ms_ = now;
  char msg[160];
  int n = snprintf(msg, sizeof(msg),
                   "{\"agent\":\"dog-agent-esp32\",\"board\":\"%s\","
                   "\"dog\":\"%s\",\"ip\":\"%s\",\"port\":%u}",
                   DGA_BOARD_NAME, core_->config().dog_id,
                   WiFi.localIP().toString().c_str(), kPortTcp);
  udp_.beginPacket(IPAddress(255, 255, 255, 255), kPortUdp);
  udp_.write(reinterpret_cast<const uint8_t*>(msg), n);
  udp_.endPacket();
}

// --------------------------------------------------------------------- BLE
void Comms::ble_tick(uint32_t now) {
  if (now - last_ble_ms_ < 1000) return;   // once per second at most
  last_ble_ms_ = now;
  if (!ble_ready_) return;

  bool want = core_->state() == kennel::SafetyState::LOST ||
              core_->state() == kennel::SafetyState::EMERGENCY;

  if (want && !ble_on_) {
    // LOST DOG beacon: manufacturer data carries identity + position, so a
    // phone with any BLE scanner app (nRF Connect etc.) can find the dog
    // WITHOUT any companion infrastructure at all. Company id 0xFFFF is the
    // SIG's testing namespace — exactly right for a maker beacon.
    uint8_t data[20];
    data[0] = 0x44; data[1] = 0x47; data[2] = 0x41; data[3] = 0x31;  // "DGA1"
    uint32_t id = 0;
    for (int i = 0; i < 4 && core_->config().dog_id[i]; ++i)
      id = (id << 8) | static_cast<uint8_t>(core_->config().dog_id[i]);
    memcpy(data + 4, &id, 4);
    data[8] = static_cast<uint8_t>(core_->state());
    data[9] = static_cast<uint8_t>(core_->battery().percent());
    int32_t lat = static_cast<int32_t>(core_->snapshot().lat * 1e6);
    int32_t lon = static_cast<int32_t>(core_->snapshot().lon * 1e6);
    memcpy(data + 10, &lat, 4);
    memcpy(data + 14, &lon, 4);
    data[18] = 0;                      // reserved
    data[19] = crc8(data, 19);

    BLEAdvertisementData advData;
    advData.setFlags(BLEAdvFlag::GeneralDisc | BLEAdvFlag::BrEdrNotSupported);
    advData.setName("dog-agent");
    advData.setManufacturerData(0xFFFF, data, sizeof(data));
    BLEAdvertising adv = BLE.getAdvertising();
    adv.setAdvertisementData(advData);
    adv.setType(BLEAdvType::NonConnectable);
    adv.start();
    ble_on_ = true;
  } else if (!want && ble_on_) {
    BLE.stopAdvertising();
    ble_on_ = false;
  }
}

}  // namespace dga
