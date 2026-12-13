# 🐕 Wiring the Dog-Agent Collar — ESP32-C6-DevKitC-1

Single-board wiring guide for the `esp32-c6` build. The ESP32-C6 is a friendly little
RISC-V chip: **160 MHz** single core, **512 KB SRAM**, **WiFi 6 (2.4 GHz)**, **BLE 5.3**,
and — the reason we picked it — a native **802.15.4 radio** for Thread/Zigbee/Matter, so a
pack of collars can someday mesh (see the last section). Cheap and small enough for a dog.

> 📌 **Every pin in this guide is a `#define` in `firmware/dog_agent_esp32/board_map.h`
> (ESP32-C6 section).** If your board's silk labels differ from the DevKitC-1, change the
> pin *there* — drivers never hardcode pins. Same firmware, different wiring.

## 🧺 Parts List (approximate prices)

| Part | Interface / address | ~Price |
|---|---|---|
| ESP32-C6-DevKitC-1 | WiFi 6 + BLE 5.3 + 802.15.4, 8 MB flash | $8–15 |
| MPU6050 IMU breakout (accel + gyro) | I²C `0x68` | $2–5 |
| NEO-6M GPS module + patch antenna | UART, 9600 baud | $8–12 |
| MAX30102 heart-rate breakout | I²C `0x57` | $3–6 |
| TMP117 temperature breakout (±0.1 °C) | I²C `0x48` | $7–12 |
| MAX17048 LiPo fuel-gauge breakout — *or* 2× 100 kΩ resistors (~$0.10) for the ADC divider | I²C `0x36` | $5–8 |
| Analog electret mic module with onboard amp + mid-rail bias (MAX4465/MAX9814-style) | ADC | $2–8 |
| Momentary push button (panic) | GPIO | $1 |
| ERM haptic coin motor + N-MOSFET (2N7000/AO3400) + flyback diode | PWM | $3–5 |
| 1S LiPo, 2000 or 3500 mAh, JST-PH | — | $8–15 |
| TP4056 charger board **with protection IC** | — | $1–3 |
| Optional: 5 V solar panel (trickle) + Schottky diode | — | $10–15 |
| Hookup wire, heat-shrink, zip ties | — | ~$5 |

**Total ≈ $50–90** without solar. A bare 2-wire electret won't work — the firmware
expects a signal idling near mid-rail (~1.65 V), so buy a module with an amplifier.

## 📍 Wiring Table (ESP32-C6 pins)

All modules: VCC → **3V3**, GND → **GND**. I²C devices all share one two-wire bus.

| Device | Device pin | C6 GPIO | `board_map.h` define | Notes |
|---|---|---|---|---|
| I²C bus — MPU6050 (0x68), MAX30102 (0x57), TMP117 (0x48), MAX17048 (0x36) | SDA | **20** | `DGA_PIN_SDA` | the breakouts' onboard pull-ups stack fine in parallel |
| | SCL | **21** | `DGA_PIN_SCL` | 4 devices, 4 addresses — no conflicts |
| NEO-6M GPS | GPS **TX** | **17** | `DGA_PIN_GPS_RX` | ⚠️ crossover! ESP *receives* on 17 — 9600 baud 8N1 (NEO-6M factory default) |
| | GPS **RX** | **16** | `DGA_PIN_GPS_TX` | ESP *transmits* on 16 |
| Electret mic module | OUT | **2** | `DGA_PIN_MIC` | ADC1_CH2; firmware probes for mid-rail idle at boot |
| Battery divider (budget path) | midpoint | **3** | `DGA_PIN_BATT` | ADC1_CH3; 100 kΩ from B+ to pin, 100 kΩ pin to GND (2:1, firmware multiplies mV × 2) |
| Panic button | leg 1 | **4** | `DGA_PIN_PANIC` | leg 2 → GND; firmware uses the internal pull-up |
| Haptic motor | MOSFET gate | **15** | `DGA_PIN_HAPTIC` | low-side switch: motor from 3V3 to drain, 100 Ω gate resistor, flyback diode across motor |
| Onboard RGB status LED | built in | **8** | `DGA_LED_NEOPIXEL` | already soldered on the DevKitC-1 — nothing to wire 🎉 |

