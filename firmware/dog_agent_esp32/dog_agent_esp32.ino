// dog_agent_esp32.ino — the collar.
//
// ┌──────────────────────────────────────────────────────────────────┐
// │  ESP32 dog-agent: a brainstem, not a cortex.                     │
// │                                                                  │
// │  The Raspberry Pi dog-agent is 46 modules of thinking: maps, ML, │
// │  vet reports. The ESP32 cannot think — so it doesn't try. It     │
// │  runs the Kennel Core: a deterministic, unit-tested reflex layer │
// │  that stages every signal, watches the fence, feels for falls,   │
// │  listens for distress, escalates to humans, and never forgets    │
// │  where home is. The thinking stays on the companion (the Pi      │
// │  dog-agent, Hermes, or any NDJSON listener).                     │
// │                                                                  │
// │  Tasks:  sensors (prio 2) — acquire staged signals, feed the core │
// │          loop()   (prio 1) — WiFi/BLE/OTA/console + watchdog     │
// │  Rules:  no heap after setup(); bounded loops; state in NVS.     │
// └──────────────────────────────────────────────────────────────────┘
#include <Arduino.h>
#include <Preferences.h>

#include "board_map.h"
#include "commands.h"
#include "comms.h"
#include "sensors.h"
#include "kennel_core.h"
#include "selftest.h"

// ---------------------------------------------------------------- globals
kennel::KennelConfig   g_cfg;
kennel::KennelCore     g_core;
kennel::HeartbeatRegistry g_hb;
dga::SensorBus         g_sensors;
dga::Comms             g_comms;
Preferences            g_prefs;

extern volatile uint8_t g_cmd_flags;   // defined in comms.cpp

static uint8_t  g_hb_core = 0, g_hb_sensors = 0, g_hb_comms = 0;
static uint32_t g_last_persist_ms = 0;
static uint8_t  g_persist_state = 0xFF, g_persist_mode = 0xFF;

// ---------------------------------------------------------------- config
static void load_config() {
  kennel::config_default(g_cfg);

  String dog = g_prefs.getString("dog", "");
  if (dog.length() > 0) {
    strncpy(g_cfg.dog_name, dog.c_str(), sizeof(g_cfg.dog_name) - 1);
    // derive a short id from the name: first bytes, hex-safe
    uint32_t id = 0;
    for (size_t i = 0; i < dog.length() && i < 4; ++i)
      id = (id << 8) | static_cast<uint8_t>(dog.c_str()[i]);
    snprintf(g_cfg.dog_id, sizeof(g_cfg.dog_id), "dga-%04x",
             static_cast<unsigned>(id & 0xFFFF));
  }
  float lat = g_prefs.getFloat("home_lat", 0.0f);
  float lon = g_prefs.getFloat("home_lon", 0.0f);
  float rad = g_prefs.getFloat("home_radius", 0.0f);
  if (lat != 0.0f || lon != 0.0f) {
    g_cfg.home.lat = lat;
    g_cfg.home.lon = lon;
  }
  if (rad > 10.0f) g_cfg.home.radius_m = rad;
}

// ---------------------------------------------------------------- persist
static void persist_state(uint32_t now) {
  kennel::KennelCore::Persist p;
  g_core.make_persist(p);
  g_prefs.putBytes("state", &p, sizeof(p));
  g_last_persist_ms = now;
  g_persist_state = static_cast<uint8_t>(g_core.state());
  g_persist_mode = static_cast<uint8_t>(g_core.power_mode());
}

static void restore_state() {
  kennel::KennelCore::Persist p;
  size_t len = g_prefs.getBytes("state", &p, sizeof(p));
  if (len != sizeof(p) || p.magic != kennel::KennelCore::kPersistMagic) return;
  uint32_t crc = p.crc;
  p.crc = 0;
  uint32_t check = kennel::Telemetry::fletcher32(
      reinterpret_cast<const uint8_t*>(&p), sizeof(p) - sizeof(uint32_t));
  p.crc = crc;
  if (check == crc) g_core.restore_persist(p, millis());
}

