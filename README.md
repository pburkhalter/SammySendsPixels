# SammySendsPixels

Ambilight for Samsung TVs running Tizen: a small, static C program runs directly
on the TV. It captures the picture, computes the colors of the edge zones and
sends them via [DDP](docs/protocol.md) to a [WLED](https://kno.wled.ge/)
controller, which drives the LED strip behind the panel.

```
TV (Tizen)                                              Wi-Fi           LED controller
busctl → samsung.tizen.dcapture → JPEG 480×270
  → 96×54 → 38 zones → gamma/smoothing ──── DDP/UDP 4048 ────▶ WLED (ESP32) ──▶ WS2811 strip
ambilight-agent: capture ~10 fps, output 50 Hz with crossfade, avg. ~65 ms latency, ~20 % CPU
```

- **One binary, no dependencies on the TV:** statically linked (armv7),
  JPEG decoding with stb_image, control via `agent start|stop|status|health`.
- **Standard hardware instead of custom firmware:** WLED controllers receive DDP directly.
- **Testable without hardware:** host build with test images and `tools/mock_sink.py`
  as a DDP receiver.
- **Smooth despite ~10 fps capture:** a sender thread outputs the colors at 50 Hz
  and crossfades between frames based on time, without adding latency.
- **Robust:** backoff on capture errors, standby and black-screen detection,
  connection re-establishment, health check.

Developed and measured on a Samsung QE65Q60RATXZG (Tizen 5.0) with a
Govee H6199 (12 V, 114 LEDs, 38 zones) on an ESP32 WLED controller.

## Requirements

- Samsung TV with Tizen that provides the D-Bus service `samsung.tizen.dcapture`
  and `busctl`.
- **Root shell via SSH** on the TV and a way to run a command at boot. Neither
  is part of this project.
- WLED controller (ESP32) with a matching LED strip, e.g. Gledopto GL-C-310WL
  for 12 V WS2811 strips.
- Development machine with Docker, `make`, `ssh` and Python 3.

## Quick start

```sh
make test                                # tests on the development machine
make arm                                 # build/ambilight-agent (static, armv7, via Docker)

# config.toml: [output] host = IP of the WLED controller
TV=root@<tv-ip> scripts/deploy.sh        # installs to /opt/ambilight (idempotent)

# ready-made profiles live in configs/:
CONFIG=configs/govee-h6199-65.toml TV=root@<tv-ip> scripts/deploy.sh
ssh root@<tv-ip> /opt/ambilight/agent start
ssh root@<tv-ip> /opt/ambilight/agent health
```

For autostart at boot, the command `/opt/ambilight/agent start` is all you need.

### HTTP control (Home Assistant)

With `[control] port = 8777` the agent answers on the LAN:

```sh
curl http://<tv-ip>:8777/status                     # {"state":"running","paused":0,"host":"..."}
curl -X POST http://<tv-ip>:8777/mode -d '{"mode":"scene"}'      # pause: HA colours win
curl -X POST http://<tv-ip>:8777/mode -d '{"mode":"ambilight"}'  # resume the stream
```

With `[control] token = "<hex>"` every request must carry `X-Amb-Token: <hex>`
(otherwise 401). The agent speaks plain HTTP on the LAN; a TLS stack is out of
scope for a static C binary, so the token plus a trusted network is the model.

WLED only shows realtime data while its LEDs are on, and incoming DDP wins over
every Home Assistant colour. Pausing the stream lets HA scenes take over; the
`/status` endpoint is what a `rest` sensor polls for a template switch.
Second instance for a second strip: `agent start -c /opt/ambilight/schrank.toml`
(own pid/status/log files and its own `[control] port`).
Removal: `TV=root@<tv-ip> scripts/uninstall.sh`.

WLED settings: [docs/wled.md](docs/wled.md).

## Documentation

| Document | Contents |
|---|---|
| [docs/operation.md](docs/operation.md) | Installation, control, robustness, logging, health check |
| [docs/wled.md](docs/wled.md) | Output drivers, mock receiver, hardware, WLED setup |
| [docs/zones-and-colors.md](docs/zones-and-colors.md) | Topology, color processing, tests |
| [docs/capture.md](docs/capture.md) | The TV's capture interface and device quirks |
| [docs/protocol.md](docs/protocol.md) | DDP packet format |
| [docs/measurements.md](docs/measurements.md) | Rate, latency, packet loss, CPU, memory |
| [docs/development.md](docs/development.md) | Code structure, build, host build, tests |

## Project structure

```
agent/          C sources of the agent
third_party/    stb_image.h (public domain / MIT)
tools/          mock_sink.py, testimage.py, ppm2png.py
tests/          C unit and integration tests, Python tests, e2e.sh
scripts/        build-arm.sh, deploy.sh, uninstall.sh
docker/         build environment (ARM cross toolchain + test tools)
docs/           documentation
config.toml     generic configuration template (topology, colors, target IP)
configs/        ready-made profiles, e.g. govee-h6199-65.toml (RGBIC, 38 pixels)
```

## Notes

- The zone colors are only sent to the controller on the LAN. There are no
  cloud services and no telemetry.
- The TV delivers DRM-protected content as a black picture. The LEDs then stay off.
- The project only modifies the TV under `/opt/ambilight` and `/tmp`. Rooting
  the device and any warranty consequences are your responsibility.

This is an independent hobby project and is not affiliated with Samsung, Govee
or the WLED project. All trademarks belong to their respective owners.

## License

[MIT](LICENSE). `third_party/stb_image.h` is by Sean Barrett and is in the
public domain or MIT licensed, see [THIRD_PARTY.md](THIRD_PARTY.md).
