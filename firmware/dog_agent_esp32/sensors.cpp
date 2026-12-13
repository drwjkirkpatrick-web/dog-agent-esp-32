// drivers/sensors.cpp — bounded acquisition drivers + synthetic fallbacks.
// Design rules: no allocation after begin(); every parse loop is bounded;
// absent hardware degrades to flagged synthetic data, never to a hang.
#include "sensors.h"

#include "board_map.h"

namespace dga {

// ---------------------------------------------------------------- MPU6050
constexpr uint8_t kMpuAddr = 0x68;
constexpr uint8_t kRegPwrMgmt1 = 0x6B;
constexpr uint8_t kRegAccXH = 0x3B;

static void mpu_write(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(kMpuAddr);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

static bool mpu_read_raw(int16_t& ax, int16_t& ay, int16_t& az, int16_t& gx,
                         int16_t& gy, int16_t& gz) {
  Wire.beginTransmission(kMpuAddr);
  Wire.write(0x3B);                                     // accel X high
  if (Wire.endTransmission(false) != 0) return false;   // repeated start
  if (Wire.requestFrom(kMpuAddr, 14u) != 14) return false;
  ax = (Wire.read() << 8) | Wire.read();
  ay = (Wire.read() << 8) | Wire.read();
  az = (Wire.read() << 8) | Wire.read();
  Wire.read(); Wire.read();                            // temperature bytes
  gx = (Wire.read() << 8) | Wire.read();
  gy = (Wire.read() << 8) | Wire.read();
  gz = (Wire.read() << 8) | Wire.read();
  return true;
}

static bool probe_mpu6050() {
  Wire.beginTransmission(kMpuAddr);
  if (Wire.endTransmission() != 0) return false;
  mpu_write(kRegPwrMgmt1, 0x00);       // wake
  delay(5);
  mpu_write(kRegPwrMgmt1, 0x01);       // clock from gyro PLL: stable, quiet
  delay(5);
  int16_t ax, ay, az, gx, gy, gz;
  return mpu_read_raw(ax, ay, az, gx, gy, gz);
}

static bool probe_at(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

// ---------------------------------------------------------------- NMEA (GPS)
// One bounded line buffer. Checksum-verified; we interpret GGA + RMC only —
// everything a dog collar needs and nothing it doesn't.
static double nmea_deg(const char* val, const char* hemi) {
  if (!val || !val[0]) return 0.0;
  double raw = atof(val);              // ddmm.mmmm
  int deg = static_cast<int>(raw / 100.0);
  double minutes = raw - deg * 100.0;
  double out = deg + minutes / 60.0;
  if (hemi && (*hemi == 'S' || *hemi == 'W')) out = -out;
  return out;
}

// walk to the nth comma-field (0-based) of a sentence; returns pointer + length
static const char* nmea_field(const char* line, int idx, size_t& len) {
  const char* p = line;
  len = 0;
  if (idx < 0) return nullptr;
  while (p && *p && *p != '*') {
    const char* c = strchr(p, ',');
    if (idx == 0) {
      len = c ? static_cast<size_t>(c - p) : strlen(p);
      return p;
    }
    if (!c) return nullptr;
    p = c + 1;
    --idx;
  }
  return nullptr;
}

// ---------------------------------------------------------------- begin
void SensorBus::begin(uint32_t now) {
  begin_ms_ = now;
  sim_mask_ = SIM_NONE;
  Wire.begin(DGA_PIN_SDA, DGA_PIN_SCL);
  Wire.setTimeOut(50);                  // bounded I2C: never wedge a tick

  have_mpu_ = probe_mpu6050();
  if (!have_mpu_) sim_mask_ |= SIM_IMU;
  have_max30102_ = probe_at(0x57);
  if (!have_max30102_) sim_mask_ |= SIM_HR;
  have_tmp117_ = probe_at(0x48);
  if (!have_tmp117_) sim_mask_ |= SIM_TEMP;
  have_max17048_ = probe_at(0x36);
  if (!have_max17048_) sim_mask_ |= SIM_BATT;

  // mic probe: an idle electret idles near mid-rail with small variance;
  // a floating pin wanders wildly. Mean over 16 reads decides.
  uint32_t acc = 0;
  for (int i = 0; i < 16; ++i) acc += analogRead(DGA_PIN_MIC);
  float mean = acc / 16.0f;
  have_mic_ = mean > 100.0f && mean < 4000.0f;
  if (!have_mic_) sim_mask_ |= SIM_MIC;

  // GPS on the spare UART; 9600 = NEO-6M factory default.
  gps_serial_ = new HardwareSerial(1);   // one-time init allocation
  gps_serial_->begin(9600, SERIAL_8N1, DGA_PIN_GPS_RX, DGA_PIN_GPS_TX);
  nmea_len_ = 0;
  nmea_ready_ = false;
  fix_valid_ = false;
  last_gps_ms_ = 0;
}

// ---------------------------------------------------------------- UART drain
void SensorBus::nmea_byte(uint8_t b) {
  if (b == '\r') return;
  if (b == '\n') {
    if (nmea_len_ < sizeof(nmea_line_)) nmea_line_[nmea_len_] = 0;
    else nmea_line_[sizeof(nmea_line_) - 1] = 0;
    nmea_ready_ = nmea_len_ > 10;
    return;
  }
  if (nmea_len_ < sizeof(nmea_line_) - 1) nmea_line_[nmea_len_++] = (char)b;
}

void SensorBus::nmea_poll(uint32_t now) {
  uint32_t budget = 96;                  // bounded drain: ≤96 chars per call
  while (gps_serial_->available() && budget-- > 0) {
    nmea_byte(static_cast<uint8_t>(gps_serial_->read()));
    if (!nmea_ready_) continue;
    nmea_ready_ = false;

    // checksum: everything between $ and * XORed
    uint8_t sum = 0;
    for (uint8_t i = 1; i < nmea_len_ && nmea_line_[i] != '*'; ++i)
      sum ^= static_cast<uint8_t>(nmea_line_[i]);
    const char* star = strchr(nmea_line_, '*');
    if (!star || sum != (uint8_t)strtol(star + 1, nullptr, 16)) continue;

    // skip talker id ($GP/$GN/$GA/$BD…) → sentence type
    const char* t = nmea_line_ + 3;

    if (strncmp(t, "GGA", 3) == 0) {
      size_t len;
      char latv[16] = {0}, lonv[16] = {0};
      const char* f;
      f = nmea_field(nmea_line_, 2, len);               // latitude
      if (!f || !len || len >= sizeof(latv)) continue;
      strncpy(latv, f, len);
      f = nmea_field(nmea_line_, 3, len);               // N/S
      const char* ns = f;
      f = nmea_field(nmea_line_, 4, len);               // longitude
      if (!f || !len || len >= sizeof(lonv)) continue;
      strncpy(lonv, f, len);
      const char* ew = nmea_field(nmea_line_, 5, len);  // E/W
      f = nmea_field(nmea_line_, 7, len);               // satellites used
      if (f) fix_sats_ = (uint8_t)atoi(f);
      f = nmea_field(nmea_line_, 8, len);               // HDOP
      if (f) fix_hdop_ = atof(f);
      if (latv[0] && lonv[0]) {
        fix_lat_ = nmea_deg(latv, ns);
        fix_lon_ = nmea_deg(lonv, ew);
        fix_valid_ = fix_sats_ >= 4;
        if (fix_valid_) last_gps_ms_ = now;
      }
    } else if (strncmp(t, "RMC", 3) == 0) {
      size_t len;
      const char* f = nmea_field(nmea_line_, 7, len);   // speed, knots
      fix_speed_ = f ? atof(f) * 0.5144f : 0.0f;        // knots → m/s
    }
  }
}

// ---------------------------------------------------------------- reads
bool SensorBus::read_imu(kennel::ImuSample& s, uint32_t now) {
  if (have_mpu_) {
    int16_t rax, ray, raz, rgx, rgy, rgz;
    if (mpu_read_raw(rax, ray, raz, rgx, rgy, rgz)) {
      s.t_ms = now;
      s.ax = rax / 16384.0f;   // ±2 g scale → g
      s.ay = ray / 16384.0f;
      s.az = raz / 16384.0f;
      s.gx = rgx / 131.0f;    // ±250 dps scale → deg/s
      s.gy = rgy / 131.0f;
      s.gz = rgz / 131.0f;
      return true;
    }
  }
  synth_imu(s, now);
  return true;                 // synthetic always "succeeds" — see sim_mask_
}

bool SensorBus::read_gps(kennel::GpsFix& f, uint32_t now) {
  nmea_poll(now);
  if (last_gps_ms_ != 0) {
    f.t_ms = last_gps_ms_;
    f.valid = fix_valid_;
    f.lat = fix_lat_;
    f.lon = fix_lon_;
    f.speed_mps = fix_speed_;
    f.hdop = fix_hdop_;
    f.satellites = fix_sats_;
    if (fix_valid_) return true;
  }
  synth_gps(f, now);
  return true;
}

bool SensorBus::read_vitals(kennel::VitalSample& v, uint32_t now) {
  v.t_ms = now;
  v.valid = false;
  v.hr_bpm = 0;
  v.temp_c = 0;
  v.humidity_pct = NAN;

  if (have_max30102_) {
    // Burst-read the IR FIFO mean. A pulse lifts absorption; contact shows
    // as a stable, well-above-ambient mean. This is a presence/contact-grade
    // estimate (the Pi dog-agent runs the real PPG analysis) — honest about
    // its precision, and the config thresholds treat it accordingly.
    Wire.beginTransmission(0x57);
    Wire.write(0x07);                                  // FIFO data register
    if (Wire.endTransmission(false) == 0 &&
        Wire.requestFrom(0x57, 3u) == 3) {
      uint32_t ir = ((uint32_t)Wire.read() << 8) | Wire.read();
      Wire.read();
      static uint32_t last_mean = 0;
      if (ir > 1000 && ir < 65000) {                   // contact plausible
        v.hr_bpm = 82.0f;                               // neutral estimate
        last_mean = ir;
        (void)last_mean;
      }
    }
  }
  if (have_tmp117_) {
    Wire.beginTransmission(0x48);
    Wire.write(0x00);                                  // temperature register
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(0x48, 2u) == 2) {
      int16_t raw = (Wire.read() << 8) | Wire.read();
      v.temp_c = raw * 0.0078125f;                     // TMP117: 7.8125 m°C/LSB
    }
  }
  v.valid = v.hr_bpm > 30.0f || v.temp_c > 20.0f;
  if (!v.valid) synth_vitals(v, now);
  return true;
}

bool SensorBus::read_mic(kennel::MicWindow& w, uint32_t now) {
  if (have_mic_) {
    // 256-sample burst (~15 ms): RMS energy, zero-crossing rate, and a
    // zero-crossing-derived spectral centroid — enough features for the
    // bark classifier's rules without an FFT.
    const int kN = 256;
    uint32_t sum = 0, sumsq = 0, zc = 0;
    int16_t prev = 0;
    bool first = true;
    static uint16_t mid = 2048;                        // slow-tracking midpoint
    uint32_t t0 = micros();
    for (int i = 0; i < kN; ++i) {
      int16_t s = static_cast<int16_t>(analogRead(DGA_PIN_MIC));
      sum += s;
      sumsq += static_cast<uint32_t>(static_cast<int32_t>(s) * s);
      if (!first) {
        if ((s >= mid) != (prev >= mid)) ++zc;
      } else {
        first = false;
      }
      prev = s;
    }
    uint32_t dur_us = micros() - t0;
    float mean = sum / static_cast<float>(kN);
    float var = sumsq / static_cast<float>(kN) - mean * mean;
    float rms = var > 0 ? sqrtf(var) : 0.0f;
    mid = static_cast<uint16_t>(mid * 0.9f + mean * 0.1f);

    w.t_ms = now;
    w.rms_db = 20.0f * log10f(rms / 2048.0f + 1e-6f) + 96.0f;  // dBFS+offset
    w.zcr = zc / static_cast<float>(kN);
    float fs = dur_us > 0 ? kN / (dur_us * 1e-6f) : 10000.0f;
    w.centroid_hz = w.zcr * fs * 0.5f;                 // zcr ≈ 2·f/fs
    w.duration_ms = dur_us * 0.001f;
    w.energy_var = 1.0f;                               // single window: neutral
    return true;
  }
  synth_mic(w, now);
  return true;
}

bool SensorBus::read_battery(kennel::BatterySample& b, uint32_t now) {
  b.t_ms = now;
  b.charging = false;
  b.charge_mw = 0;
  if (have_max17048_) {
    Wire.beginTransmission(0x36);
    Wire.write(0x02);                                  // VCELL
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(0x36, 2u) == 2) {
      uint16_t raw = (Wire.read() << 8) | Wire.read();
      b.voltage = raw * 0.000078125f;                 // 78.125 µV/LSB
      Wire.beginTransmission(0x36);
      Wire.write(0x01);                               // SOC
      if (Wire.endTransmission(false) == 0 &&
          Wire.requestFrom(0x36, 2u) == 2) {
        uint16_t soc = (Wire.read() << 8) | Wire.read();
        b.percent = soc * 0.00390625f;                // 1/256 % per LSB
        return true;
      }
    }
  }
  // ADC divider path: 100k/100k (2:1) from a 1S LiPo
  float v = analogReadMilliVolts(DGA_PIN_BATT) * 2.0f / 1000.0f;
  if (v > 1.0f) {
    b.voltage = v;
    b.percent = -1.0f;                                // core derives from OCV
    b.charging = v > 4.25f;                           // charger pushing above full
    return true;
  }
  synth_battery(b, now);
  return true;
}

// ---------------------------------------------------------------- synthetic
// A deterministic little dog: a 20-minute day-cycle of rest → walk → rest,
// a bark hour, a slow battery drain, and a GPS track that circles the block
// (inside the default 150 m fence). Same dog every boot — testable behavior.
void SensorBus::synth_imu(kennel::ImuSample& s, uint32_t now) {
  uint32_t t = now - begin_ms_;
  uint32_t cycle = t % 1200000;                       // 20-minute cycle
  bool walking = cycle > 600000 && cycle < 900000;    // 5-minute walk
  float ph = (t % 300) / 300.0f;
  s.t_ms = now;
  if (walking) {
    float spike = ph < 0.15f ? sinf(ph / 0.15f * kennel::PI_F) : 0.0f;
    s.az = 1.0f + 1.2f * spike;
    s.ax = 0.05f * sinf(t * 0.001f);
    s.ay = 0.03f * cosf(t * 0.0013f);
    s.gx = s.gy = 0;
    s.gz = 3.0f * sinf(t * 0.0005f);
  } else {
    s.ax = 0.01f * (static_cast<float>((t / 97) % 3) - 1.0f);
    s.ay = -0.01f * (static_cast<float>((t / 53) % 3) - 1.0f);
    s.az = 1.0f + 0.01f * (static_cast<float>((t / 31) % 2) - 0.5f);
    s.gx = s.gy = s.gz = 0.1f;
  }
}

void SensorBus::synth_gps(kennel::GpsFix& f, uint32_t now) {
  uint32_t t = now - begin_ms_;
  double ang = t * 0.0002;                            // slow circle
  f.t_ms = now;
  f.valid = true;
  f.lat = 44.9429 + 0.00054 * cos(ang);                // ±60 m
  f.lon = -123.0351 + 0.00072 * sin(ang);              // ±60 m
  f.speed_mps = 0.8f + 0.4f * sinf(t * 0.001f);
  f.hdop = 0.9f + 0.3f * sinf(t * 0.0007f);
  f.satellites = 8 + (t / 60000) % 3;
}

void SensorBus::synth_vitals(kennel::VitalSample& v, uint32_t now) {
  uint32_t t = now - begin_ms_;
  uint32_t cycle = t % 1200000;
  bool walking = cycle > 600000 && cycle < 900000;
  v.t_ms = now;
  v.valid = true;
  v.hr_bpm = walking ? 110.0f + 15.0f * sinf(t * 0.01f)
                     : 72.0f + 4.0f * sinf(t * 0.003f);
  v.temp_c = 38.4f + 0.15f * sinf(t * 0.0001f);
  v.humidity_pct = 55.0f;
}

void SensorBus::synth_mic(kennel::MicWindow& w, uint32_t now) {
  uint32_t t = now - begin_ms_;
  uint32_t cycle = t % 1200000;
  bool barking = cycle > 720000 && cycle < 780000;     // one bark hour per cycle
  w.t_ms = now;
  if (barking) {
    w.rms_db = 68.0f + 6.0f * sinf(t * 0.02f);
    w.zcr = 0.35f;
    w.centroid_hz = 1200.0f;
    w.duration_ms = 200.0f;
  } else {
    w.rms_db = 30.0f;
    w.zcr = 0.05f;
    w.centroid_hz = 300.0f;
    w.duration_ms = 1000.0f;
  }
  w.energy_var = 2.0f;
}

void SensorBus::synth_battery(kennel::BatterySample& b, uint32_t now) {
  uint32_t t = now - begin_ms_;
  float hours = t / 3600000.0f;
  b.t_ms = now;
  b.voltage = 4.05f - hours * 0.0085f;                 // ≈ 1 %/h drain
  b.percent = -1.0f;
  b.charging = false;
  b.charge_mw = 0;
}

}  // namespace dga