**GPS on this exact devkit — two honest caveats:**
1. The header pins silk-labeled **TX/RX are GPIO16/17** — the same pins — and they're
   also wired to the CP2102N USB-UART chip behind the board's **"UART" USB-C port**.
   Power and flash via the *other* USB-C port (**"USB"**, the chip's built-in
   USB-Serial-JTAG): the CP2102N stays unpowered and GPIO16/17 stay free for the GPS.
   If both ports are ever plugged in, unplug the UART one.
2. At reset, ROM boot-log chatter blips out GPIO16 for a fraction of a second. The
   NEO-6M ignores garbage on its RX line. Harmless.

## ⚠️ Strapping Pins — read before adding anything

The C6 samples a few pins **at reset** to decide how to boot; after boot they're normal pins.

- **GPIO9 (boot mode):** the devkit's BOOT button. High at reset = normal SPI boot (it
  has an internal weak pull-up). Held **low** = download mode — the chip sits waiting
  for a programmer instead of watching the dog. **Never wire anything that holds GPIO9
  low at reset.** (Holding BOOT while pressing RST is how you force flashing.)
- **GPIO8 (boot mode + ROM log control):** paired with GPIO9 — GPIO8 low *and* GPIO9 low
  together is an invalid boot combination. The DevKitC-1 ships its onboard RGB LED here
  and that's proven fine, but don't hang extra external LEDs or big capacitive loads on
  GPIO8 that could drag it low during power-up.
- **GPIO4 (panic) and GPIO15 (haptic)** are also strapping pins, but they only select the
  JTAG source at reset — they can't change boot mode. A dog sitting on the panic button
  at power-up still boots normally. 😅
- GPIO2, 3, 16, 17, 20, 21 are ordinary GPIOs — no reset-time surprises.

## 🔌 Power Wiring

- 1S LiPo → TP4056 (B+/B−) → TP4056 **OUT+ → devkit 5V pin**. The devkit's buck
  regulator makes 3.3 V from it.
- **One power source at a time:** unplug USB when the collar runs on battery, or add a
  Schottky-diode OR-ing pair — don't let the TP4056 and the PC fight over the 5V rail.
- Battery sense: MAX17048 (real state-of-charge %) is preferred; the firmware probes it
  first and falls back to the 100k/100k divider. The divider leaks a constant ~21 µA at
  4.2 V — a rounding error, but the gauge is nicer data.
- Firmware alerts at 20% (caution) and 10% (critical) battery — long before the TP4056's
  protection cuts off. Charge the collar when it tells you; don't ride the protection IC.
- ☀️ Optional solar: 5–6 V panel → Schottky diode → TP4056 IN+/IN−. A 1–2 W panel is a
  trickle charger; Oregon winter sun makes it aspirational. Honest.

## 🔋 Power Budget & Honest Runtimes

The firmware models four stages (`power_manager.h`, `draw_ma()`; timings from
`kennel_config.h`):

| Mode | Draw | When | Telemetry |
|---|---|---|---|
| ACTIVE | ~95 mA | moving — GPS 1 Hz + IMU 50 Hz + radio up | every 10 s |
| IDLE | ~48 mA | 5 min still | every 30 s |
| REST | ~22 mA | 20 min still (5 min at night, 22:00–06:00) | every 2 min |
| DEEP | ~9 mA | low battery — timed wake + BLE beacon pulses | every 10 min |

Runtime = capacity ÷ average draw over a day. The **honest** column is at 80% usable
capacity — you shouldn't run a LiPo to zero, cells age, and cold mornings shave more:

| Day profile | Avg draw | 2000 mAh (raw / honest) | 3500 mAh (raw / honest) |
|---|---|---|---|
| Worst case: ACTIVE 24/7 | 95 mA | 21 h / **~17 h** | 37 h / **~29 h** |
| Active dog: 6 h each mode | 43.5 mA | 46 h / **~37 h** | 80 h / **~64 h** |
| Typical pet: 3 active, 6 idle, 9 rest, 6 deep | 34.4 mA | 58 h / **~46 h** | 102 h / **~81 h** |

Honesty notes: firmware-model estimates, not lab measurements. WiFi TX bursts spike far
above 95 mA for milliseconds (fine for a LiPo — never try this on a coin cell). Measure
your own build and update this table.

## 🐕 Dog-Wearability Notes

