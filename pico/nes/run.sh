#!/usr/bin/env bash
# run.sh -- run an NES client in MAME against a live fujinet-pc.
#
#   ./run.sh fujitest                 interactive, the image runs directly
#   ./run.sh fujiboot boottest        headless, driven by emu/boottest.lua
#   FUJINET_LOADER=1 ./run.sh hello   send the -cart image through the loader ROM,
#                                     as the cart does at power-on
#
#   MAME=~/src/mame ./run.sh hello    a different MAME tree
#
# The -cart image is the resident image the cart would have baked in.
# fujinet-pc must be running with BoIP on 127.0.0.1:9995 (FUJINET_TCP
# overrides). MAME must run from its own tree or -autoboot_script is silently
# ignored, so paths are absolute.
set -euo pipefail
cd "$(dirname "$0")"
HERE="$PWD"
. ../common/scripts/clients.lib.sh nes

MAME="${MAME:-$HOME/Workspace/mame}"
CLIENT="${1:-fujitest}"
SCRIPT="${2:-}"

[ -x "$MAME/mame" ] || { echo "run.sh: no mame binary in $MAME" >&2; exit 1; }

export NES_EMU_DIR="$HERE/emu"
CLIENT_IMAGE=$(client_image "$CLIENT" nes)
args=(nes -nes_slot fujinet -cart "$CLIENT_IMAGE"
      -snapshot_directory "$HERE/build/snap")

if [ -n "$SCRIPT" ]; then
    args+=(-autoboot_script "$HERE/emu/$SCRIPT.lua"
           -video none -sound none -nothrottle -seconds_to_run "${SECS:-60}")
else
    args+=(-window -nomax)
fi

cd "$MAME"
exec ./mame "${args[@]}"
