# 🐕⚡ ESP32-S3 Wiring Guide — the Dog Agent Collar

The **single-board wiring guide for the ESP32-S3-DevKitC-1 build** — flagship target of the Kennel Core. The collar watches the fence, feels falls, hears barks, and escalates to humans; this page is about getting electrons to the right pins.

**Why the S3?** Dual-core Xtensa LX7 @ 240 MHz, WiFi 4 + BLE 5 with the long-range coded PHY, and optional on-chip PSRAM for bigger buffers. Every pin below comes from the authoritative map: `firmware/dog_agent_esp32/board_map.h` (ESP32-S3 section).

> 🧒 **For the kids:** we're building a collar that can *feel* when the dog falls down, *hear* her barks, *know* where she is, and buzz a human when something's wrong. The board does the worrying so nobody else has to.

---

## 🛒 Parts list

| Part | Job | ~Price | Notes |
|---|---|---|---|
| ESP32-S3-DevKitC-1 (N8R2) | the brainstem | $15 | N16R8 (~$18) adds PSRAM |
| MPU6050 IMU breakout | feels falls & steps — I²C `0x68` | $3 | the classic 6-DOF |
| NEO-6M GPS module + antenna | finds the dog — UART, 9600 baud | $10 | ships with a ceramic patch antenna |
| MAX30102 breakout | heart rate — I²C `0x57` | $6 | see the fur caveat below |
| TMP117 breakout | temperature — I²C `0x48` | $10 | ±0.1 °C; worth the splurge |
| MAX17048 fuel gauge | battery % — I²C `0x36` | $7 | or skip it: two 100 kΩ resistors (~$0) |
| Analog electret mic module | hears barks — ADC on GPIO4 | $5 | amplified, MAX4466/MAX9814-style |
| Momentary button | panic / EMERGENCY — GPIO1 → GND | $1 | any momentary tactile |
| Coin haptic motor | the buzz — GPIO2, via transistor | $3 | + one small NPN/MOSFET |
| 1S LiPo, 2000–3500 mAh | the fuel | $10–15 | JST connector to match your charger |
| TP4056 charger board | USB + solar charging, cell protection | $2 | get the version with protection IC |
| 5V solar panel, 1–5 W | optional trickle | $10–20 | honest: a trickle, not a lifestyle |
| Jumper wires + breadboard | prototyping phase only | $5 | solder everything before walk #1 |

**Total ≈ $80 bare, ≈ $95 with solar** (2026 marketplace ballpark — prices wobble, and shipping doubles small orders, so batch your buying).

> ⚠️ **Fur caveat:** the MAX30102 is a wrist-watch sensor — an optical pulse through fur is optimistic. Snug contact, short-haired dogs. The kennel treats heart rate as best-effort: ≥160 bpm sustained *while resting* raises CAUTION, ≥200 is EMERGENCY.

---

## 🔌 Wiring — every device to its S3 pin

Four sensors share one I²C bus (`0x68`, `0x57`, `0x48`, `0x36` — no collisions), the GPS gets a UART, everything else gets a single GPIO.

| Device / signal | Device pin | → S3 pin | `board_map.h` define |
|---|---|---|---|
| MPU6050 + MAX30102 + TMP117 + MAX17048 | SDA | **GPIO8** | `DGA_PIN_SDA` |
| same four modules | SCL | **GPIO9** | `DGA_PIN_SCL` |
| NEO-6M GPS | **TX** | **GPIO18** | `DGA_PIN_GPS_RX` |
| NEO-6M GPS | **RX** | **GPIO17** | `DGA_PIN_GPS_TX` |
| Electret mic module | OUT | **GPIO4** | `DGA_PIN_MIC` (ADC1_CH3) |
| Battery divider (if no MAX17048) | midpoint | **GPIO5** | `DGA_PIN_BATT` (ADC1_CH4) |
| Panic button | one leg, other leg → GND | **GPIO1** | `DGA_PIN_PANIC` |
| Haptic motor driver | transistor base/gate | **GPIO2** | `DGA_PIN_HAPTIC` |
| Onboard RGB LED | already on the board | **GPIO48** | `DGA_LED_NEOPIXEL` |

