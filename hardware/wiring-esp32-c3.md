# 🔌 Wiring the ESP32-C3 Budget Reflex Collar

> **Pin truth:** [`firmware/dog_agent_esp32/board_map.h`](../firmware/dog_agent_esp32/board_map.h) — every pin below is a `#define` (ESP32-C3 section); change it there, not in twelve places.
> **Drivers:** [`sensors.cpp`](../firmware/dog_agent_esp32/sensors.cpp) · **Thresholds:** [`kennel_config.h`](../firmware/dog_agent_esp32/kennel_config.h)

The **ESP32-C3-DevKitM-1** is the **reflex-only budget build**: a single-core RISC-V @ 160 MHz with WiFi 4 + BLE 5 on a tiny, ~$6 board. One honest trade-off up front — the C3's BLE coded-PHY range extension is off (`DGA_BLE_RANGE_EXT 0`), and this build **omits the heart-rate and body-temp sensors on purpose** (they cost money and milliamps; the firmware probes for them, finds nothing, flags those channels synthetic, and runs fine). Everything else — falls, barks, geofence, panic — is real hardware.

## 🛒 Parts list (~$35–70, shopping luck may vary)

| Part | ~Price | Notes |
|---|---|---|
| ESP32-C3-DevKitM-1 | $5–8 | clone vs. genuine; on-board RGB LED on GPIO8 |
| MPU6050 IMU breakout | $2–3 | I2C address **0x68**, ±2 g / ±250 dps scales in firmware |
| NEO-6M GPS module | $8–12 | ships with ceramic patch antenna; 9600 baud factory default |
| MAX17048 fuel gauge **or** 2× 100 kΩ resistors | $3–6 or $0.10 | pick one — same job (battery %), see wiring table |
| Analog electret mic module | $2–7 | MAX4466/MAX9814 style: analog out idling near mid-rail |
| Tactile switch (panic button) | $0.50 | plain momentary, wired to GND |
| Coin ERM haptic motor + 2N2222 + 1N4148 + 220 Ω | $2–4 | GPIO can't drive a motor alone — transistor, mandatory |
| 1S LiPo, 2000 mAh, **protected** | $9–15 | flat pouch cell; never an unprotected bare cell on a dog |
| TP4056 charger board (with protection) | $1–3 | the common blue board, USB-chargeable |
| Wire, headers, heat shrink, zip ties, tiny box | $5–10 | you'll use all of it |

## 🔧 Wiring table (ESP32-C3 pins from `board_map.h`)

| Device | Connect to | C3 pin | Define |
|---|---|---|---|
| MPU6050 — VCC / GND | 3V3 / GND | — | — |
| MPU6050 — SDA / SCL (I2C 0x68) | data / clock | **GPIO5 / GPIO6** | `DGA_PIN_SDA` / `DGA_PIN_SCL` |
| NEO-6M — VCC / GND | 3V3 / GND | — | — |
| NEO-6M — GPS **TX** → C3 receive | crossover, like a phone call | **GPIO20** | `DGA_PIN_GPS_RX` (UART1, 9600 baud) |
| NEO-6M — GPS **RX** ← C3 transmit | crossover | **GPIO21** | `DGA_PIN_GPS_TX` |
| Mic — VCC / GND / OUT | 3V3 / GND / **GPIO4** | **GPIO4** (ADC1_CH4) | `DGA_PIN_MIC` |
| Fuel gauge — SDA / SCL (I2C 0x36) | same bus as IMU | **GPIO5 / GPIO6** | — |
| *or* divider: cell+ → 100k → pin → 100k → GND | firmware reads mV × 2 | **GPIO1** (ADC1_CH1) | `DGA_PIN_BATT` |
| Panic button — leg 1 / leg 2 | **GPIO3** / GND (internal pull-up, no resistor needed) | **GPIO3** | `DGA_PIN_PANIC` |
| Haptic: GPIO7 → 220 Ω → 2N2222 base; emitter → GND; collector → motor−; motor+ → 3V3; 1N4148 across motor | motor is PWM (`LEDC`) through the transistor | **GPIO7** | `DGA_PIN_HAPTIC` |
| LiPo → TP4056 B+/B−; TP4056 OUT+/OUT− → devkit **5V**/GND | 1S = 3.0–4.2 V, within the 5V pin's comfort zone | — | — |
| On-board RGB LED | nothing to wire | GPIO8 | `DGA_LED_NEOPIXEL` |

**Adding heart rate or body temp later:** MAX30102 (0x57) and TMP117 (0x48) probe onto the *same two I2C wires* (GPIO5/6) at boot — plug in and the synthetic flag clears. No rewiring, no recompile.

## ⚠️ Strapping pins: the fine print

The C3 samples a few pins at every reset, and the pin map above **deliberately avoids them**:

