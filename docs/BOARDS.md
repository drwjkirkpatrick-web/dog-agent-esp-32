# The Four Boards — and the two honorable mentions

"Design it for the four most advanced ESP32s with WiFi and Bluetooth."
As of late 2026, that's this lineup — every chip below has **both radios on
the die** (the ESP32-P4 is an amazing chip with no radio at all, so it isn't
a collar; the ESP32-S2 has WiFi but no Bluetooth, so it isn't either).

## The four

### 1. ESP32-S3 — the flagship (`esp32s3`)
- **CPU**: 2× Xtensa LX7 @ 240 MHz · 512 KB SRAM · optional 8 MB PSRAM
- **Radio**: WiFi 4 (2.4 GHz) + BLE 5 · coded PHY for long-range beacon
- **Extras**: vector instructions (an on-collar tiny ML bark model is a
  realistic v2), native USB
- **FQBN**: `esp32:esp32:esp32s3`
- **Board**: ESP32-S3-DevKitC-1 · guide: [hardware/wiring-esp32-s3.md](../hardware/wiring-esp32-s3.md)

### 2. ESP32-C5 — the newest radio (`esp32c5`)
- **CPU**: RISC-V @ 240 MHz + low-power core · 384 KB SRAM
- **Radio**: **dual-band WiFi 6 (2.4 + 5 GHz)** + BLE · 802.15.4
- **Why it matters**: 5 GHz survives the crowded 2.4 GHz park; Matter-ready
- **FQBN**: `esp32:esp32:esp32c5`
- **Board**: ESP32-C5 dev module · guide: [hardware/wiring-esp32-c5.md](../hardware/wiring-esp32-c5.md)

### 3. ESP32-C6 — the IoT collar (`esp32c6`)
- **CPU**: RISC-V @ 160 MHz + LP core · 512 KB SRAM
- **Radio**: WiFi 6 (2.4 GHz) + BLE 5.3 · **802.15.4 Thread/Zigbee**
- **Why it matters**: the 802.15.4 radio is the seed of a Thread mesh of
  collars and yard sensors — v2 territory, and this chip is ready
- **FQBN**: `esp32:esp32:esp32c6`
- **Board**: ESP32-C6-DevKitC-1 · guide: [hardware/wiring-esp32-c6.md](../hardware/wiring-esp32-c6.md)

### 4. ESP32-C3 — the reflex build (`esp32c3`)
- **CPU**: single RISC-V @ 160 MHz · 400 KB SRAM
- **Radio**: WiFi 4 + BLE 5
- **Why it matters**: tiny, $3, indestructible — the "one job" collar for a
  small dog: falls + fence + panic + beacon
- **FQBN**: `esp32:esp32:esp32c3`
- **Board**: ESP32-C3-DevKitM-1 · guide: [hardware/wiring-esp32-c3.md](../hardware/wiring-esp32-c3.md)

## Honorable mentions

- **ESP32 (classic)** — 2016 silicon with BT Classic and more RAM than a C3.
  Builds clean (`esp32:esp32:esp32`) as the legacy target: proof the core
  doesn't care about fashion.
- **ESP32-S31** — the announced successor flagship: dual-core RISC-V up to
  320 MHz, WiFi 6, **Bluetooth Classic + LE 5.4**, 802.15.4. Its Arduino
  toolchain isn't published yet; `board_map.h` reserves its pin map and
  the docs are ready — the day espressif ships it, this project is already
  compatible in design.

## What changes between boards — and what doesn't

The **kennel core is identical on every chip** — same files, same thresholds,
same drills, same protocol. Only three things vary:

1. **Pins** — `board_map.h`, `#if` on the IDF target
2. **LED** — WS2812 RGB on the C/S devkits, plain LED on classic
3. **Coex/radio flags** — coded-PHY long-range beacon on S3/C5/C6

Feature scaling is **runtime**, not compile-time: the power manager and
scheduler stage down for small builds by themselves (REST turns vitals off;
DEEP runs bursts). A C3 doesn't run "C3 firmware" — it runs the same collar,
staged leaner by the same core.

## Build matrix

```bash
./scripts/build_firmware.sh                    # all five build targets
./scripts/build_firmware.sh esp32c5            # one at a time
```

Tested with arduino-cli 1.6.x + esp32 core 4.0.0. No external libraries —
`Wire`, `WiFi`, `WiFiServer`, `WiFiUDP`, `BLE` (the core's new unified
NimBLE/Bluedroid library), `Preferences`, `ArduinoOTA` are all bundled with
the esp32 core.
