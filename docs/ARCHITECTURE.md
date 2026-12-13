# The Kennel Core — Architecture

## Cortex and brainstem

The Raspberry Pi [dog-agent](https://github.com/drwjkirkpatrick-web/dog-agent) is
a cortex: 46 modules, 32,000 lines, TFLite bark models, vet PDFs, web maps.
A cortex needs watts, RAM, and room to think.

An ESP32 is a brainstem. Brainstems don't think — they **reflex**: keep the
heart beating, feel a fall, know where home is, scream when something is wrong.
A brainstem's virtue is not intelligence; it is that it **never stops**.

Dog Agent ESP-32 is that brainstem. All judgment that fits in a few kilobytes
lives on the collar. Everything else stays on the companion.

## The layering rule

```
┌─────────────────────────────────────────────────────────────┐
│ kennel_*.h / kennel_core.cpp   THE CORE — pure C++11        │
│   no Arduino. no WiFi. no I2C. no heap. no exceptions.       │
│   compiles on g++ (laptop) and every ESP32 target unchanged. │
├─────────────────────────────────────────────────────────────┤
│ sensors.h/.cpp   acquisition: probe hardware, else synthetic│
│ comms.h/.cpp     protocol: WiFi, TCP/UDP, BLE beacon, OTA    │
│ board_map.h      one pin map, #if-selected per chip          │
├─────────────────────────────────────────────────────────────┤
│ .ino       FreeRTOS tasks: sensors (prio 2) / loop (prio 1) │
└─────────────────────────────────────────────────────────────┘
```

*The sketch is flat on purpose: Arduino compiles only sketch-root `.cpp`
files, so all sources are siblings — name-prefixed by layer instead.*

**The device layer only does four things:** ask the scheduler which signals are
due, acquire them, feed the samples in, drain events and frames out. Every
safety judgment lives in the kennel files — which is why 359 assertions and 14 drills
run on a laptop with no hardware at all.

## The core modules

| Module | Job | Faithful to (Pi dog-agent) |
|---|---|---|
| `SignalScheduler` | staged duty cycles per power mode | power_manager + adaptive_gps |
| `SafetyFsm` | BOOT→SAFE⇄CAUTION⇄ALERT, LOST, EMERGENCY | health_monitor + alert_manager |
| `Geofence` | haversine fence, escape debounce, spoof filter | geofence.py + gps_security |
| `FallDetector` | 3 g arm → 8 s stillness confirm → severity | fall_detection.py |
| `BarkDetector` | energy/ZCR/rhythm rules, 30 s distress | bark_classifier.py fallback |
| `GaitAnalyzer` | steps, stride CV, asymmetry, limping | gait_analyzer.py |
| `DeadReckoning` | steps × stride along gyro heading | dead_reckoning.py |
| `Vitals` | HR Kalman + temp bands + heat stress | health_monitor.py |
| `PowerManager` | ACTIVE/IDLE/REST/DEEP from activity | power_manager.py |
| `BatteryModel` | LiPo OCV curve, solar integration, ETA | battery_monitor.py + solar |
| `EscalationLadder` | 3 stages × 15 min, re-ping 10 min | emergency_contact.py |
| `Telemetry` | one JSON frame shape + Fletcher-32 | REST APIs (compressed 1:170) |
| `HeartbeatRegistry` | feed the watchdog only if all tasks beat | new — the ESP32's discipline |
| `RingBuffer` | SPSC rings, power-of-two, zero heap | new |
| `KennelCore` | the facade: one tick(), six feeders | main.py orchestrator |

## The stability contract

1. **No heap after `setup()`.** All state is member-sized at link time. The
   simulator freezes `operator new` and runs a full virtual day on zero
   allocations. On device, that means no fragmentation, ever.
2. **Every parse is bounded.** NMEA lines cap at 100 chars; HTTP requests at
   2 KB; UART drains at 96 bytes per pass; ring buffers drop, never block.
3. **Every `setup()` fully resets.** A drill found a real bug: a fall armed in
   one scenario confirmed in the next. Rolling state that survives `setup()`
   is a boot-hygiene bug — now every module re-initializes.
4. **Watchdog with a conscience.** The hardware reset only happens after every
   registered task stops beating for 15 s; the state it was in is already in
   NVS, CRC-checked.
5. **Degradation, never death.** Missing sensor → flagged synthetic data.
   No WiFi → provisioning AP. Bad fix → rejected. Corrupt persist → defaults.
   The collar always boots into a known state and says what it did.

## Task structure on the device

```
sensors task (prio 2)                loop() / comms task (prio 1)
  every 10 ms:                        every pass:
    scheduler.due_mask()                comms.tick() — TCP/UDP/BLE/OTA
    acquire due signals                 console_poll()
    core.on_*()                         led_pattern()
    every 100 ms: core.tick()           watchdog: all heartbeats fresh?
    commands mailbox (single applier)
```

The Kennel Core is fed from exactly one task. The comms task never touches
core state — it raises flags (`commands.h`), and the sensor task applies
them at the next tick. Events flow out through a single-consumer ring: the
comms task drains them into telemetry frames. Single producer, single
consumer, no locks.