**GPS is a crossover, not a straight-through** — the #1 first-boot failure: module **TX → GPIO18**, module **RX → GPIO17**. 9600 baud is the NEO-6M's factory default; the firmware opens it as `Serial1` on exactly those pins.

More wiring notes:

- All sensor VCC → **3V3**, all GND → GND. The NEO-6M breakout tolerates 3.3–5 V.
- I²C pull-ups live on every breakout; four modules = four sets. Fine at breadboard distances — if the bus acts drunk, keep pull-ups on only one module.
- MAX17048 wires: VDD → 3V3, SDA/SCL → the bus, **BATT → LiPo +** (it senses the cell directly). GPIO5 then stays free.
- No MAX17048? Divider: 100 kΩ LiPo+ → GPIO5, 100 kΩ GPIO5 → GND. A full 4.2 V cell reads 2.1 V at the pin — inside the 3.3 V ADC range.
- Panic button needs no resistor — the firmware uses the internal pull-up and a 30 ms debounce.
- Haptic: never hang a motor directly on a GPIO — its stall spike sags the 3V3 rail and browns out the chip. A 2N2222/AO3400 plus flyback diode is 50¢ of insurance; the pin is driven by LEDC PWM.
- DevKitC-1 **v1.1** puts the addressable RGB on GPIO48; older **v1.0** boards used GPIO38. LED stays dark? Change `DGA_LED_NEOPIXEL`.

> 📌 **Every pin in this table is a `#define` in `board_map.h`.** If your S3 board routes differently, edit the ESP32-S3 section of that header — the firmware follows the header, not the other way around.

---

## ⚠️ Strapping pins — look, don't touch

GPIO0, GPIO3, GPIO45 and GPIO46 are **strapping pins**: the chip samples them at reset for boot mode, JTAG source and flash voltage. The pin map avoids all four on purpose.

| Pin | Sampled at reset for | Practical rule |
|---|---|---|
| GPIO0 | boot mode (this is the BOOT button) | wire nothing to it |
| GPIO3 | JTAG signal source | leave free |
| GPIO45 | flash voltage (VDD_SPI) | leave free |
| GPIO46 | boot mode + ROM logging | leave free |

A sensor holding one of these low at power-on boots the board into download mode — it looks bricked but is only confused. Also: **GPIO19/20 are the native USB port (D−/D+)**, the other reason the map avoids them. PANIC lives on GPIO1 so even a stuck button can't interfere with boot.

---

## 🔋 Power wiring

- LiPo → TP4056 **B+ / B−**; TP4056 **OUT+ / OUT−** → devkit **5V / GND**. The onboard regulator turns the LiPo's 3.0–4.2 V into a happy 3.3 V.
- Charge into TP4056 **IN+ / IN−**: USB cable or solar panel (the TP4056 wants ≥4.5 V — i.e. real sunlight).
- **Don't charge over the devkit's own USB while the LiPo is connected** — two supplies into one 5V rail back-feeds. Pick one source at a time.
- **Low-battery caveat:** the regulator loses headroom in the cell's last ~10%, so a nearly-empty LiPo can reboot the collar before the gauge hits 0%. Physics, not a bug — and exactly why the firmware flags BATTERY_LOW at 20% and drops to DEEP survival at 10% (`battery_critical_pct`).
- Cheap TP4056 boards share one path between charger and load, so a heavy load during charging delays charge termination — charge with the collar off for a truly full cell.

---

## ⏱️ Power budget (the firmware's own draw model)

From `power_manager.h` — modeled honestly, not marketing:

| Mode | Draw | What's running | Telemetry frame |
|---|---|---|---|
| ACTIVE | ~95 mA | GPS 1 Hz + IMU 50 Hz + radio | every 10 s |
| IDLE | ~48 mA | slower cycles, radio mostly off | every 30 s |
| REST | ~22 mA | GPS off | every 2 min |
| DEEP | ~9 mA | timed wake + BLE beacon pulses | every 10 min |