- **Strain relief is the whole game.** A dog is a vibration test fixture with opinions.
  Solder every joint (Dupont jumpers WILL walk off), heat-shrink each splice, and zip-tie
  the harness so the last 2 cm of every wire can't flex at the board edge.
- **Bundle flat** with heat-shrink or spiral wrap along the collar. Nothing dangling —
  dangling wire is a stick magnet.
- **Weatherproofing:** conformal-coat the board for real use; for class demos a zip-lock
  bag + tape survives a rainy walk. Leave the **TMP117 and mic vented** — they measure
  air and sound, so gluing them shut ruins the data.
- **Antennas hate metal:** keep the devkit's PCB antenna and the GPS patch clear of ID
  tags, leash D-rings, and buckles. GPS patch faces the sky — dorsal side of the neck,
  not under the chin.
- **Mount wide, not heavy:** zip-tie the board flat on a wide collar, near the buckle.
- **Safety breakaway:** use a breakaway collar or weak catch point so a snagged collar
  releases — and never clip a leash to the electronics collar.
- Honest: this devkit build is chunky bench-grade hardware, great for teaching and
  demos. A shippable product would use a bare C6 module on a custom PCB.

## 🚀 Quickstart with ZERO Sensors (yes, really)

Plug the bare devkit into USB, flash the `esp32-c6` build — the **entire pipeline runs
on flagged synthetic data**, nothing attached, no soldering. At boot `SensorBus::begin()`
probes every device; anything absent degrades to clearly-flagged synthetic data
(`sensors.h` `SimFlags` → the `sim` field in telemetry: IMU=1, HR=4, MIC=8,
BATT=16, TEMP=32). With nothing wired, `sim = 61`. The synthetic dog is deterministic —
the same dog every boot, so behavior is testable:

- a 20-minute day-cycle: rest → 5-minute walk → rest,
- one bark hour per cycle,
- GPS circling the block inside the default 150 m home fence (44.9429, −123.0351),
- plausible vitals and a battery draining ~1%/h.

One honest quirk: GPS isn't probed at boot, so its flag bit (2) never sets — until the
first real fix arrives the synthetic track flows with the bit reading 0. Trust the `sim`
byte for the I²C/mic sensors, and the fix itself for GPS.

## ✅ Bring-Up Checklist (bench order — check each before the next)

1. ☐ USB power only, no battery. Boot log + telemetry over USB.
2. ☐ Bare board: `sim = 61` (all five probeable sensors flagged synthetic).
3. ☐ I²C scan as you attach: `0x68` IMU, `0x57` HR, `0x48` temp, `0x36` gauge.
4. ☐ IMU: flat on table → az ≈ +1 g. Shake → mode goes ACTIVE.
5. ☐ GPS: module LED blinks; first outdoor fix can take minutes; sats ≥ 4 → valid.
6. ☐ HR: finger on MAX30102 → contact detected. (Honest: presence-grade estimate,
   not a vet-grade pulse.)
7. ☐ Temp: pinch TMP117 → reading climbs toward a dog-plausible 38–39 °C.
8. ☐ Mic: clap → RMS window jumps; note the bark thresholds need real barks.
9. ☐ Panic button: press → escalation ladder (15-min stages, re-notify 10 min, ack clears).
10. ☐ Haptic: buzz on alert; flyback diode in the right way (stripe to +).
11. ☐ Onboard RGB: status colors change with power mode.
12. ☐ Battery: 3.0–4.2 V; TP4056 charge LED lights on USB; divider math = mV × 2.
13. ☐ Fall drill onto a *couch*: impact → arm → stillness → SEVERE. Wiggle first to
     verify play-suppression (pre-impact motion suppresses the false SEVERE).
14. ☐ Rain check: spray the finished bundle BEFORE the dog wears it.

## 📡 Future: a Thread Mesh of Dog Collars

The C6's third radio is **802.15.4** — already feature-flagged in `board_map.h`
(`DGA_HAS_802154 = 1`). The dream: collars relay alerts collar-to-collar over Thread, so
a dog at the far corner of the park hops through a neighbor's collar or a home border
router instead of needing WiFi the whole way. BLE 5.3's long-range coded PHY
(`DGA_BLE_RANGE_EXT`) is the backup path, and Matter makes the phone side friendly.
Honest status: radio selected and documented, **not wired into firmware v1** — but this
is why the C6 is on the collar.
