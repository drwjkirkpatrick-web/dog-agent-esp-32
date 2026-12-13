// boards/board_map.h — per-chip pin defaults for the four most advanced
// ESP32s with on-chip WiFi + Bluetooth (plus the classic ESP32 as legacy).
//
// Targets, in power order:
//   ESP32-S3  — dual-core Xtensa LX7 @ 240 MHz, WiFi 4 + BLE 5, vector AI
//   ESP32-C5  — RISC-V @ 240 MHz, dual-band WiFi 6 + BLE, 802.15.4
//   ESP32-C6  — RISC-V @ 160 MHz, WiFi 6 + BLE 5.3, Thread/Zigbee
//   ESP32-C3  — RISC-V @ 160 MHz, WiFi 4 + BLE 5 (budget reflex build)
//   ESP32     — classic dual-core, BT Classic + BLE (legacy compile target)
//   ESP32-S31 — successor flagship (WiFi 6 + BT Classic + LE 5.4, dual-core
//               RISC-V); Arduino toolchain not yet released — map reserved.
//
// Defaults target the Espressif dev modules listed in hardware/. Every pin is
// a #define: adjust here if your board differs. Strapping pins avoided.
#ifndef BOARD_MAP_H
#define BOARD_MAP_H

#if defined(CONFIG_IDF_TARGET_ESP32S3)
  #define DGA_BOARD_NAME       "esp32-s3"
  #define DGA_PIN_SDA         8     // I2C (IMU, HR, fuel gauge)
  #define DGA_PIN_SCL         9
  #define DGA_PIN_GPS_RX      18    // GPS UART
  #define DGA_PIN_GPS_TX      17
  #define DGA_PIN_MIC         4     // ADC1_CH3 — analog mic
  #define DGA_PIN_BATT        5     // ADC1_CH4 — battery divider
  #define DGA_PIN_PANIC       1     // button to GND, internal pullup
  #define DGA_PIN_HAPTIC      2     // optional motor, LEDC PWM
  #define DGA_LED_NEOPIXEL    48    // DevKitC-1 onboard RGB (v1.1)
  #define DGA_LED_SIMPLE      -1
  #define DGA_DUAL_CORE       1
  #define DGA_BLE_RANGE_EXT   1     // BLE 5 coded PHY available

#elif defined(CONFIG_IDF_TARGET_ESP32C5)
  #define DGA_BOARD_NAME       "esp32-c5"
  #define DGA_PIN_SDA         20
  #define DGA_PIN_SCL         21
  #define DGA_PIN_GPS_RX      17
  #define DGA_PIN_GPS_TX      16
  #define DGA_PIN_MIC         2     // ADC
  #define DGA_PIN_BATT        3     // ADC
  #define DGA_PIN_PANIC       4
  #define DGA_PIN_HAPTIC      15
  #define DGA_LED_NEOPIXEL    8     // devkit onboard RGB (verify silk)
  #define DGA_LED_SIMPLE      -1
  #define DGA_DUAL_CORE       0     // HP core + LP core; Arduino uses HP core
  #define DGA_BLE_RANGE_EXT   1

#elif defined(CONFIG_IDF_TARGET_ESP32C6)
  #define DGA_BOARD_NAME       "esp32-c6"
  #define DGA_PIN_SDA         20
  #define DGA_PIN_SCL         21
  #define DGA_PIN_GPS_RX      17
  #define DGA_PIN_GPS_TX      16
  #define DGA_PIN_MIC         2     // ADC1_CH2
  #define DGA_PIN_BATT        3     // ADC1_CH3
  #define DGA_PIN_PANIC       4
  #define DGA_PIN_HAPTIC      15
  #define DGA_LED_NEOPIXEL    8     // C6-DevKitC-1 onboard RGB
  #define DGA_LED_SIMPLE      -1
  #define DGA_DUAL_CORE       0
  #define DGA_BLE_RANGE_EXT   1

#elif defined(CONFIG_IDF_TARGET_ESP32C3)
  #define DGA_BOARD_NAME       "esp32-c3"
  #define DGA_PIN_SDA         5
  #define DGA_PIN_SCL         6
  #define DGA_PIN_GPS_RX      20    // UART1 (UART0 is the USB console)
  #define DGA_PIN_GPS_TX      21
  #define DGA_PIN_MIC         4     // ADC1_CH4
  #define DGA_PIN_BATT        1     // ADC1_CH1
  #define DGA_PIN_PANIC       3
  #define DGA_PIN_HAPTIC      7
  #define DGA_LED_NEOPIXEL    8     // DevKitM-1 onboard RGB
  #define DGA_LED_SIMPLE      -1
  #define DGA_DUAL_CORE       0
  #define DGA_BLE_RANGE_EXT   0     // BLE 4.2-range coded PHY only

#elif defined(CONFIG_IDF_TARGET_ESP32S31)
  // Toolchain not yet published for Arduino; reserved so the core + docs are
  // ready the day espressif ships it. Pin map mirrors the S-series devkit.
  #define DGA_BOARD_NAME       "esp32-s31"
  #define DGA_PIN_SDA         8
  #define DGA_PIN_SCL         9
  #define DGA_PIN_GPS_RX      18
  #define DGA_PIN_GPS_TX      17
  #define DGA_PIN_MIC         4
  #define DGA_PIN_BATT        5
  #define DGA_PIN_PANIC       1
  #define DGA_PIN_HAPTIC      2
  #define DGA_LED_NEOPIXEL    48
  #define DGA_LED_SIMPLE      -1
  #define DGA_DUAL_CORE       1
  #define DGA_BLE_RANGE_EXT   1

#else  // classic ESP32 (Dev Module) — legacy build target
  #define DGA_BOARD_NAME       "esp32-classic"
  #define DGA_PIN_SDA         21
  #define DGA_PIN_SCL         22
  #define DGA_PIN_GPS_RX      16    // UART2 default pins
  #define DGA_PIN_GPS_TX      17
  #define DGA_PIN_MIC         34    // ADC1_CH6, input-only
  #define DGA_PIN_BATT        35    // ADC1_CH7, input-only
  #define DGA_PIN_PANIC       4
  #define DGA_PIN_HAPTIC      25
  #define DGA_LED_NEOPIXEL    -1
  #define DGA_LED_SIMPLE      2     // most devkits' blue LED
  #define DGA_DUAL_CORE       1
  #define DGA_BLE_RANGE_EXT   0
#endif

// Radio feature flags per chip (documented, not all wired in v1)
#if defined(CONFIG_IDF_TARGET_ESP32C5) || defined(CONFIG_IDF_TARGET_ESP32C6)
  #define DGA_HAS_802154 1     // Thread/Zigbee radio present (future mesh)
#else
  #define DGA_HAS_802154 0
#endif

#endif  // BOARD_MAP_H
