#!/usr/bin/env bash
# build-cart.sh -- build the Atari 2600 cartridge firmware: [--baked | --bake] [board], as
# pico/common/scripts/build-cart.lib.sh describes.
#
# Client: $FUJI_CLIENT if set; else build/config.bin (CONFIG from fujinet-config/atari-2600);
# else the fujidir stand-in, which ./build.sh makes. --bake needs $FUJI_CLIENT_ORIGIN, the
# client's repo and commit (e.g. "fujinet-config atari-2600 at be99dd5"), for the header.
CART_BOARD=fujivcs_rp2354a
CART_ELF=fujivcs
CART_BAKE="fujiconfigrom.h vcsarbios.h"

cart_gen() {
    local client=${FUJI_CLIENT:-}

    if [ -z "$client" ]; then
        client=build/config.bin
        [ -f "$client" ] || client=build/fujidir.bin
    fi
    [ -f "$client" ] || { echo "build-cart.sh: $client missing; run ./build.sh first" >&2; exit 1; }
    if [ "$MODE" = bake ] && [ -z "${FUJI_CLIENT_ORIGIN:-}" ]; then
        echo "build-cart.sh: --bake needs FUJI_CLIENT_ORIGIN" >&2; exit 1
    fi
    # The Supercharger BIOS ./build.sh arbios assembles, else the one already baked.
    [ -f build/gen/vcsarbios.h ] || cp firmware/baked/vcsarbios.h build/gen/
    echo "build-cart.sh: baking $client"
    # (N+1) * 2K, with the claim 0xF0 from the end (FN_R_CLAIM in the fixed half)
    python3 ../common/tools/mkromh.py --blocks 2048 --claim=-0xF0 \
        ${FUJI_CLIENT_ORIGIN:+--origin "$FUJI_CLIENT_ORIGIN"} "$client" > build/gen/fujiconfigrom.h
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
