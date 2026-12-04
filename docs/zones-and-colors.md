# Zones and colors

Code: `agent/zones.c`. Tests: `tests/test_zones.c`, `tests/test_integration.c`.

## Per-frame processing

```
Capture thread (~10 fps):
  JPEG 480×270 → box scaling 96×54 → mean per zone rectangle
    → saturation → brightness → black frame detection → target colors
Send thread (50 Hz):
  target colors → time-based blending (EMA) → gamma 2.2 → 38 zones × 3 LEDs → DDP
```

| Step | Configuration | Default |
|---|---|---|
| Scaling (area-weighted, also for non-integer factors) | `topology.scale_width/height` | 96×54 |
| Sampling depth from the image edge | `topology.depth` | 0.12 (12 px left/right, 6 px top/bottom) |
| Saturation (around the luma) | `color.saturation` | 1.2 |
| Brightness | `color.brightness` | 1.0 |
| Black frame: mean luma below threshold for N frames → LEDs off | `color.black_threshold`, `color.black_frames` | 6, 3 |
| Temporal smoothing (EMA, time constant) | `color.smoothing_ms` | 100 ms |
| Send rate (blending between capture frames) | `output.rate_hz` | 50 Hz |
| Gamma | `color.gamma` | 2.2 |
| Reduced rate during a sustained black frame | `agent.idle_fps`, `agent.idle_after_s` | 2 fps after 10 s |

## Blending at 50 Hz

The TV delivers at most ~12 frames per second. If each zone color were only set
when a frame arrives, color changes would show up in 100 ms steps. A dedicated
send thread (`agent/sender.c`) therefore outputs the colors at `rate_hz` and
continuously moves them toward the latest target:

- The smoothing is an EMA with **time constant** `smoothing_ms`. Each step uses
  `α = 1 − e^(−Δt / smoothing_ms)`, so the result does not depend on the
  capture or send rate (10 × 10 ms gives the same as 1 × 100 ms). After
  `smoothing_ms` a color change is 63 % complete, after three times that 95 %.
- A new capture frame wakes the thread immediately, so blending adds no
  latency. Latency is measured from capture start to the first send of the
  frame.
- When the image is static (deviation < 0.5), the thread sends only once per
  second. This keeps WLED in realtime mode, whose timeout is 2.5 s.
- After standby, the colors jump straight to the first new frame instead of
  fading in from black.

## Black frames

Black frame detection kicks in on scene changes, standby black screens and
DRM-protected content. The LEDs then fade out via the EMA. If the black frame
persists, the capture rate drops to `idle_fps`. On the first bright frame it
returns to `fps` immediately.

Gamma is applied in **one** place only: in the agent. Gamma correction in WLED
must therefore be off, see [wled.md](wled.md).

## Topology

Configurable:
- zones per side (`left`, `top`, `right`, `bottom`)
- corner zones (`corner_zones`), only between two populated sides
- the feed corner (`start`)
- the direction (`direction` = `cw`/`ccw`, looking at the screen)

Govee H6199 on a 65" panel: 4 segments, left 0.7 m, top 2 × 1.2 m, right
0.7 m. That gives 21 + 72 + 21 = 114 LEDs. Every 3 LEDs share one IC, so
**7 + 24 + 7 = 38 zones**. There is no strip at the bottom. The default is to
start at the bottom left, clockwise:

```
            Zone 7 ──────────── top (24) ─────────────▶ Zone 30
          ▲ ┌──────────────────────────────────────────┐ │
  Zone 6  │ │                                          │ │ Zone 31
  left    │ │                  image                   │ │ right
   (7)    │ │                                          │ │  (7)
  Zone 0  │ │                                          │ ▼ Zone 37
   Start ●  └──────────────────────────────────────────┘
```

If the mounting differs (e.g. fed at the bottom right), `start = "bottom-right"`
and `direction = "ccw"` are enough. Other strips are mapped via the zone counts
and `leds_per_zone` (max. 480 LEDs per DDP packet). Check the order with
`agent snapshot` (zone list and `zones.ppm`).

## Tests

- **Unit (`test_zones.c`):**
  - rectangles of the H6199 topology, `ccw` from the bottom right, 4 sides with corner zones
  - sampling, luma, scaling (factor 5 and 3.33)
  - gamma (128 → 56, monotonic)
  - time-based EMA (half-life, rate independence 10 × 10 ms = 100 ms, reset)
  - black frame after exactly 3 frames, saturation and brightness
- **Integration (`test_integration.c`):** synthetic 480×270 image (thirds
  red | green | blue) as PPM, through stb_image → 96×54 → zones → color.
  - Expected: zones 0–14 red, 15–22 green, 23–37 blue.
  - A noisy black frame switches all 38 zones to 0.
- **End-to-end (`tests/e2e.sh`):** host build with the same image → DDP over UDP →
  `tools/mock_sink.py`. Checks 38 zones, 114 LEDs and 0 loss.
