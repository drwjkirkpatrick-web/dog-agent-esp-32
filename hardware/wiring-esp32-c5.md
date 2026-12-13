# 🔌 Wiring the ESP32-C5 Collar — Dog Agent Hardware Guide

The **ESP32-C5 dev module** is the newest brain in the kennel: a 240 MHz RISC-V
chip with the only dual-band radio in the ESP32 family — **2.4 + 5 GHz WiFi 6** —
plus BLE and 802.15.4 (Thread/Zigbee, reserved for a future collar-to-collar
mesh). One devkit, one battery, seven small parts — and a collar that knows when
your dog is okay.

> 📌 **Rule zero:** every pin below is a `#define` in
> `firmware/dog_agent_esp32/board_map.h` (the `ESP32C5` section). If your
> board's silk disagrees with this page, **edit the define, not the wire.** C5
> devkits are brand-new to the market — verify every pin number against your own
> board's silk screen before soldering.

## 🛒 Parts List (≈ $45–85 total; prices are ballpark)

| Part | ~Price | Job on the collar |
|---|---|---|
| ESP32-C5 dev module (Espressif DevKit) | $8–15 | the brainstem: RISC-V @ 240 MHz, dual-band WiFi 6, BLE, 802.15.4 |
| MPU6050 IMU breakout | $2–4 | 6-axis motion, I2C `0x68` — falls, gait, zoomies |
| NEO-6M GPS module + ceramic antenna | $8–12 | position over UART at 9600 baud (factory default) |
| MAX30102 heart-rate breakout | $3–6 | optical vitals, I2C `0x57` — see the honest caveat below |
| TMP117 temperature breakout | $6–10 | precision body temp, I2C `0x48` |
| MAX17048 fuel gauge breakout | $4–7 | battery %, I2C `0x36` — *or skip it:* 2× 100 kΩ resistors (≈ $0.10) |
| Analog electret mic module | $2–7 | barks, on GPIO2 — MAX4466/MAX9814 style, or bare electret + 10 kΩ bias |
| Tactile push button | <$1 | the panic button |
| Vibration motor + NPN transistor + 1 kΩ + flyback diode | $2–4 | haptic buzz on GPIO15 |
| 1S LiPo, 2000–3500 mAh (protection circuit) | $8–14 | the power budget, below |
| TP4056 USB charger board (with protection) | $1–2 | safe charging |
| *Optional:* 5 V solar panel, 0.5–1 W | $8–12 | daylight trickle charge |

## 🔌 Wiring Table — every device, its exact pin

All four I2C devices share **one** two-wire bus. The addresses `0x68`, `0x57`,
`0x48`, `0x36` don't collide, and the breakouts ship with their own pull-ups — add
external ones only if your wires run past ~30 cm.

| Device | C5 pin | How to wire it |
|---|---|---|
| I2C SDA — IMU, heart rate, temp, fuel gauge | **GPIO20** | `DGA_PIN_SDA` → SDA on all four breakouts |
| I2C SCL — same bus | **GPIO21** | `DGA_PIN_SCL` → SCL on all four breakouts |
| GPS **TX** → collar receive | **GPIO17** | `DGA_PIN_GPS_RX` — the NEO-6M's TX pin |
| GPS **RX** ← collar transmit | **GPIO16** | `DGA_PIN_GPS_TX` — only needed to send config commands |
| Electret mic output | **GPIO2** | `DGA_PIN_MIC` — analog; module VCC to 3V3, GND to GND |
| Battery divider midpoint | **GPIO3** | `DGA_PIN_BATT` — 100 kΩ from BATT+ to pin, 100 kΩ from pin to GND (2:1) |
| Panic button | **GPIO4** | `DGA_PIN_PANIC` — one leg to GPIO4, other leg to **GND**; firmware enables the internal pull-up |
| Haptic motor (through transistor) | **GPIO15** | `DGA_PIN_HAPTIC` → 1 kΩ → NPN base; motor + flyback diode between 3V3 and collector |
| Onboard RGB LED | **GPIO8** | `DGA_LED_NEOPIXEL` — pre-wired by the devkit (verify silk) |

Power rails: every breakout's VCC goes to the devkit **3V3** pin (one rail, one
logic level, no translation needed) and every GND ties back to the devkit. Don't
daisy-chain grounds through the harness — a dog collar is a hostile environment
for ground loops and snagged wires alike.

> 🔬 **Honest caveat on the MAX30102:** the v1 driver reads *presence/contact
> grade* — it reports a neutral ~82 BPM when fur/skin contact is plausible, and
> the real pulse analysis runs on the Pi companion. Great for "collar on, vitals
> trending"; not a veterinary monitor. The body-temp alerts (`39.2 °C` caution,
> `40.5 °C` critical) are where the C5 earns its keep.

### ⚠️ Strapping pins — GPIO8 & GPIO9 are load-bearing at boot

The C5 samples certain pins **at reset** to decide how to boot. Two matter here:

- **GPIO8** (JTAG/SDIO-sampling strapping) — the devkit's own RGB LED lives here,
  which works because the devkit wired it that way. Don't hang your own circuitry
  on GPIO8: something that drags it low at power-on can change boot behavior. If
  you add external NeoPixels someday, pick a different data pin and update the
  `DGA_LED_NEOPIXEL` define.
- **GPIO9** (download-mode strapping, usually the BOOT button) — must be **high at
  reset** for a normal boot. Never wire a sensor or a pull-up/pull-down to it. If
  your collar mysteriously sits in flash mode, something is dragging GPIO9 low.

