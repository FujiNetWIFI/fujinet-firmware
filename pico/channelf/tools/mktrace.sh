#!/usr/bin/env bash
# Capture golden ROMC traces by running the console clients under a MAME whose
# F8 core has been instrumented by emu/f8trace.py.
#
# test_romc.c replays them and skips without them.
set -euo pipefail

cd "$(dirname "$0")/.."
. ../common/scripts/clients.lib.sh channelf
MAME="${1:-$HOME/Workspace/mame}"
FRAMES="${FRAMES:-90}"
OUT="$PWD/build/trace"

[ -x "$MAME/mame" ] || { echo "mktrace: no mame binary in $MAME" >&2; exit 1; }

python3 emu/f8trace.py "$MAME"
if ! grep -q FujiNet "$MAME/src/devices/cpu/f8/f8.cpp"; then
    echo "mktrace: f8.cpp is not instrumented" >&2; exit 1
fi
echo "mktrace: rebuild MAME if f8.cpp changed:  make -C $MAME -j\$(nproc) NOWERROR=1"

mkdir -p "$OUT"
for client in hello romctest; do
    image=$(client_image "$client" bin)
    ( cd "$MAME" && F8_ROMC_TRACE="$OUT/$client.trace" SHOT_FRAMES="$FRAMES" \
        ./mame channelf -bios sl31253 -cart "$image" \
          -autoboot_script "$OLDPWD/emu/shot.lua" \
          -snapshot_directory "$OLDPWD/build/snap" \
          -video none -sound none -nothrottle -seconds_to_run 30 >/dev/null 2>&1 )
    # Stamp the source image: a stale trace fails as a register divergence
    # that looks like an observer bug.
    sha256sum "$image" | cut -d" " -f1 > "$OUT/$client.sha"
    cycles=$(( $(stat -c%s "$OUT/$client.trace") / 10 ))
    echo "mktrace: $client.trace: $cycles bus cycles"
done
