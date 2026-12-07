#!/usr/bin/env bash
# Installs or updates the agent on the TV. Idempotent.
#
#   TV=root@<tv-ip> scripts/deploy.sh                 binary, config.toml only if missing
#   FORCE_CONFIG=1 TV=root@<tv-ip> scripts/deploy.sh  replace config.toml (old → .bak)
#   CONFIG=configs/<profile>.toml TV=root@<tv-ip> scripts/deploy.sh
#                                                     install a ready-made profile
#
# Changes on the TV: only /opt/ambilight/{agent,config.toml[.bak]} and
# /tmp/ambilight at runtime. Removal: scripts/uninstall.sh
set -euo pipefail
cd "$(dirname "$0")/.."

: "${TV:?set TV=root@<tv-ip>}"
BASE=/opt/ambilight
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=5 "$TV")

[ -f build/ambilight-agent ] || ./scripts/build-arm.sh

"${SSH[@]}" true || {
    echo "TV $TV not reachable via SSH." >&2
    exit 1
}

was_running=0
"${SSH[@]}" "[ -x $BASE/agent ] && $BASE/agent status >/dev/null" && was_running=1

"${SSH[@]}" "mkdir -p $BASE"
# Write to *.new first, then rename atomically (a running binary stays valid).
"${SSH[@]}" "cat > $BASE/agent.new && chmod 755 $BASE/agent.new && mv -f $BASE/agent.new $BASE/agent" \
    <build/ambilight-agent

CONFIG="${CONFIG:-config.toml}"
[ -f "$CONFIG" ] || { echo "deploy: $CONFIG not found" >&2; exit 2; }
if [ "${FORCE_CONFIG:-0}" = 1 ] || ! "${SSH[@]}" "[ -f $BASE/config.toml ]"; then
    "${SSH[@]}" "[ -f $BASE/config.toml ] && cp $BASE/config.toml $BASE/config.toml.bak; cat > $BASE/config.toml" \
        <"$CONFIG"
    echo "config.toml installed from $CONFIG"
else
    echo "config.toml on the TV kept (FORCE_CONFIG=1 to replace)"
fi

"${SSH[@]}" "$BASE/agent version && $BASE/agent check"
if [ $was_running = 1 ]; then
    "${SSH[@]}" "$BASE/agent restart"
fi
echo "Deployment to $TV complete."
