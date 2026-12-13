# The Companion Protocol v1

One JSON shape, three transports, zero libraries on either side. Anything
that reads newline-delimited JSON can be the companion: the Raspberry Pi
dog-agent, a 20-line Python listener, `nc`, or Hermes itself.

## Transports

| Transport | Port | Direction | What |
|---|---|---|---|
| **TCP** | 9158 | collar ⇄ companion | mini-HTTP requests; NDJSON commands |
| **UDP** | 9159 | collar → LAN (broadcast) | 10 s announce + full frames each telemetry period |
| **BLE** | adv | collar → any phone | LOST DOG beacon when LOST/EMERGENCY |
| Serial | 115200 | console | `info` `ack` `selftest` `wifi …` `home …` `restart` |

## The frame

```json
{"v":1,"id":"dga-0001","nm":"Good Dog","seq":42,"t":169981,
 "st":"lost","pw":"active",
 "bat":77.5,"vb":3.94,"chg":0,"hl":18.2,
 "hr":96,"tb":38.4,"hu":52,
 "lat":44.942900,"lon":-123.035100,"fix":1,"sat":9,"hd":0.9,
 "dout":12,"drc":1.00,
 "stp":1502,"cad":200,"asym":0.052,"sdrop":0.013,
 "bark":"alert","dss":0,
 "esc":2,"act":0.36,"rssi":-58,
 "ev":[{"t":169941,"e":2,"c":0,"v":5.82}],
 "crc":1434560828}
```

| Field | Meaning |
|---|---|
| `seq` | frame sequence — increments per shipped frame; gaps = lost frames |
| `st` | `boot safe caution alert lost emergency` |
| `pw` | `active idle rest deep` |
| `bat` `vb` `chg` `hl` | battery %, volts, charging flag, estimated hours left |
| `hr` `tb` `hu` | heart rate (0 = no data), body temp °C, ambient humidity |
| `fix` | 0 = none, 1 = GPS, 2 = dead-reckoned |
| `dout` | meters beyond the home fence radius |
| `drc` | dead-reckoning confidence 0..1 |
| `stp` `cad` `asym` `sdrop` | steps, cadence/min, gait asymmetry, stride drop |
| `bark` | `silence play distress alert howl background` |
| `dss` | seconds of sustained distress |
| `esc` | escalation level 0..3 |
| `act` | activity variance (g²) — the power manager's input |
| `ev` | events drained since the last frame (below) |
| `crc` | Fletcher-32 over everything before `,"crc":` |

### Event types (`e`)

| id | Event | `c` / `v` |
|---|---|---|
| 1 | STATE_CHANGE | c = from, v = to |
| 2 | GEOFENCE_ESCAPE | v = meters beyond fence |
| 3 | GEOFENCE_RETURN | v = meters |
| 4 | FALL_DETECTED | c = severity 1..3, v = peak g |
| 5 | DISTRESS_BARK | v = seconds sustained |
| 6 | PANIC_PRESSED | — |
| 7 | BATTERY_LOW | v = % |
| 8 | BATTERY_CRITICAL | v = % |
| 9 | HEAT_STRESS | v = °C |
| 10 | HR_ALERT | c = 0 low / 1 high, v = bpm |
| 11 | GAIT_LIMP | v = asymmetry index |
| 12 | POWER_MODE | c = from, v = to |
| 13 | ESCALATION_STAGE | c = level, v = reason event id |
| 14 | ESCALATION_ACK | c = level at ack |
| 15 | GPS_SPOOF_REJECT | v = implied speed m/s |

## HTTP on TCP 9158

```
GET  /status      → the frame above (Content-Type: application/json)
GET  /setup       → provisioning form (also served on the AP at 192.168.4.1)
POST /setup       → ssid=…&pass=…&dog=…&lat=…&lon=…&radius=…  (saves, reboots)
POST /ack         → acknowledges: clears panic/fall latches, stops escalation
POST /test/fall    → emergency drill: injects a synthetic severe fall
```

Requests are bounded at 2 KB and answered HTTP/1.0-style, then closed — no
connection state to leak on a collar.

## NDJSON commands

Send a line `{"cmd":"ack"}` (or `"restart"`) to TCP 9158. The comms task
raises a flag; the sensor task applies it on the next tick — one writer, one
applier, no locks.

## A 20-line companion

```python
import socket, json
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("0.0.0.0", 9159))
while True:
    data, addr = s.recvfrom(2048)
    f = json.loads(data)
    print(f["t"], f["st"], f["nm"], f["lat"], f["lon"], f.get("ev", []))
```

## The BLE lost-dog beacon

When `st` is `lost` or `emergency`, the collar advertises manufacturer data
(company id 0xFFFF, the SIG testing namespace):

```
44 47 41 31        "DGA1" magic
xx xx xx xx        dog id (first 4 chars of dog_id)
ss                 safety state (0..5)
bb                 battery %
lat int32          last latitude × 1e6
lon int32          last longitude × 1e6
00                 reserved
crc8               CRC-8 over bytes 0..18
```

Open nRF Connect (or any BLE scanner) and the dog's position is on your
screen — no app, no cloud, no subscription.

## The escalation ladder (collar-side clock)

On entering LOST or EMERGENCY the ladder starts: stage 1 notifies the primary
contact (the companion receives `ESCALATION_STAGE` with `c=1`); 15 minutes
without an ack escalates to stage 2, then stage 3, re-pinging the current
stage every 10 minutes. `POST /ack` stops the clock and clears latched
inputs (panic, severe fall). *Who* to notify lives entirely on the companion
— the Pi dog-agent's `emergency_contact` module already knows how.