// ---------------------------------------------------------------- sensors
// The acquisition loop: one pass every 10 ms, every signal collected only
// when its staged slot is due, core ticked at 10 Hz.
static void sensor_task(void*) {
  kennel::ImuSample imu;
  kennel::GpsFix gps;
  kennel::VitalSample vit;
  kennel::MicWindow mic;
  kennel::BatterySample bat;
  uint32_t last_tick = 0;

  for (;;) {
    uint32_t now = millis();
    uint8_t mask = g_core.scheduler().due_mask(now);

    if (mask & (1u << static_cast<uint8_t>(kennel::Signal::IMU))) {
      g_sensors.read_imu(imu, now);
      g_core.on_imu(imu);
    }
    if (mask & (1u << static_cast<uint8_t>(kennel::Signal::GPS))) {
      g_sensors.read_gps(gps, now);
      g_core.on_gps(gps, now);
    }
    if (mask & (1u << static_cast<uint8_t>(kennel::Signal::VITALS))) {
      g_sensors.read_vitals(vit, now);
      g_core.on_vitals(vit, now);
    }
    if (mask & (1u << static_cast<uint8_t>(kennel::Signal::MIC))) {
      g_sensors.read_mic(mic, now);
      g_core.on_mic(mic);
    }
    if (mask & (1u << static_cast<uint8_t>(kennel::Signal::BATTERY))) {
      g_sensors.read_battery(bat, now);
      g_core.on_battery(bat, now);
    }

    g_core.on_panic_raw(digitalRead(DGA_PIN_PANIC) == LOW, now);

    if (now - last_tick >= 100) {
      last_tick = now;
      // apply commands raised by the comms task (single applier: this task)
      if (g_cmd_flags & DGA_CMD_ACK) {
        g_cmd_flags &= ~DGA_CMD_ACK;
        g_core.ack(now);
      }
      g_core.tick(now);
      g_hb.beat(g_hb_core, now);   // proof the core actually ticked

      // persist on meaningful change, or every 10 minutes
      uint8_t st = static_cast<uint8_t>(g_core.state());
      uint8_t md = static_cast<uint8_t>(g_core.power_mode());
      if ((st != g_persist_state || md != g_persist_mode) ||
          now - g_last_persist_ms > 600000) {
        persist_state(now);
      }
    }

    g_hb.beat(g_hb_sensors, now);
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ---------------------------------------------------------------- LED
// Blink grammar — a human should be able to read the collar across a room.
//   SAFE:      slow single pulse
//   CAUTION:   double pulse
//   ALERT:     quick triple pulse
//   LOST:      SOS
//   EMERGENCY: fast strobe
static void led_set(uint8_t r, uint8_t g, uint8_t b) {
#if DGA_LED_NEOPIXEL >= 0
  neopixelWrite(DGA_LED_NEOPIXEL, r, g, b);
#else
  digitalWrite(DGA_LED_SIMPLE, (r + g + b) > 382 ? HIGH : LOW);
#endif
}

static void led_pattern(uint32_t now) {
  using kennel::SafetyState;
  uint32_t t = now % 4000;
  uint8_t r = 0, g = 0, b = 0;
  switch (g_core.state()) {
    case SafetyState::BOOT:
      b = (t % 600 < 300) ? 40 : 0;
      break;
    case SafetyState::SAFE:
      g = (t % 4000 < 120) ? 24 : 0;                 // lazy green heartbeat
      break;
    case SafetyState::CAUTION:
      if (t % 1600 < 100 || (t % 1600 > 300 && t % 1600 < 400)) b = 60;
      break;
    case SafetyState::ALERT:
      if (t % 800 < 80 || (t % 800 > 160 && t % 800 < 240) ||
          (t % 800 > 320 && t % 800 < 400)) r = 90;
      break;
    case SafetyState::LOST:                          // ... --- ... in amber
      if (t < 2200) {                               // three dots
        r = g = 80;
        uint32_t m = t % 700;
        if (m > 150) r = g = 0;
      } else if (t < 3200) {                        // three dashes
        r = g = 80;
      } else {                                       // three dots again
        r = g = 80;
        uint32_t m = (t - 3200) % 700;
        if (m > 150) r = g = 0;
      }
      break;
    case SafetyState::EMERGENCY:
      r = (now % 150 < 75) ? 160 : 0;                // hard red strobe
      break;
  }
  led_set(r, g, b);
}

// ---------------------------------------------------------------- console
static void console_line(char* line) {
  if (memcmp(line, "info", 4) == 0) {
    const kennel::Snapshot& s = g_core.snapshot();
    Serial.printf(
        "dog-agent [%s] state=%s mode=%s batt=%.1f%% (%.2fV, ~%.1fh) "
        "steps=%lu hr=%.0f temp=%.1f fix=%d sim=0x%02x\n",
        DGA_BOARD_NAME, kennel::state_name(g_core.state()),
        kennel::mode_name(g_core.power_mode()), s.batt_pct, s.batt_v,
        s.hours_left, static_cast<unsigned long>(s.steps), s.hr, s.temp,
        s.fix, g_sensors.sim_mask());
    Serial.printf("pos %.6f,%.6f esc=%d lvl=%d\n", s.lat, s.lon,
                  g_core.escalation().active() ? g_core.escalation().level() : 0,
                  g_core.escalation().level());
  } else if (memcmp(line, "ack", 3) == 0) {
    g_core.ack(millis());
    Serial.println("acknowledged");
  } else if (memcmp(line, "selftest", 8) == 0) {
    kennel::SelfTestRunner st;
    st.run([](void*, const char* l) { Serial.println(l); }, nullptr);
  } else if (memcmp(line, "wifi ", 5) == 0) {
    char ssid[40] = {0}, pass[64] = {0};
    if (sscanf(line + 5, "%39s %63s", ssid, pass) == 2) {
      g_prefs.putString("ssid", ssid);
      g_prefs.putString("pass", pass);
      Serial.println("saved — restarting");
      delay(500);
      ESP.restart();
    } else {
      Serial.println("usage: wifi <ssid> <pass>");
    }
  } else if (memcmp(line, "home ", 5) == 0) {
    double lat, lon;
    float rad;
    if (sscanf(line + 5, "%lf %lf %f", &lat, &lon, &rad) >= 2) {
      g_prefs.putFloat("home_lat", static_cast<float>(lat));
      g_prefs.putFloat("home_lon", static_cast<float>(lon));
      if (rad > 10) g_prefs.putFloat("home_radius", rad);
      Serial.println("home saved — restarting");
      delay(500);
      ESP.restart();
    } else {
      Serial.println("usage: home <lat> <lon> [radius_m]");
    }
  } else if (memcmp(line, "restart", 7) == 0) {
    ESP.restart();
  } else if (memcmp(line, "help", 4) == 0 || line[0] == 0) {
    Serial.println("commands: info | ack | selftest | wifi <ssid> <pass> | "
                   "home <lat> <lon> [radius] | restart");
  } else {
    Serial.println("? (help for commands)");
  }
}

static void console_poll() {
  static char line[96];
  static uint8_t n = 0;
  while (Serial.available()) {
    char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') {
      line[n] = 0;
      if (n > 0) console_line(line);
      n = 0;
    } else if (n < sizeof(line) - 1) {
      line[n++] = c;
    }
  }
}

// ---------------------------------------------------------------- boot
void setup() {
  Serial.begin(115200);
  delay(200);

  pinMode(DGA_PIN_PANIC, INPUT_PULLUP);
  pinMode(DGA_PIN_HAPTIC, OUTPUT);
  digitalWrite(DGA_PIN_HAPTIC, LOW);
#if DGA_LED_SIMPLE >= 0
  pinMode(DGA_LED_SIMPLE, OUTPUT);
#endif
  analogReadResolution(12);

  g_prefs.begin("dogagent", false);
  load_config();

  uint32_t now = millis();
  g_core.setup(g_cfg, now);
  restore_state();
  g_sensors.begin(now);

  Serial.printf("\n\x1b[1mdog-agent-esp32\x1b[0m [%s] core=%s %s\n",
                DGA_BOARD_NAME, "kennel v1.0", g_cfg.dog_name);
  Serial.printf("sensors: imu=%s gps=%s hr=%s temp=%s batt=%s mic=%s "
                "(synthetic flagged 0x%02x)\n",
                g_sensors.sim_mask() & dga::SIM_IMU ? "sim" : "MPU6050",
                g_sensors.sim_mask() & dga::SIM_GPS ? "sim" : "UART-NMEA",
                g_sensors.sim_mask() & dga::SIM_HR ? "sim" : "MAX30102",
                g_sensors.sim_mask() & dga::SIM_TEMP ? "sim" : "TMP117",
                g_sensors.sim_mask() & dga::SIM_BATT ? "sim" : "MAX17048/ADC",
                g_sensors.sim_mask() & dga::SIM_MIC ? "sim" : "analog",
                g_sensors.sim_mask());

  // Kennel drills: hold PANIC while powering on → results over serial.
  if (digitalRead(DGA_PIN_PANIC) == LOW) {
    Serial.println("\n*** PANIC held at boot — running kennel selftest ***\n");
    kennel::SelfTestRunner st;
    kennel::SelfTestRunner::Result r =
        st.run([](void*, const char* l) { Serial.println(l); }, nullptr);
    Serial.printf("\n*** %d passed, %d failed — booting collar anyway ***\n\n",
                  r.passed, r.failed);
  }

  g_hb_core = g_hb.register_task("core");
  g_hb_sensors = g_hb.register_task("sensors");
  g_hb_comms = g_hb.register_task("comms");
  g_hb.beat(g_hb_core, millis());
  g_hb.beat(g_hb_comms, millis());

  g_comms.begin(&g_core, &g_prefs);
  Serial.println(g_comms.ap_mode()
                    ? "no WiFi saved — provisioning portal: connect to the "
                      "dog-agent AP, then http://192.168.4.1/setup"
                    : "comms up: TCP 9158, UDP 9159, OTA armed");

  xTaskCreatePinnedToCore(sensor_task, "sensors", 8192, nullptr, 2, nullptr,
#if DGA_DUAL_CORE
                           1
#else
                           0
#endif
  );
  g_last_persist_ms = millis();
}

// -------------------------------------------------------------- comms loop
void loop() {
  uint32_t now = millis();
  g_comms.tick(now);
  console_poll();
  led_pattern(now);

  // software watchdog: every producer task must check in, or the whole
  // brainstem elects a fresh start rather than pretend to guard the dog.
  if (!g_hb.all_fresh(now, 15000)) {
    Serial.println("WATCHDOG: task went stale — restarting");
    g_prefs.end();
    delay(100);
    ESP.restart();
  }
  g_hb.beat(g_hb_comms, now);
  delay(10);
}
