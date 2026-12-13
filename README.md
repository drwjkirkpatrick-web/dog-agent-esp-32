# 🐕 Dog Agent ESP-32 — The Kennel Core

[![Version](https://img.shields.io/badge/version-1.0-brightgreen?style=for-the-badge&logo=github)](https://github.com/drwjkirkpatrick-web/dog-agent-esp-32)
[![Targets](https://img.shields.io/badge/targets-S3%20%C2%B7%20C5%20%C2%B7%20C6%20%C2%B7%20C3-success?style=for-the-badge&logo=espressif)](https://github.com/drwjkirkpatrick-web/dog-agent-esp-32)
[![Tests](https://img.shields.io/badge/tests-359%20asserts%20%2B%2014%20drills-critical?style=for-the-badge&logo=checkmarx)](https://github.com/drwjkirkpatrick-web/dog-agent-esp-32)
[![License](https://img.shields.io/badge/license-MIT-blue?style=for-the-badge)](./LICENSE)

**The Raspberry Pi dog-agent is the cortex. This is the brainstem.**

The original [dog-agent](https://github.com/drwjkirkpatrick-web/dog-agent) runs 46 Python modules — maps, ML bark models, vet reports — on a Raspberry Pi. An ESP32 has ~500 KB of RAM and no business thinking that hard. So it doesn't try. It runs the **Kennel Core**: a tiny, deterministic reflex layer that stages every signal, watches the fence, feels for falls, hears distress, escalates to humans, and never, ever panics.

```
        ┌──────────────┐   telemetry    ┌──────────────────┐
        │  ESP32 collar │ ────────────▶ │  companion        │
        │  KENNEL CORE  │  JSON frames   │  Pi dog-agent /   │
        │  (reflexes)   │ ◀────────────  │  Hermes / laptop  │
        └──────────────┘  acks + config └──────────────────┘
```

---

## ✨ What the Kennel Core does

**One stable core program, staged signals, as much as the chip allows:**

- **Staged signal cycling** — IMU, GPS, vitals, mic, battery, and telemetry each run on their own duty cycle, and the cycle stretches with rest. Sensors take turns; SAFETY-stage signals always run.
- **Safety state machine** — `SAFE ⇄ CAUTION ⇄ ALERT`, plus `LOST` (geofence escape) and `EMERGENCY` (panic button, severe fall, critical vitals, heat stroke). Escalations instant, de-escalations held 60 s.
- **Fall detection** — arms on a ≥3 g impact, confirms via 8 s of stillness, upgrades on ≥4.5 g or an upside-down pose, and **suppresses when the previous second looked like play** (variance > 2 g²).
- **Geofence + GPS spoof rejection** — haversine distance from home, 3-fix escape debounce, and implied-motion sanity (>30 m/s means the fix is a lie, not your dog).
- **Bark classification** — the Pi project's rule-based fallback, tightened: play / distress / alert / howl from energy, zero-crossing, and rhythm. Sustained distress ≥ 30 s raises the same alert the Pi does.
- **Gait analysis** — step detection (1.15 g vertical spike), stride-interval CV, left/right peak asymmetry; sustained asymmetry > 0.20 flags a limp.
- **Dead reckoning** — steps × stride along the gyro heading keep a position estimate alive when GPS goes dark; confidence decays with distance.
- **3-stage escalation ladder** — primary → 15 min → secondary → 15 min → emergency, re-pinging every 10 min, exactly like the Pi's `emergency_contact`. The collar runs the clock; the companion does the calling.
- **Power staging** — `ACTIVE / IDLE / REST / DEEP` from activity variance, with battery-critical survival mode and honest time-remaining math.
- **Persistence** — a CRC-checked 32-byte state blob in NVS: brownout, watchdog reset, or battery swap — the collar remembers where home is and what it was doing.

## 🧪 Stability, verified

| Claim | Proof |
|---|---|
| Pure C++, no Arduino in the logic | the *same* kennel files compile on a laptop **and** on all four chips |
| 359 host unit assertions | `make test` — known vectors (Fletcher-32 `0xF04FC729`), exact duty-cycle counts, FSM priority order |
| 14 kennel drills | `make test` — synthetic dog walks, escapes, falls, panics, overheats, teleports — on the host **and on-device** (hold PANIC at power-on) |
| Zero heap after boot | the simulator freezes `operator new` after `setup()` and runs a full virtual day — 0 allocations |
| Every frame self-checks | Fletcher-32 CRC embedded in each telemetry frame; 69/69 verified in the virtual day |
| Every module re-initializes | `setup()` fully resets rolling state — caught by the drills after finding a real leak between scenarios |

## 🚀 Quick start

```bash
git clone https://github.com/drwjkirkpatrick-web/dog-agent-esp-32.git
cd dog-agent-esp-32

make test          # 359 asserts + 14 drills — no hardware needed
make sim           # a virtual dog day at 1000× speed

# firmware (arduino-cli + esp32 core 4.x)
./scripts/build_firmware.sh esp32s3     # or esp32c5 / esp32c6 / esp32c3 / esp32
```

**With a bare devkit and nothing attached, the firmware still runs the whole pipeline** — drivers probe I2C/UART and fall back to a deterministic synthetic dog, flagged in telemetry (`"sim":...`, serial `info`). Flash it, poke it, then add hardware one piece at a time.

### Provisioning
1. Boot with no WiFi saved → collar opens the `dog-agent-*` AP
2. Connect, visit `http://192.168.4.1/setup` → WiFi, dog name, home lat/lon, fence radius
3. The collar reboots onto your network: TCP `9158`, UDP `9159`, OTA armed
4. Serial console (115200): `info` | `ack` | `selftest` | `wifi <ssid> <pass>` | `home <lat> <lon> [radius]`

## 🎯 The four most advanced ESP32s with WiFi + Bluetooth

| Target | Board | Why it's here |
|---|---|---|
| **ESP32-S3** | DevKitC-1 | flagship: dual-core LX7 240 MHz, BLE 5, vector instructions, PSRAM headroom |
| **ESP32-C5** | DevKit | newest radio: **dual-band WiFi 6** + BLE, 240 MHz RISC-V |
| **ESP32-C6** | DevKitC-1 | WiFi 6 + BLE 5.3 + 802.15.4 — the Matter/Thread collar, future mesh |
| **ESP32-C3** | DevKitM-1 | budget reflex build: one core, one job |
| ESP32 (classic) | Dev Module | legacy compile target — proof the core doesn't care about fashion |
| ESP32-S31 | *(reserved)* | the successor flagship (WiFi 6 + BT Classic + LE 5.4) — pin map + docs ready, awaiting its Arduino toolchain |

All six build from one sketch, one pin map (`board_map.h`), zero external libraries.

## 🗺️ Repository map

```
firmware/dog_agent_esp32/   ← the Arduino sketch (flat: Arduino only compiles
                              sketch-root .cpp files — so everything lives
                              side by side, name-prefixed by layer)
  kennel_*.h/.cpp      THE stable core — pure C++, no platform deps (15 modules)
  board_map.h          pin map for all targets (#if per chip)
  sensors.h/.cpp       drivers: MPU6050, GPS NMEA, MAX30102, TMP117, MAX17048,
                       mic — probe + synthetic fallback
  comms.h/.cpp         WiFi, TCP/UDP companion protocol, provisioning portal,
                       BLE lost-dog beacon, OTA
  commands.h           cross-task command mailbox
sim/               ← virtual dog day (host binary, 1000× speed, heap-freeze proof)
tests/             ← 359 host assertions + the 14 drills
hardware/          ← per-board wiring guides (parts, pins, power budgets)
docs/             ← architecture, staged signals, protocol, boards
```

## 🔌 The companion protocol

One JSON shape everywhere — `GET /status`, UDP broadcast every telemetry period, NDJSON over TCP:

```json
{"v":1,"id":"dga-0001","nm":"Good Dog","seq":42,"t":169981,"st":"lost","pw":"active",
 "bat":77.5,"vb":3.94,"chg":0,"hl":18.2,"hr":96,"tb":38.4,"hu":52,
 "lat":44.9429,"lon":-123.0351,"fix":1,"sat":9,"hd":0.9,"dout":12,"drc":1.00,
 "stp":1502,"cad":200,"asym":0.05,"sdrop":0.01,"bark":"alert","dss":0,"esc":2,
 "act":0.36,"rssi":-58,"ev":[{"t":169941,"e":2,"c":0,"v":5.8}],"crc":1434560828}
```

The original Pi dog-agent, a 20-line Python listener, or Hermes — anything that reads NDJSON is a companion. See [docs/PROTOCOL.md](docs/PROTOCOL.md).

## 🔦 The lost-dog beacon

No infrastructure? None needed. The moment the collar goes `LOST` or `EMERGENCY`, it starts advertising a BLE manufacturer payload with the dog's ID, state, battery, and **last position** — readable by any phone with a free BLE scanner app.

## 🙏 Credits & lineage

Every threshold here was ported faithfully from the Raspberry Pi dog-agent v5.0 — the 3 g fall arm, the 15-minute escalation stages, the 20% gait asymmetry, the 30-second distress rule — so both agents judge the same dog the same way.

MIT licensed. Fork it. Sew it into a dog sweater. Share improvements back.

---

*Version 1.0 — the Kennel Core — staged signals, stable reflexes, one very good dog*

**[⭐ Star this repo](https://github.com/drwjkirkpatrick-web/dog-agent-esp-32) | [ parent project: dog-agent ](https://github.com/drwjkirkpatrick-web/dog-agent) | [hardware guides](hardware/) | [protocol](docs/PROTOCOL.md)**