The pin map deliberately keeps every sensor off both pins — keep it that way.

## 🔋 Power — battery, charger, and optional sunshine

```
  LiPo cell ──B+/B−── TP4056 ──OUT+/OUT−── devkit 5V + GND
                        └── USB-C in (charging)
  5 V solar panel ──(diode)── TP4056 IN+   [optional]
```

- **Battery:** the 1S LiPo (3.0–4.2 V) feeds the devkit's **5V pin** (into its
  onboard 3.3 V regulator). Honest caveat: as the cell empties toward ~3.3 V some
  regulators brown out early, so expect to lose the last 5–10 % of capacity. The
  firmware survives brownouts (state persists in NVS) — but recharge at the 20 %
  low-battery alert, not the 10 % critical one.
- **Fuel gauge:** the MAX17048 is the nice way (voltage + state-of-charge over
  I2C). The 100 kΩ/100 kΩ divider is the cheap way — the firmware reads
  millivolts, doubles them, and derives % from open-circuit voltage, all for
  ~21 µA of constant drain. Both are probed at boot; whichever answers wins.
  Note: only the divider path reports "charging" in v1 (cell voltage > 4.25 V).
- **Solar:** feeds the TP4056 input. Honest caveats: the TP4056 has no MPPT (panel
  voltage sags under load), a small panel yields tens of mA even in full sun, and
  an Oregon winter yields about none. Solar **extends** runtime — it doesn't
  replace the USB cable.

## 📊 Power Budget — the firmware's own draw model

| Power mode | Draw | Enters when |
|---|---|---|
| `ACTIVE` | ~95 mA | moving — GPS @ 1 Hz + IMU @ 50 Hz + radio |
| `IDLE` | ~48 mA | still for 5 minutes |
| `REST` | ~22 mA | still for 20 minutes |
| `DEEP` | ~9 mA | night's sleep — timed wakes + BLE lost-dog beacon |

A realistic dog day (2 h walking, 4 h pottering, 6 h awake-but-still, 12 h
asleep) averages **≈ 26 mA**. The firmware's own runtime math reserves the bottom
5 % of the cell — never ride below it:

| Cell | Nonstop ACTIVE (worst) | Typical dog day | All-DEEP (best) |
|---|---|---|---|
| 2000 mAh | ~20 h | **~3 days** | ~9 days |
| 3500 mAh | ~35 h | **~5 days** | ~15 days |

Your dog lands between the columns: GPS fix-hunting, WiFi retries, and cold
weather pull toward the worst case; long naps pull toward the best. A 3500 mAh
cell is worth it for a big dog — the whole build still weighs less than a dog tag.

## 🐕 Dog-Wearability Notes

- **Strain relief is everything.** A collar flexes thousands of times a day.
  Anchor every wire exit with zip ties or heat-shrink so solder joints never
  carry motion — they break at the board, not mid-wire. Anchor within 1 cm.
- **Heat-shrink every module.** Bare breakouts snag fur and short against buckle
  metal. Adhesive-lined 2:1 shrink tube is a dollar of insurance.
- **Weatherproof honestly.** Oregon rain is not IP-rated. Seal the assembly in a
  small zip-lock or pouch on the collar, USB port reachable. Conformal coating
  works too — mask the connectors first.
- **Antennas hate metal.** GPS patch antenna faces the sky, on top of the collar,
  clear of the battery and haptic motor; keep the devkit's WiFi antenna edge away
  from buckles and D-rings. A metal tag flopping over the GPS antenna can cost
  you the fix.
- **Mount like it matters.** Back of the neck: open sky for GPS, out of reach of
  teeth. Velcro strap through the collar webbing, snug with two fingers of slack.
- **Charge off the dog.** TP4056 and LiPo warm while charging. Fine on a desk;
  unnecessary on a neck.

## 🚀 No-Sensor Quickstart — the synthetic dog runs first

Nothing needs to be wired for the first flash. Every driver probes its hardware
at boot; anything missing degrades to a **deterministic synthetic dog** — a
20-minute day-cycle with a walk, a bark session, and a GPS track that circles the
block inside the default 150 m fence. Same dog every boot. It's flagged `sim` in
telemetry and in serial, so you always know which dog you're looking at.

```bash
./scripts/build_firmware.sh esp32c5   # flash the C5 build
# then open the serial console at 115200 and type: info
```

`info` shows the sim mask. Add hardware one piece at a time and re-run `info`
after each — watch the flags clear one by one. That's your wiring check, no
multimeter needed.

## ✅ Testing Checklist

- [ ] Bare-board flash: boots, `info` shows synthetic data, nothing hangs
- [ ] MPU6050: IMU sim flag clears; shake it and see g-spikes in telemetry
- [ ] NEO-6M: module LED blinks; outdoors reaches ≥ 4 satellites in ~2 min
- [ ] GPS sanity: position within ~150 m of home; implied speed never > 30 m/s
- [ ] MAX30102 + TMP117: flags clear on contact; temp reads dog-body when worn
- [ ] Fuel gauge: reported voltage within ±50 mV of a multimeter
- [ ] Panic button: press → EMERGENCY escalation; hold at power-on → on-device drills
- [ ] Haptic: GPIO15 is reserved (output set, motor driver planned) — v1 doesn't buzz yet
- [ ] Drop test: 30 cm onto carpet while streaming — fall detection fires, then recovers
- [ ] Overnight run: runtime lands within ~30 % of the table above
