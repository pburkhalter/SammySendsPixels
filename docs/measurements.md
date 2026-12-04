# Measurements

Measured on 2026-12-04 on a Samsung QE65Q60RATXZG (Tizen 5.0, 4 cores,
armv7l). The agent sent over Wi-Fi to `tools/mock_sink.py` on a computer in the
same network. The TV was playing normal programming (TV load average ~14).

## Capture rate and 50 Hz output (60 s each, 2026-12-04)

With the send thread (`rate_hz = 50`, `smoothing_ms = 100`), values from the
agent log (10 s windows) and the receiver:

| `agent.fps` | Actual capture | Capture duration avg | Latency avg / max | Output | CPU | Loss |
|---|---|---|---|---|---|---|
| **10** (default) | **9.9 fps** | 57–61 ms | **61–65 ms** / 130–167 ms | 53 Hz | **19–20 %** | 0 of 3256 |
| 15 | 11.9–12.0 fps | 76–77 ms | 79–80 ms / 176–200 ms | 54–56 Hz | 21–23 % | 0 of 3360 |
| 30 | 11.8–12.9 fps | 74–82 ms | 77–85 ms / 190–201 ms | 54–56 Hz | 20–23 % | 0 of 3368 |

- **Upper limit ~12 fps:** When the agent requests frames back to back without
  a pause, each capture call takes ~80 ms instead of ~60 ms. The service does
  not deliver more than ~12 frames per second.
- **Default stays at 10 fps:** The average age of the displayed information is
  latency plus half the frame interval. At 10 fps that is ~63 + 50 ms, at
  12 fps ~80 + 42 ms, so practically the same. 10 fps also uses less CPU and
  has smaller outliers.
- **The visible gain comes from the output:** Frames are sent at ~53 Hz instead
  of 10 Hz, so color changes become a smooth fade instead of 100 ms steps. The
  measured rate is slightly above 50 Hz because every new frame is also sent
  immediately.

Agent log (fps = 10, excerpt):

```
state=running fps=9.9 out_hz=52.5 capture_ms=57/163 process_ms=3.6 latency_ms=61/167 cpu=19% black=0 failures=0 sent=527 send_errors=0
state=running fps=9.9 out_hz=54.2 capture_ms=57/129 process_ms=3.9 latency_ms=61/132 cpu=20% black=0 failures=0 sent=1073 send_errors=0
state=running fps=9.9 out_hz=53.2 capture_ms=60/135 process_ms=3.5 latency_ms=63/140 cpu=19% black=0 failures=0 sent=3217 send_errors=0
```

Receiver (fps = 10):

```
stats {"packets": 3256, "lost": 0, "invalid": 0, "loss_percent": 0.0, "fps": 53.36,
       "interval_ms_mean": 18.7, "interval_ms_max": 116.1, "jitter_ms": 5.4}
```

## Long run without send thread (2 min, `busctl`, earlier version)

Before the send thread existed, exactly one packet was sent per capture frame:

| Criterion | Target | Measured |
|---|---|---|
| Rate | ≥ 9 fps | **9.9 fps** (agent and receiver) |
| Latency capture start → `sendto` | < 150 ms | **avg 60–67 ms**, max per 10 s window 102–160 ms |
| Packet loss | — | **0 of 1189** (sequence check in the receiver) |
| Send errors | — | 0 |
| CPU (agent + `busctl` child processes, `getrusage`) | < 50 % of one core | **17–20 %** |
| Memory (VmRSS / VmHWM) | — | 884 KB / 1028 KB |
| Leftover files in `/tmp` | none | none |

Agent log (excerpt):

```
stats state=running fps=9.9 capture_ms=60/156 process_ms=3.3 latency_ms=64/159 cpu=17% black=0 failures=0 sent=99 send_errors=0
stats state=running fps=10.0 capture_ms=56/102 process_ms=3.9 latency_ms=60/107 cpu=19% black=0 failures=0 sent=397 send_errors=0
stats state=running fps=9.9 capture_ms=61/148 process_ms=3.7 latency_ms=65/151 cpu=20% black=5 failures=0 sent=794 send_errors=0
stats state=stopped fps=10.0 capture_ms=58/123 process_ms=3.2 latency_ms=61/126 cpu=18% black=0 failures=0 sent=1189 send_errors=0
```

Receiver:

```
stats {"packets": 1189, "lost": 0, "invalid": 0, "loss_percent": 0.0, "fps": 9.9,
       "interval_ms_mean": 101.0, "interval_ms_max": 207.1, "jitter_ms": 24.1}
```

The latency includes the capture itself (avg ~60 ms). The outliers up to
~160 ms occur when a single capture call takes longer under TV load. The
network path to the controller adds ~1–3 ms.

## Individual steps

| Step | Duration |
|---|---|
| Capture (`busctl`, incl. JPEG encoding on the TV) | avg 56–63 ms |
| Capture (`gdbus`) | 83–101 ms |
| JPEG decoding 480×270 (stb_image) | 4.9–5.7 ms |
| Scaling + zones + color | 2.6–3.9 ms |

## Comparison with `gdbus`

The same run with `capture.method = "gdbus"` gave 9.5 fps, avg latency 100 ms
and 47–49 % CPU. The difference comes almost entirely from starting the tool
(`gdbus` 44 ms CPU per call, `busctl` 10 ms, see [capture.md](capture.md)).
