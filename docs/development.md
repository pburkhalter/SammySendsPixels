# Development

## Code structure

| File | Purpose |
|---|---|
| `agent/main.c` | Commands, main loop, statistics, status, daemon |
| `agent/capture.c` | Frame source: `busctl`/`gdbus` (TV) or image file (host build) |
| `agent/image.c` | Decode JPEG/PNG/PPM (stb_image), box scaling, write PPM |
| `agent/zones.c` | Topology, sampling, saturation, black screen, time-based EMA, gamma |
| `agent/sender.c` | Sender thread: crossfade at `rate_hz`, keepalive, latency measurement |
| `agent/output.c` | `ddp` and `mock` drivers, DDP packet construction |
| `agent/config.c` | Read and validate a TOML subset |
| `agent/ctl.c` | `stop`, `status`, `health`, PID file |
| `tools/mock_sink.py` | DDP receiver with loss and rate measurement |
| `tools/testimage.py`, `tools/ppm2png.py` | Generate test images, PPM → PNG |

Dependencies: only libc (incl. pthreads) and `third_party/stb_image.h`. The Python tools
need only the standard library.

## Building

```sh
make host          # build/ambilight-agent-host (-DHOST)
make arm           # build/ambilight-agent (static, armv7, soft-float; in Docker)
```

The ARM build runs in the container from `docker/Dockerfile`
(Debian bookworm, `gcc-arm-linux-gnueabi`). The C code is compiled with
`-Wall -Wextra` and must stay free of warnings.

## Host build without a TV

The host build reads frames from an image file or a directory
(`capture.method = "file"`, `capture.host_image`). With `output.driver = "ddp"`
and `host = "127.0.0.1"`, the whole chain can be tested locally against
`tools/mock_sink.py`:

```sh
python3 tools/testimage.py scene /tmp/scene.ppm
sed -e 's|^# host_image = .*|host_image = "/tmp/scene.ppm"|' \
    -e 's|^method = .*|method = "file"|' -e 's|^host = .*|host = "127.0.0.1"|' \
    config.toml > /tmp/host.toml
python3 tools/mock_sink.py &
build/ambilight-agent-host run -c /tmp/host.toml -n 50
```

## Tests

```sh
make test          # C unit + integration, Python tests, end-to-end
make docker-test   # the same under Linux in the build container
make lint          # ruff + black (Python)
```

| Test | Contents |
|---|---|
| `tests/test_zones.c` | Topology, sampling, scaling, gamma, time-based EMA, black screen |
| `tests/test_ddp.c` | DDP header, limits, parser for `busctl`/`gdbus` responses |
| `tests/test_config.c` | TOML subset, error messages, validation |
| `tests/test_integration.c` | Synthetic image → expected zone colors, black screen → LEDs off |
| `tests/test_mock_sink.py` | DDP parser, loss counting, ppm2png |
| `tests/e2e.sh` | Host agent → UDP → mock_sink → check zones, black screen on exit |

CI (`.github/workflows/ci.yml`) runs lint, tests and the ARM build.
