# Screen capture on the TV

The agent fetches frames through the TV's D-Bus service
`samsung.tizen.dcapture`, which writes a screenshot as JPEG to `/tmp`.

Code: `agent/capture.c` (call, response parser, file), `agent/image.c`
(decoding with stb_image, box scaling).

## Interface

| Field | Value |
|---|---|
| Bus | system bus |
| Service / object / interface | `samsung.tizen.dcapture` / `/samsung/tizen/dcapture` / `samsung.tizen.dcapture` |
| Method | `RequestCaptureToFileSync(iiiiiiss) → (iiis)` |

```
RequestCaptureToFileSync(
    i app_type,      0
    i capture_mode,  0 = full screen
    i comp_type,     1 = JPEG (0 = PNG, ~2.5× slower; 2/3 → ret=-6)
    i width,         ignored, the response is always 480×270
    i height,
    i jpeg_quality,  60
    s dir_path,      /tmp (tmpfs)
    s file_name      amb_frame (→ amb_frame.jpg)
) → (i ret, i ret_width, i ret_height, s ret_path)
```

Equivalent manual call on the TV:

```sh
busctl call samsung.tizen.dcapture /samsung/tizen/dcapture samsung.tizen.dcapture \
    RequestCaptureToFileSync iiiiiiss 0 0 1 320 180 60 /tmp amb_frame
# iiis 0 480 270 "/tmp/amb_frame.jpg"
```

## Per-frame sequence

1. Start `busctl` via `fork`/`execv`, without a shell. The output is read with a
   timeout (`capture.timeout_ms`); a hanging process is killed.
2. Parse the response. On `ret != 0` (error responses have an empty path,
   e.g. `iiis -2 0 0 ""`) the agent retries with backoff.
3. Check the path (must be inside `capture.dir`), read the file and delete it
   immediately. Image data never ends up on `/opt`.
4. Decode the JPEG (stb_image) and scale it area-weighted to 96×54.

## Device quirks

- **Fixed image size:** The service always delivers 480×270, regardless of the
  requested size. The agent uses the actual size of the decoded image.
- **kdbus:** The system bus is kdbus (`/sys/fs/kdbus/0-system`). There is no
  `system_bus_socket`, so a custom D-Bus socket client is not possible. The
  agent calls a command-line tool instead.
- **`busctl` instead of `gdbus`** (`capture.method`). Measured with 10 calls each:

  | Tool | CPU per call | Wall clock per call |
  |---|---|---|
  | **`busctl`** (sd-bus, kdbus-native) | **10 ms** | **72 ms** |
  | `dbus-send` | 38 ms | 96 ms |
  | `gdbus` | 44 ms | 105 ms |

  `gdbus` remains available as a configurable alternative (`method = "gdbus"`).
- **No shell scripts:** The TV's bash does not run unsigned script files. All
  control functions are therefore built into the binary, see
  [operation.md](operation.md).
- **`StartPeriodicCapture` is not usable.** Its signature is
  `(app_type, capture_mode, width, height, app_id, app_info, interval_msec)`,
  with no target directory, return value or signal. The frames go to a
  registered Tizen app (`app_id`), not to a command-line process. This
  interface therefore cannot deliver more than ~12 fps, see
  [measurements.md](measurements.md).
- **DRM:** Protected content may be captured as black. Black frame detection
  then turns the LEDs off, see [zones-and-colors.md](zones-and-colors.md).

## Checking a single frame

```sh
ssh root@<tv-ip> '/opt/ambilight/agent snapshot /tmp/ambilight/snap'
ssh root@<tv-ip> 'cat /tmp/ambilight/snap/zones.ppm' > zones.ppm
python3 tools/ppm2png.py zones.ppm zones.png --scale 5
ssh root@<tv-ip> 'rm -rf /tmp/ambilight/snap'
```

`snapshot` writes `frame.ppm` (original), `scaled.ppm` (96×54) and `zones.ppm`
(96×54 with the zone colors drawn in) and prints measurements and zone colors:

```
snapshot: frame 480x270, capture 101 ms (decode 5.0 ms), process 2.6 ms, mean_luma 69.3
zone  0:   0   0   0
zone  1:   2   1   0
…
```

With the host build and a synthetic test image (`tools/testimage.py scene`):

| Input (480×270) | 96×54 with zones (after gamma 2.2) |
|---|---|
| ![Test image](img/test-image.png) | ![Zones](img/test-image-zones.png) |

The zones look darker than the image because their colors are already
gamma-corrected for the LEDs.
