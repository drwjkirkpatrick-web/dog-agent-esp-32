# Staged Signals — how a 500 KB chip watches a dog all day

The original request behind this design was honest about physics: on an ESP32
we may *only* be able to run a core part, with **cycled or staged signals**.
That constraint became the architecture. The collar never runs everything at
once — it runs the right thing at the right time, and rest is a schedule, not
an absence.

## The four stages

| Stage | Signals | Policy |
|---|---|---|
| 0 — SAFETY | IMU (falls, gait, steps, activity) | **always runs**; only the rate changes |
| 1 — TRACKING | GPS | fast while moving, sparse at rest, off in DEEP bursts |
| 2 — HEALTH | heart rate, body temp, mic | staged; off while the dog sleeps |
| 3 — HOUSEKEEPING | battery, telemetry | slow, mode-scaled |

## The duty-cycle table (ms between acquisitions)

| Signal | ACTIVE | IDLE | REST | DEEP | Phase |
|---|---:|---:|---:|---:|---:|
| IMU | 20 (50 Hz) | 50 | 100 | 30000* | 0 |
| GPS | 1000 | 30000 | 120000 | 600000 | 200 |
| Vitals | 10000 | 60000 | **0 (off)** | 0 | 400 |
| Mic | 1000 | 5000 | 30000 | 0 | 600 |
| Battery | 10000 | 30000 | 60000 | 600000 | 800 |
| Telemetry | 10000 | 30000 | 120000 | 600000 | 1000 |

\* DEEP IMU = one 1-second burst every 30 s (the device collects a window, the
core decides with it, then the chip idles again).

**Phases matter**: acquisitions are staggered (0 / 200 / 400 / 600 / 800 /
1000 ms) so no two signals collide in the same 10 ms pass. Staging isn't only
power discipline — it is bus discipline.

## Mode transitions (from the Pi power_manager, plus REST)

```
        activity variance > 0.3 g²  ─────────────▶  ACTIVE
ACTIVE ── 5 min still ──▶ IDLE ── 20 min still (5 min at night) ──▶ REST
any alert (ALERT/LOST/EMERGENCY)  ─────────────▶  ACTIVE   (alerts outrank battery)
battery critical while not active ──────────────▶  DEEP    (sticky: beacon-only survival)
```

Draw model used for time-remaining math: ACTIVE ≈ 95 mA, IDLE ≈ 48 mA,
REST ≈ 22 mA, DEEP ≈ 9 mA.

## Determinism (and the drill that proves it)

The scheduler is pure and testable: the *scheduler-duty* drill runs 60 virtual
seconds at 20 ms ticks and demands **exactly** 3000 IMU fires and 60 GPS fires
in ACTIVE, then rebases to IDLE and demands exactly 1200 and 2. A duty cycle
that drifts is a battery that dies early — so the drill counts.

Two properties the scheduler guarantees:

- **Mode changes rebase, never burst.** Switching from ACTIVE (GPS every 1 s)
  to IDLE (every 30 s) does not immediately fire five missed slots; the next
  due time moves to `now + period`.
- **Missed slots are skipped, not queued.** If the device was busy for 3 GPS
  periods, you get one acquisition now — not four stacked reads. The collar
  cares about *now*, not backlog.