Staging: 5 min still → IDLE, 20 min still → REST (22:00–06:00 drops it faster), any alert forces ACTIVE, battery ≤10% sticks in DEEP.

**Honest runtime estimates** — assuming ~80% of nameplate is usable, because cell aging, cold weather and the charge cutoff eat the rest:

| Scenario | 2000 mAh | 3500 mAh |
|---|---|---|
| Nonstop ACTIVE (all-day zoomies) | ~21 h | ~37 h |
| Typical day* | ~2.5 days | ~4 days |
| All-DEEP (very long nap) | ~9 days | ~16 days |

\* 2 h ACTIVE + 4 h IDLE + 10 h REST + 8 h DEEP ≈ 28 mA average (≈674 mAh/day).

More honesty: cold mornings shave 20–40% off a LiPo; every EMERGENCY pulls ~95 mA until someone acks it; December solar in Oregon is decorative, July solar on a 5 W panel can genuinely keep the collar topped up. Charge the 2000 mAh weekly; the 3500 survives a long weekend.

---

## 🐕 Dog-wearability (the part datasheets ignore)

- **Solder everything before walk #1.** Breadboards shed jumper wires at a canter — heat-shrink every joint.
- **Strain relief** at every cable exit: a zip tie plus a blob of hot glue is cheaper than a lost GPS module.
- **Weatherproof:** a small sealed project box (heat-shrink wrap for the minimalists). Dogs seek water; conformal coating is the deluxe option.
- **Antenna faces the sky**, clear of the metal buckle and D-rings — nearby ferrite makes GPS fixes wander.
- **Mount on the flat of the collar**, snug, tag-position — no swinging or dangling. Route wires under the strap, away from teeth.
- The board should never be more than barely warm; hot to the touch = unplug and debug.

---

## 🧪 No-sensor quickstart — nothing attached, fully runnable

The firmware's design rule: **absent hardware degrades to flagged synthetic data, never to a hang.** Every missing device is replaced by a deterministic synthetic dog, flagged in a `sim` bitmask in telemetry — you always know exactly what's real.

```bash
make test                                # 359 asserts + 14 drills, zero hardware
make sim                                 # a virtual dog day at 1000× speed
./scripts/build_firmware.sh esp32s3      # compile the S3 build
arduino-cli upload -p /dev/ttyACM0 --fqbn esp32:esp32:esp32s3 \
  --input-dir .firmware-build/esp32s3    # then: serial monitor at 115200
```

The boot banner lists each sensor as real or `sim`. The DevKitC-1 has two USB ports — if flashing fails on one, try the other. **Hold PANIC (GPIO1 → GND) at power-on** to run the on-device drill suite.

---

## ✅ Testing checklist

- [ ] Boot banner: attached sensors say real, absent ones say `sim`
- [ ] Onboard RGB breathes (stays dark? see the v1.0/v1.1 note above)
- [ ] I²C scan finds `0x68`, `0x57`, `0x48`, `0x36`
- [ ] Shake the collar → mode flips to ACTIVE, 10 s telemetry frames
- [ ] Set it down → IDLE after 5 min (30 s frames), REST after 20 (2 min)
- [ ] GPS by a window: cold fix in 1–5 min; distance-from-home is sane
- [ ] Press PANIC → EMERGENCY latches; ack clears it (buzz if haptic wired)
- [ ] Talk/bark near the mic → level reacts; the bark classifier sees energy
- [ ] MAX17048 % is plausible and agrees with the divider (if both wired)
- [ ] Battery staging: BATTERY_LOW event at 20%, DEEP survival at 10%
- [ ] PANIC held at power-on → on-device drills pass
- [ ] 10 minutes on the dog: no resets, no lost wires, dog still happy

---

Pin maps for the other boards (C5 / C6 / C3 / classic) live in their own sections of `board_map.h` — this page wires only the S3. If a table here doesn't match your bench, trust the header over the doc. 🐾
