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
