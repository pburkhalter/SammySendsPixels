# LED output and WLED controller

## Drivers in the agent

`output.driver` in `config.toml` selects the implementation (`agent/output.c`):

| Driver | Effect | Use |
|---|---|---|
| `ddp` | one DDP packet per frame via UDP to `output.host:output.port` | WLED controller or `tools/mock_sink.py` |
| `mock` | one log line per frame with the zone colors (hex), no network | development without a receiver |

The packet format is described in [protocol.md](protocol.md).

Packets are sent from a dedicated thread at `output.rate_hz` (default 50 Hz),
which crossfades between the capture frames. When the picture is static, it sends
only once per second (details: [zones-and-colors.md](zones-and-colors.md)). The
`mock` driver logs at most two lines per second.

Behavior on errors and on exit:
- Send errors (e.g. Wi-Fi down) increment `send_errors`. The first error and
  every 100th after that are logged.
- After 10 consecutive errors, the agent reopens the socket.
- On exit and when entering standby, it sends a black frame.

## Mock receiver

`tools/mock_sink.py` replaces the controller during development. It checks the
sequence numbers (packet loss) and measures rate and jitter:

```sh
python3 tools/mock_sink.py                          # one line per frame
python3 tools/mock_sink.py --quiet --json out.json  # statistics only
```

```
seq= 1 leds=114 zones=38: ff0000 ff0000 ff0000 ff0000 ff0000 ff0000 ff0000 ff0000 … 0000ff
stats {"packets": 1189, "lost": 0, "invalid": 0, "loss_percent": 0.0, "fps": 9.9, …}
```

To test the TV agent against the mock, start it with a temporary configuration.
It gets its own PID, status and log files (`test-` prefix) so that it does not
interfere with a running agent. The installed configuration stays unchanged:

```sh
ssh root@<tv-ip> 'sed -e "s/^host = .*/host = \"<host-ip>\"/" \
    -e "s|/tmp/ambilight/|/tmp/ambilight/test-|" /opt/ambilight/config.toml \
    > /tmp/ambilight/test.toml && /opt/ambilight/agent start -c /tmp/ambilight/test.toml'
# … measure, log in /tmp/ambilight/test-agent.log …
ssh root@<tv-ip> '/opt/ambilight/agent stop -c /tmp/ambilight/test.toml; rm -f /tmp/ambilight/test*'
```

## Hardware

For the Govee H6199 (12 V, 24 W, 114 LEDs, WS2811 with 3 LEDs per IC), any
ESP32 controller with WLED, a 12 V input and a WS2811 output will do, e.g. Gledopto
GL-C-310WL, GL-C-016WL-D or QuinLED Dig-Uno. Controllers for 12 V strips
need no additional level shifter.

- **Measure the 4-pin strip connector with a multimeter first**
  (expected: 12 V, GND, DATA).
- Power it from a 12 V/2 A power supply, **never** from the TV's USB port.

Wiring of both strips (12 V frame and 5 V cabinet, wire colours):
![Wiring of the two strips](img/verkabelung.png)

## Setting up WLED

Configuration only, no custom firmware (WLED ≥ 0.14):

1. **Network**: connect the controller to Wi-Fi and assign it a **static IP**
   in the router. Enter this IP in `config.toml` → `[output] host` and deploy it
   (`FORCE_CONFIG=1 TV=root@<tv-ip> scripts/deploy.sh`).
2. **Config → LED Preferences**:
   - LED type **WS281x**, color order **GRB** (try RGB/BRG if the colors are wrong)
   - Length **38**: the H6199 is RGBIC — one WS2811 IC drives three LEDs and
     consumes one pixel, so 114 LEDs = 38 addressable pixels. The agent sends one
     pixel per zone (`topology.leds_per_zone = 1`)
   - **Automatic Brightness Limiter**: max. current 2000 mA
   - **Gamma correction for color off**, because the agent already applies it
   - No grouping needed, because the agent sends 114 pixels (each zone 3×).
3. **Config → Sync Interfaces → Realtime**:
   - "Receive UDP realtime" **on**. DDP always uses port 4048.
   - "Use main segment only" **off**.
   - Timeout 2500 ms (default): when packets stop arriving (TV off), WLED returns
     to its normal state after 2.5 s. To keep the LEDs off then, set the
     default preset or "Turn LEDs on after power up/reset" to **off**.