- **GPIO9** — the BOOT button on the DevKitM-1. Low at reset = download (flash) mode. Don't hang anything that pulls it low during boot.
- **GPIO8** — must read **high** at reset (internal pull-up; the devkit's own RGB LED lives here safely). External pull-downs or big capacitors can brick booting.
- **GPIO2** — must read **low** at reset. No external pull-ups on it — which is why it isn't used for I2C.
- **GPIO18 / GPIO19** are **USB D− / D+**. That native USB port is your serial console *and* your flashing path — keep them free.

## 🔋 Power budget (the firmware's draw model)

Numbers are from `power_manager.h`'s `draw_ma()`, with the mode ladder from `kennel_config.h` (still 5 min → IDLE, still 20 min → REST, night 22:00–06:00 accelerates it):

| Mode | Draw | Meaning |
|---|---|---|
| ACTIVE | ~95 mA | GPS 1 Hz + IMU 50 Hz + radio — a moving dog |
| IDLE | ~48 mA | dog parked on the porch |
| REST | ~22 mA | napping dog, telemetry every 2 min |
| DEEP | ~9 mA | timed wake + BLE beacon pulses |

On a **2000 mAh** cell:

| Duty pattern | Estimate |
|---|---|
| Never sleeps (all ACTIVE) | ~21 h |
| All IDLE / all REST / all DEEP | ~42 h / ~4 d / ~9 d |
| Realistic dog day (2 h ACTIVE, 4 h IDLE, 8 h REST, 10 h DEEP ≈ 648 mAh/day) | ~3 days |

**Honest caveats:** these are *model* numbers, not measurements. A real "2000 mAh" cell delivers ~80% of its label at these loads (internal resistance, cold, WiFi bursts) — budget **~2.5 days** on the mixed day and ~17 h flat-out. GPS is the big lever: the NEO-6M draws ~28 mA while tracking, roughly 30% of the entire ACTIVE budget. TP4056 at 1 A recharges in ~2.5 h; never charge a LiPo below freezing, and never charge one *on the dog*.

## 🐕 Making it wearable (Oregon edition)

- **Strain relief at every exit** — a wagging tail is a cable-pull machine. Zip ties or hot glue where wires leave the board and the box.
- **Heat-shrink every joint.** No bare copper near a wet nose.
- **Weatherproof:** small sealed project box or conformal-coated joints; Portland rain finds every gap. Leave the mic port **open** — sealed in foam it goes deaf.
- **GPS antenna faces the sky, clear of metal** — dog tags, buckles, and battery packs all detune it. Top-of-neck mounting wins.
- **Mount flat on the collar**, USB port away from the D-ring so leash pressure never lands on the connector.
- **Motor away from the mic** — its vibration reads as bark energy.
- **Protected cell only**, box anything sharp: teeth are puncture tools. ~130 g all-in is right for medium dogs and up; a chihuahua will file complaints.
- **Wet-dog shake = real multi-g vibration.** The play-variance suppressor catches most of it; expect a little extra "activity" in telemetry and don't panic.

## 🧪 No-sensor quickstart (devkit + USB cable, nothing else)

```bash
git clone https://github.com/drwjkirkpatrick-web/dog-agent-esp-32.git
cd dog-agent-esp-32
make test                          # 359 asserts on your laptop — no hardware at all
./scripts/build_firmware.sh esp32c3 # flash the DevKitM-1 over its USB port
```

The firmware probes I2C (0x68, 0x57, 0x48, 0x36), the mic, and the GPS; finds nothing; sets every `SIM_*` flag — and runs the **deterministic demo dog**: a 20-minute cycle (rest → 5-min walk → bark hour), a GPS track circling home at 44.9429, −123.0351 (±60 m, inside the default 150 m fence), battery draining ~1%/h. Same dog every boot — you can demonstrate falls, barks, escapes, and the panic ladder live in class with zero wires. Hold PANIC at power-on (once you have the button) to run the 14 on-device drills.

## ✅ Testing checklist

- [ ] **Bench, USB only:** boots, telemetry flows on serial (115200), synthetic flags announced
- [ ] **IMU:** plug in → flag clears; tilt → az ≈ 1 g; a hard shake (≥3 g) arms fall confirmation
- [ ] **Panic:** one press → instant EMERGENCY ladder
- [ ] **Mic:** clap → `rms_db` spike; quiet room reads quiet
- [ ] **GPS:** outdoors, sky visible — fix in ~30 s–5 min cold, sats ≥ 4; indoors honestly no fix
- [ ] **Haptic:** buzzes on alert; silence → check transistor pinout and diode orientation
- [ ] **Battery:** divider reads ~4.1 V full (firmware ×2); `charging` flag above 4.25 V with TP4056 attached
- [ ] **Current:** USB power meter — watch the draw step down ACTIVE → IDLE after 5 min of stillness
- [ ] **Collar-up:** wet-dog shake test, a rain sprinkle, then re-check serial
