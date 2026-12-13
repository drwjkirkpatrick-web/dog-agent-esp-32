// drivers/sensors.h — the acquisition layer.
// One bounded driver per signal source. Every driver PROBES its hardware at
// boot; if the device is absent it feeds a clearly-flagged synthetic signal
// so the entire pipeline runs on a bare devkit with nothing attached.
// Nothing here allocates after begin().
#ifndef DGA_SENSORS_H
#define DGA_SENSORS_H

#include <Arduino.h>
#include <Wire.h>

#include "kennel_config.h"
#include "kennel_types.h"

namespace dga {

// bit flags: which signals are synthetic (reported in telemetry "sim")
enum SimFlags : uint8_t {
  SIM_NONE   = 0,
  SIM_IMU   = 1 << 0,
  SIM_GPS   = 1 << 1,
  SIM_HR    = 1 << 2,
  SIM_MIC   = 1 << 3,
  SIM_BATT  = 1 << 4,
  SIM_TEMP  = 1 << 5,
};

class SensorBus {
 public:
  void begin(uint32_t now);
  uint8_t sim_mask() const { return sim_mask_; }

  // acquisition entry points, called when the scheduler marks a signal due
  bool read_imu(kennel::ImuSample& out, uint32_t now);
  bool read_gps(kennel::GpsFix& out, uint32_t now);       // drains UART first
  bool read_vitals(kennel::VitalSample& out, uint32_t now);
  bool read_mic(kennel::MicWindow& out, uint32_t now);
  bool read_battery(kennel::BatterySample& out, uint32_t now);

 private:
  // ---- NMEA (bounded) --------------------------------------------------
  void nmea_poll(uint32_t now);            // bounded UART drain, keeps 'last'
  void nmea_byte(uint8_t b);               // bounded state-machine char feed

  // ---- synthetic dog (deterministic, so behavior is testable) ---------------
  void synth_imu(kennel::ImuSample& s, uint32_t now);
  void synth_gps(kennel::GpsFix& f, uint32_t now);
  void synth_vitals(kennel::VitalSample& v, uint32_t now);
  void synth_mic(kennel::MicWindow& w, uint32_t now);
  void synth_battery(kennel::BatterySample& b, uint32_t now);

  // ---- driver state (all static-sized) --------------------------------------
  uint8_t  sim_mask_ = SIM_NONE;
  bool     have_mpu_ = false, have_max30102_ = false, have_tmp117_ = false;
  bool     have_max17048_ = false, have_mic_ = false;
  uint32_t begin_ms_ = 0;

  // GPS NMEA parser (bounded: 100-char line buffer)
  HardwareSerial* gps_serial_ = nullptr;
  char     nmea_line_[100];
  uint8_t  nmea_len_ = 0;
  bool     nmea_ready_ = false;
  double   fix_lat_ = 0, fix_lon_ = 0;
  float    fix_speed_ = 0, fix_hdop_ = 0;
  uint8_t  fix_sats_ = 0;
  bool     fix_valid_ = false;
  uint32_t last_gps_ms_ = 0;
};

}  // namespace dga

#endif  // DGA_SENSORS_H