4. **Brightness**: master brightness **255** (WLED's default 128 halves it), and
   keep `color.gamma = 1.8` / `color.saturation = 1.0`; a gamma of 2.2 dims the
   mid-tones noticeably.
   The agent handles smoothing and crossfading (`color.smoothing_ms`,
   `output.rate_hz`). Do not set an additional transition time in WLED.

## Verifying the setup

- **Zone order**: show a test image with colored edges. If the colors appear
  on the wrong side, adjust `topology.start`/`direction`.
- **Color order**: red in the picture must light up red; otherwise adjust it in WLED.
- **Standby**: TV off → LEDs off after 2.5 s at most.

## Verified setups (2026-12)

### TV frame — Govee H6199 (65") on GL-C-310WL, Ethernet

| Setting | Value |
|---|---|
| WLED LED count | **38** (RGBIC: one IC = 3 LEDs) |
| `topology` | left 7, top 12, right 7, bottom 12 = 38 zones |
| `leds_per_zone` | 1 |
| WLED master brightness | 255 — 128 halves the DDP output |
| Transition (controller) | **5 = 0.5 s** |
| `color.gamma` / `saturation` | 2.2 / 1.0 (neutral) |
| `color.brightness` (gain) | 1.3 — the 2 A supply caps the frame anyway |
| ABL | 2000 mA (12 V/2 A supply for the H6199) |

### Cabinet — WS2812B on GL-C-310WL, Wi-Fi

A **second agent instance** mirrors the bottom TV edge onto the strip:

```sh
/opt/ambilight/agent start -c /opt/ambilight/schrank.toml
```

| Setting | Value |
|---|---|
| WLED LED count | **84** (WS2812B: one pixel per LED; 66 LEDs cut off from the 150 after mounting) |
| `topology` | left 0, top 0, right 0, **bottom 14** |
| `leds_per_zone` | **6** → 84 pixels |
| ABL | 5000 mA (84 × 55 mA ≈ 4.6 A; 5 V/15 A supply) |
| Realtime timeout | 100 × 100 ms = **10 s** — a weak Wi-Fi link (RSSI −73 dBm) drops single packets, and the default 2.5 s made WLED flash its idle colour |
| Own pid/status/log files + `[control] port = 8778` | yes |

`transition 5` on this controller as well, `smoothing_ms = 200` in the agent.

### Shortening the strip later

1. Set WLED's LED count to the new value (Config → LED Preferences).
2. Keep `bottom × leds_per_zone = new pixel count`; the agent stretches the
   bottom edge over the pixels it sends. Examples: 84 → `bottom 14 × 6`
   (the cabinet strip after cutting 66 LEDs), 120 → `bottom 20 × 6`.
3. Restart only that instance: `agent stop -c <config>; agent start -c <config>`.

### Reversing the direction

`topology.direction = "ccw"` (or `start = "bottom-right"`) flips the order; no
rebuild, just the config and a restart. Same for the TV frame.

### A third strip on the same controller (two outputs)

A GL-C-310WL drives two outputs (GPIO16, GPIO2). WLED addresses them as one
pixel space: output 1 first, then output 2. To feed the second output without
touching the first strip, give the extra agent instance a **DDP pixel offset**:

```toml
# /opt/ambilight/lowboard.toml
[output]
host = "192.168.0.32"   # same controller as the TV frame
offset = 38             # pixels 0..37 belong to the frame, ours start at 38
```

In WLED (Config → LED Preferences) add the second output with its own length,
so the total count is `38 + N`. Then `bottom`/`leds_per_zone` in that config
describe the new strip only (`bottom × leds_per_zone = N`).

The TV agent keeps `offset = 0`; only the extra instance carries the offset.

### Several strips from one capture (shared frame buffer)

The TV's screenshot service delivers at most ~12 fps in total, no matter how many
processes ask — two agents that each capture drop to ~6 fps. Instead, one agent
captures and publishes the downscaled RGB frame; the others read it:

```toml
# master (the one that captures)
[capture]
share_file = "/tmp/ambilight/frame.bin"

# every additional strip
[capture]
method = "shared"
share_file = "/tmp/ambilight/frame.bin"
```

Each reader keeps its own topology, smoothing and output, but costs ~1 % CPU and
runs at the master's frame rate (~10 fps). The buffer is a small mmap'd file in
tmpfs (`/tmp`): 16-byte header (magic, w, h, counter) plus `w*h*3` RGB bytes.

### One colour for a whole strip (average / region)

Not every strip should mirror an edge. `topology.mode = "average"` sends the mean
colour of the picture to all pixels of that strip:

```toml
[topology]
mode = "average"          # instead of the default "sides"
# region = "0,0,1,1"      # optional x,y,w,h as image fractions (default: whole image)
leds_per_zone = 84        # one zone -> 84 pixels, all the same colour
```

The cabinet strip runs that way (whole-image average, 1 zone × 84 pixels), which
looks calmer than an edge and never flickers between left and right. Any
rectangle works, e.g. `region = "0.25,0.25,0.5,0.5"` for the centre half.

### Split the whole picture into vertical slices (`columns`)

A strip behind the sofa can show the picture itself, one slice per pixel:

```toml
[topology]
mode = "columns"      # 84 vertical slices, full height of the picture
columns = 84          # = pixels of the strip
leds_per_zone = 1
```

Every column is the mean colour of its vertical slice; the strip becomes a
one-dimensional version of the screen. Region does not apply here; use
`mode = "average"` with `region` for a single-zone crop.

### Brightness: why a solid colour looks brighter

A video edge averages 100–180 per channel; a colour set by hand is 255. With
`color.gamma = 2.2` the difference grows (150 → ~80). `color.brightness` doubles
as a **gain** (0..3): 1 = unchanged, >1 multiplies after saturation and clips at
255. The cabinet runs 1.8 (its ABL still has headroom), the frame 1.3 (the 12 V/2 A
supply is the limit there). Lower gamma (1.3–1.5) lifts midtones instead of
clipping highlights — pick one, both at once washes the colours out.

### Gain without clipping artefacts

`color.brightness` multiplies after saturation; a channel may then exceed 255.
Clipping each channel separately bleaches the colour (a saturated red becomes
pink-white). Instead the agent applies a **hue-preserving soft clip**: if the
largest channel of a zone exceeds 255, all three are scaled by `255/max`, so the
hue stays exact and only the brightness gives way.

Measured example (raw × 1.8 = 437/229/230): hard clip gives (255/229/230) — washed
out; the soft clip gives (255/133/134) — the same red, a little darker.

### What gamma does

The agent samples a zone's mean channel value `v` (0..255) and applies

```
out = 255 · (v / 255)^gamma
```

So black stays black and white stays white; everything in between moves. With
`gamma > 1` mid-tones drop, with `gamma < 1` they rise:

| in | γ 2.2 | γ 1.5 | γ 1.0 (linear) |
|---|---|---|---|
| 32 | 3 | 11 | 32 |
| 64 | 12 | 32 | 64 |
| 128 | 56 | **91** | 128 |
| 192 | 137 | 167 | 192 |
| 255 | 255 | 255 | 255 |

γ 2.2 is the photographic/sRGB curve — "correct" for a display, but an ambient
light behind the TV looks dark with it, because video edges rarely reach 255.
γ 1.5 lifts the mid-tones without touching the endpoints; γ 1.0 is brightest but
flat. `color.brightness` (gain) multiplies instead, which clips highlights —
gamma does not clip.

### The hybrid gamma curve

`color.gamma_mode = "hybrid"` blends the linear curve with the power curve:

```
out = 255 · ( w·x + (1-w)·x^gamma )      x = v/255, w = color.gamma_linear
```

With `gamma = 2.2` and `w = 0.6` the shadows stay almost linear (dark scenes are
visible) while the highlights keep the photographic curve (nothing washes out):

| in | hybrid (2.2/0.6) | γ 1.5 | γ 2.2 |
|---|---|---|---|
| 40 | **26** | 16 | 4 |
| 128 | **99** | 91 | 56 |
| 192 | **170** | 167 | 137 |

Both strips run that curve.

### Third strip on the second output (GL-C-310WL, GPIO2)

The GL-C-310WL drives two LED outputs: **GPIO16** (default) and **GPIO2**
(`[strip2]`-style second output in WLED, "LED outputs: 2"). Enable it in the
WLED UI, then give the strip its own agent block:

```toml
[strip3]
host = "192.168.0.32"
offset = 38        # start of the second output (after the 38 frame pixels)
mode = "sides"     # bottom edge only
bottom = 34
direction = "ccw"
pad = 13           # black LEDs before the bottom edge (strip left of the TV)
tail = 14          # black LEDs after it (strip right of the TV)
```

`pad` and `tail` make the agent send the *whole* output: the far LEDs are set
black explicitly. Without them those LEDs keep whatever colour they had last
(WLED only writes the pixels a packet covers).

**Write WLED settings with complete objects.** A partial `hw.led` write (only
`total`/`ins`) zeroes `maxpwr`/`ledma`; the automatic brightness limiter then
computes 0 A and the strip stays dark even though `on` is true and brightness
255. Always send the full `hw.led` object.

### Blending the strip ends (`extend` / `fade`)

A strip that is longer than the TV shows a hard colour edge where the bottom
edge zones stop. `extend` repeats the first/last zone colour into the margins
and `fade` dims it towards the strip ends:

```toml
[strip3]
pad = 33          # LEDs before the bottom edge (left of the TV)
bottom = 44       # bottom edge zones
tail = 13         # LEDs after it (right of the TV)
extend = 13       # repeat the edge colour, this many LEDs per side
fade = 1          # fade the repeated colour out: f = (1 - i/(n+1))^1.6
```

The repeated pixels start at the LED next to the zone, so the far rest of the
strip stays dark. Set `extend = 0` for plain black margins.
