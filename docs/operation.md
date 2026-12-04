# Installation and operation

## Requirements

- Samsung TV with Tizen (tested: QE65Q60RATXZG, Tizen 5.0, armv7l) that provides
  `samsung.tizen.dcapture` and `busctl`.
- Root shell via SSH on the TV and a way to run a command at boot. Neither is
  part of this project.
- On the development machine: Docker (cross build), `ssh`, Python 3.

## Installation

```sh
make arm                                   # build/ambilight-agent (static, armv7)
TV=root@<tv-ip> scripts/deploy.sh          # install/update, idempotent
FORCE_CONFIG=1 TV=root@<tv-ip> scripts/deploy.sh   # also replace config.toml
TV=root@<tv-ip> scripts/uninstall.sh       # complete removal, idempotent
```

What `deploy.sh` does:
- It first writes the binary to `agent.new` and then renames it atomically.
- An existing `config.toml` is kept, except with `FORCE_CONFIG=1`
  (the old one is then backed up to `config.toml.bak`).
- A running agent is restarted afterwards.

### Changes on the TV

| Path | Contents | Storage |
|---|---|---|
| `/opt/ambilight/agent` | static binary (~680 KB) | eMMC, written only on deployment |
| `/opt/ambilight/config.toml` (+ `.bak`) | configuration | eMMC, written only on deployment |
| `/tmp/ambilight/agent.pid`, `status`, `agent.log` | runtime data | tmpfs (RAM) |
| `/tmp/amb_frame.jpg` | current frame, deleted immediately after reading | tmpfs (RAM) |

During operation, the agent writes nothing to `/opt`. `uninstall.sh` removes
`/opt/ambilight` and `/tmp/ambilight`. A boot entry you set up yourself must
be removed separately.

## Control

The TV's bash does not run unsigned script files. Control is therefore built
into the binary:

```sh
/opt/ambilight/agent start      # start as a daemon (idempotent)
/opt/ambilight/agent stop       # stop, LEDs black (idempotent)
/opt/ambilight/agent restart
/opt/ambilight/agent status     # exit 0 = running, 3 = not running
/opt/ambilight/agent health     # exit 0 = healthy
/opt/ambilight/agent check      # validate the configuration
/opt/ambilight/agent snapshot DIR
/opt/ambilight/agent run -v     # foreground, debug log on stderr
```

The default configuration is `/opt/ambilight/config.toml`; select a different one with `-c`.

**Autostart:** a single command at boot is enough: `/opt/ambilight/agent start`. If
the capture service is not ready yet, the agent keeps retrying with backoff
(200 ms to 5 s) and starts automatically as soon as frames arrive.

## Robustness

| Situation | Behavior |
|---|---|
| Capture error (`ret != 0`, timeout, file missing) | retry, backoff 200 → 400 → 800 ms … max. 5 s |
| ≥ 5 consecutive errors (TV standby, service gone) | send black frame, state `standby`, backoff up to 5 s |
| Frames available again | immediately back to the full rate |
| Black picture > 10 s (standby screen, DRM) | LEDs off, capture rate 2 fps |
| Network down / controller unreachable | count `send_errors`, reopen socket after 10 errors |
| `busctl` hangs | kill after `capture.timeout_ms` (2 s) |
| SIGTERM / SIGINT / SIGHUP | black frame, status `stopped`, delete PID file |

Example on the TV (target directory not writable):

```
WARN  capture error #3: service reported an error (ret != 0) (ret=-2), retrying in 800 ms
INFO  no frames (standby?) → LEDs off, agent paused
```

## Logging and health check

- **Log:** `/tmp/ambilight/agent.log`.
  - A statistics line appears every `stats_interval_s` (10 s).
  - Errors are logged with throttling: the first 3, then every 50th.
  - If the log grows larger than `log_max_kb`, the agent truncates it.

  ```
  INFO  stats state=running fps=9.9 out_hz=53.5 capture_ms=59/125 process_ms=3.5 latency_ms=63/130 cpu=19% black=0 failures=0 sent=1612 send_errors=0
  ```

- **Status:** `/tmp/ambilight/status`, written atomically, `key=value`:

  ```
  time=1796398143
  state=running
  pid=27702
  fps=9.9
  out_hz=54.6
  capture_ms=59
  latency_ms=62
  latency_max_ms=126
  cpu_percent=20
  consecutive_failures=0
  sent=2183
  send_errors=0
  version=…
  ```

  `fps` is the capture rate, `out_hz` the actual send rate and
  `latency_ms` the time from capture start to the first send of the frame.

- **`agent health`** reports healthy if the process is alive and the status is
  younger than 3 × `stats_interval_s`:

  ```
  $ agent health
  OK: running (pid 12896, status 10 s old)
  $ agent stop; agent health; echo rc=$?
  stopped (pid 12896)
  UNHEALTHY: process not running
  rc=1
  ```

## Configuration

All parameters are documented with comments in [`config.toml`](../config.toml).
To get started, you only need to adjust two things:
- `[output] host`: the IP of the WLED controller
- `[topology]`: only needed if the strip is mounted differently
