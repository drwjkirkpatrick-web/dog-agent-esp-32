# Project State: Dog Agent ESP-32 (Kennel Core)

> **Last updated:** 2026-12-12
> **Current phase:** build
> **Overall health:** green

---

## 1. Goal (1–2 sentences)
Port the Raspberry Pi dog-agent's soul to an ESP32 collar: a very stable
core program ("kennel core") running staged/cycled signals for the four most
advanced ESP32s with WiFi + Bluetooth (S3, C5, C6, C3), with the heavy
intelligence left to the companion.

## 2. Current Status
### Done
- [x] Kennel Core: 15 pure-C++ modules (scheduler, FSM, geofence, fall, bark,
      gait, dead reckoning, vitals, power, battery, escalation, telemetry,
      heartbeat, ring, facade) — zero platform deps
- [x] Host tests: 359 assertions + 14/14 selftest drills green (`make test`)
- [x] Virtual dog day sim: 69 frames, 0 bad CRC, 0 heap allocations after
      freeze (`make sim`)
- [x] On-device selftest (hold PANIC at boot) — same drills on hardware
- [x] Firmware: drivers w/ probe + synthetic fallback, comms (TCP 9158,
      UDP 9159, AP provisioning portal, BLE lost-dog beacon, OTA), pin map
      for S3/C5/C6/C3/classic/S31-reserved
- [x] Docs: ARCHITECTURE, STAGED_SIGNALS, PROTOCOL, BOARDS + README
- [x] Found + fixed real core bugs via drills (FSM event flood, escalation
      restart, state leak across setup, DEEP-mode oscillation, rate-limiter
      first-event block, cadence halving)
- [x] Four hardware wiring guides (subagent wave, one file each)
- [x] **Firmware compiles for ALL targets** (arduino-cli 1.6 + esp32 core
      4.0.0, PartitionScheme=no_fs → 2 MB OTA slots): S3 66%, C5 83%,
      C6 81%, C3 73%, classic 90%; RAM 16–24%

### In Progress
- [ ] GitHub repo creation + push to main

### Not Started
- [ ] On-hardware validation (no ESP32 attached to the Jetson today)

## 3. Architecture & Key Decisions
| Decision | Rationale | Date |
|---|---|---|
| HAL-separated pure C++ core | same files test on host + all chips; 359 asserts prove logic without hardware | 2026-12-12 |
| Staged signal scheduler | the "cycled/staged" constraint became the architecture (see docs/STAGED_SIGNALS.md) | 2026-12-12 |
| Synthetic-dog fallback in drivers | firmware runs fully on a bare devkit; sensors added incrementally | 2026-12-12 |
| Zero external Arduino libs | only bundled core libs — builds anywhere the esp32 core builds | 2026-12-12 |
| Thresholds ported from Pi dog-agent v5.0 | both agents judge the same dog the same way | 2026-12-12 |
| UDP broadcast telemetry (no MQTT lib) | no connection state, no broker, no dependency | 2026-12-12 |

## 4. Blockers & Risks
- **Risk:** arduino-esp32 4.0.0 API drift (server accept(), BLE coexistence) —
  being verified by the target builds.
- **Risk:** no physical ESP32 attached to the Jetson — on-device validation
  deferred to Walker's bench (selftest mode exists for exactly this).

## 5. Next Step (only ONE)
> **Next:** Walker's bench validation — flash a board, run the PANIC-at-boot
> drills, provision WiFi, watch a synthetic dog day on UDP 9159.

## 6. Environment & Tooling Notes
- Host build: g++ 11.4, `make test` / `make sim`
- Firmware: arduino-cli 1.6.0 at `~/tools/arduino-cli/arduino-cli`,
  esp32 core 4.0.0, `scripts/build_firmware.sh` (uses
  `PartitionScheme=no_fs` — WiFi+BLE+OTA need the 2 MB OTA app slots)
- Sketch is FLAT (Arduino compiles only sketch-root .cpp; subfolder sources
  are silently skipped by the linker)
- BLE: esp32 core 4.x unified library — `#include <BLE.h>`, `BLE.begin()`
  (the old `BLEDevice.h` API is gone in core 4)
- Parent project: ~/projects/dog-agent (Python, Pi) — thresholds ported from it

## 7. Recent Session Log
- 2026-12-12: built kennel core, 359 asserts + 14 drills green, sim day clean;
  firmware written; flattened sketch; 5-target compile green; docs + 4 wiring
  guides done; repo created on GitHub.

## 8. References
- Architecture: docs/ARCHITECTURE.md
- Parent: https://github.com/drwjkirkpatrick-web/dog-agent
