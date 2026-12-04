#!/usr/bin/env bash
# Removes the agent completely from the TV (reverse of deploy.sh). Idempotent.
#   TV=root@<tv-ip> scripts/uninstall.sh
# Remove any autostart entry you set up yourself separately.
set -euo pipefail

: "${TV:?set TV=root@<tv-ip>}"
ssh -o BatchMode=yes -o ConnectTimeout=5 "$TV" '
    [ -x /opt/ambilight/agent ] && /opt/ambilight/agent stop
    rm -rf /opt/ambilight /tmp/ambilight
    rm -f /tmp/amb_frame.jpg
    echo "removed: /opt/ambilight /tmp/ambilight"
'
