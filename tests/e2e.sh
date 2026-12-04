#!/usr/bin/env bash
# End-to-end without hardware: host agent (synthetic image) → DDP/UDP → mock_sink → check.
set -euo pipefail
cd "$(dirname "$0")/.."

PORT=${E2E_PORT:-14048}
FRAMES=20
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"; [ -n "${SINK:-}" ] && kill "$SINK" 2>/dev/null || true' EXIT

# Synthetic image 480×270: thirds red | green | blue
python3 tools/testimage.py thirds "$WORK/frame.ppm"

sed -e "s|^# host_image = .*|host_image = \"$WORK/frame.ppm\"|" \
    -e 's|^method = .*|method = "file"|' \
    -e "s|^host = .*|host = \"127.0.0.1\"|" \
    -e "s|^port = .*|port = $PORT|" \
    -e "s|^fps = .*|fps = 20|" \
    -e "s|/tmp/ambilight/|$WORK/|" \
    config.toml >"$WORK/config.toml"

python3 tools/mock_sink.py --port "$PORT" --timeout 2 --quiet \
    --json "$WORK/result.json" 2>"$WORK/sink.log" &
SINK=$!
sleep 0.5

build/ambilight-agent-host run -c "$WORK/config.toml" -n "$FRAMES" 2>"$WORK/agent.log"
wait "$SINK" || true

python3 - "$WORK/result.json" <<'EOF'
import json, sys
r = json.load(open(sys.argv[1]))
s = r["stats"]
lit = [tuple(c) for c in r["last_lit_zones"]]
last = [tuple(c) for c in r["zones"]]
R, G, B = (255, 0, 0), (0, 255, 0), (0, 0, 255)
expected = [R] * 7 + [R] * 8 + [G] * 8 + [B] * 8 + [B] * 7
errors = []
if r["leds"] != 114: errors.append(f"leds={r['leds']}, expected 114")
if lit != expected: errors.append(f"zones differ: {lit}")
if last != [(0, 0, 0)] * 38: errors.append("last packet not black (LEDs off on exit)")
if s["packets"] < 20: errors.append(f"packets={s['packets']}, expected >= 20")
if s["lost"] or s["invalid"]: errors.append(f"lost/invalid: {s}")
print("e2e:", "OK" if not errors else "FAIL", json.dumps(s))
for e in errors: print("  ", e)
sys.exit(1 if errors else 0)
EOF
