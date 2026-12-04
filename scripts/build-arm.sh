#!/usr/bin/env bash
# Builds the static armv7 binary build/ambilight-agent in Docker. Idempotent.
set -euo pipefail
cd "$(dirname "$0")/.."

IMAGE=${IMAGE:-ambilight-build}
docker build -q -t "$IMAGE" docker >/dev/null
docker run --rm -v "$PWD":/src "$IMAGE" make arm-native
