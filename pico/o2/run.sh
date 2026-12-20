#!/bin/bash
# Run a cart under the FujiNet-patched o2em against a live fujinet-pc-rs232.
#
#   ./run.sh fujitest                 windowed, interactive
#   ./run.sh fujitest -frames=180 -dumpscr=/tmp/s.ppm -dumptxt=1
#
# fujinet-pc-rs232 must be running with [BOIP] enabled (port 9995 by default).
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/../common/scripts/clients.lib.sh" o2
O2EM="${O2EM:-$HOME/Workspace/o2em/o2em}"
FUJI="${FUJI:-127.0.0.1:9995}"
CART="${1:-fujitest}"; shift || true
# in the cart directory, where a config.bin would be, so "$@" keeps the caller's paths
CLIENT_IMAGE=$(cd "$HERE" && client_image "$CART" bin)
exec "$O2EM" -wsize=4 -romdir="$(dirname "$CLIENT_IMAGE")/" -biosdir="$HERE/bios/" -nosound \
     -fujinet="$FUJI" -fujinet-debug=1 "$@" "$CART.bin"
